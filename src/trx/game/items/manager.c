#include <trx/game/items/manager.h>

#include <trx/config.h>
#include <trx/core/handle.h>
#include <trx/core/log.h>
#include <trx/core/math.h>
#include <trx/core/memory.h>
#include <trx/core/utils.h>
#include <trx/debug.h>
#include <trx/game/const.h>
#include <trx/game/creature.h>
#include <trx/game/game.h>
#include <trx/game/game_buf.h>
#include <trx/game/items/carrier.h>
#include <trx/game/items/col.h>
#include <trx/game/lara/common.h>
#include <trx/game/lua/events.h>
#include <trx/game/objects.h>
#include <trx/game/objects/families.h>
#include <trx/game/output/const.h>
#include <trx/game/pathing.h>
#include <trx/game/rooms.h>
#include <trx/game/rules.h>
#include <trx/game/sparks.h>
#include <trx/version.h>

#include <string.h>

// The map lives as long as the level does, so nothing in it is freed.
#define uthash_malloc(size) GameBuf_Alloc(size, GBUF_ITEMS)
#define uthash_free(ptr, size)
#include <uthash.h>

// How far to one side a mesh must sit before it is worth asking which room it
// landed in. A quarter of a tile keeps every upright item out of the search.
#define M_MESH_OFFSET_MIN (WALL_L / 4)

typedef struct {
    int16_t item_num;
    int16_t creator_num;
    UT_hash_handle hh;
} M_CREATOR;

static int32_t m_LevelItemCount = 0;
static int16_t m_MaxUsedItemCount = 0;
static ITEM *m_Items = nullptr;
static int16_t m_NextItemSimulated = NO_ITEM;
static int16_t m_NextItemFree = NO_ITEM;

// Which item made which, while the level and a save set their items up.
static struct {
    bool has_initialised_items;
    int16_t initialising_item_num;
    // The spawned item that made a live slot, or the one a free slot is kept
    // for.
    M_CREATOR *creators;
    int32_t reserved_count;
} m_Creation = {
    .initialising_item_num = NO_ITEM,
};

// One generation per slot, kept apart from the pooled ITEM storage so it
// outlives a level and a handle held across the change goes stale.
static uint32_t m_ItemGens[MAX_ITEMS];
static HANDLE_REGISTRY m_ItemHandles;

static int16_t M_GetCreator(const int16_t item_num)
{
    M_CREATOR *entry = nullptr;
    HASH_FIND(hh, m_Creation.creators, &item_num, sizeof(item_num), entry);
    return entry != nullptr ? entry->creator_num : NO_ITEM;
}

static void M_SetCreator(const int16_t item_num, const int16_t creator_num)
{
    M_CREATOR *entry = nullptr;
    HASH_FIND(hh, m_Creation.creators, &item_num, sizeof(item_num), entry);
    if (entry == nullptr) {
        if (creator_num == NO_ITEM) {
            return;
        }
        entry = GameBuf_Alloc(sizeof(*entry), GBUF_ITEMS);
        entry->item_num = item_num;
        HASH_ADD(
            hh, m_Creation.creators, item_num, sizeof(entry->item_num), entry);
    }
    entry->creator_num = creator_num;
}

// Takes the item out of every room. An item is drawn from as many rooms as its
// bounds reach into, and which those were is not answerable from where the
// item now stands, so each room is asked rather than worked out. Clearing a
// room that never held the item costs one masked read.
static void M_RemoveFromDrawQueues(const int16_t item_num)
{
    const int32_t room_count = Room_GetCount();
    for (int32_t i = 0; i < room_count; i++) {
        Room_RemoveDrawnItem((int16_t)i, item_num);
    }
}

// Draws the item from the room and from every neighbour its bounds reach a
// portal into.
static void M_AddToRoomAndNeighbours(
    const int16_t item_num, const int16_t room_num,
    const BOUNDS_32 *const bounds)
{
    Room_AddDrawnItem(room_num, item_num);
    const ROOM *const room = Room_Get(room_num);
    if (room == nullptr || room->portals == nullptr) {
        return;
    }
    for (int32_t i = 0; i < room->portals->count; i++) {
        const PORTAL *const portal = &room->portals->portal[i];
        if (Room_BoundsReachPortal(bounds, portal)) {
            Room_AddDrawnItem(portal->room_num, item_num);
        }
    }
}

// Where the item's mesh sits this frame, which an animation can put well away
// from the item itself: a climb hangs the body a room below the ledge the item
// stands on, and a rotated offset puts it past the wall beside it.
static XYZ_32 M_GetMeshCenter(const ITEM *const item)
{
    const BOUNDS_16 *const b = Item_GetBoundsAccurate(item);
    const XYZ_32 offset = {
        .x = ((int32_t)b->min.x + b->max.x) / 2,
        .y = ((int32_t)b->min.y + b->max.y) / 2,
        .z = ((int32_t)b->min.z + b->max.z) / 2,
    };
    return XYZ_32_OffsetLocalYaw(item->pos, offset, item->rot.y);
}

// Whether the mesh is held far enough to one side to land past a wall. An
// upright mesh always shares the item's room, so it skips the search.
static bool M_IsMeshHeldAside(const ITEM *const item)
{
    const BOUNDS_16 *const b = Item_GetBoundsAccurate(item);
    return ABS((int32_t)b->min.x + b->max.x) / 2 > M_MESH_OFFSET_MIN
        || ABS((int32_t)b->min.z + b->max.z) / 2 > M_MESH_OFFSET_MIN;
}

static BOUNDS_32 M_GetOccupancyBounds(const ITEM *const item)
{
    const BOUNDS_16 *const b = &Object_Get(item->object_id)->anim_bounds;
    const int32_t radius =
        MAX(MAX(ABS((int32_t)b->min.x), ABS((int32_t)b->max.x)),
            MAX(ABS((int32_t)b->min.z), ABS((int32_t)b->max.z)));
    return (BOUNDS_32) {
        .min = {
            .x = item->pos.x - radius,
            .y = item->pos.y + b->min.y,
            .z = item->pos.z - radius,
        },
        .max = {
            .x = item->pos.x + radius,
            .y = item->pos.y + b->max.y,
            .z = item->pos.z + radius,
        },
    };
}

static int16_t M_GetDrawRoomNum(const ITEM *const item)
{
    const OBJECT *const obj = Object_Get(item->object_id);
    if (obj->draw_room_num_func == nullptr) {
        return NO_ROOM;
    }
    return obj->draw_room_num_func(item);
}

static void M_AddToDrawQueues(const int16_t item_num, const int16_t room_num)
{
    if (room_num == NO_ROOM) {
        return;
    }
    const ITEM *const item = &m_Items[item_num];
    const int16_t draw_room_num = M_GetDrawRoomNum(item);
    if (draw_room_num != NO_ROOM) {
        Room_AddDrawnItem(draw_room_num, item_num);
        Room_AddDrawnItem(room_num, item_num);
        return;
    }

    const BOUNDS_32 bounds = M_GetOccupancyBounds(item);
    M_AddToRoomAndNeighbours(item_num, room_num, &bounds);

    // An animation can carry the mesh into a room that the item's own room
    // does not border, which no portal of that room reaches.
    if (!M_IsMeshHeldAside(item)) {
        return;
    }
    int16_t mesh_room_num = room_num;
    Room_GetSector(M_GetMeshCenter(item), &mesh_room_num);
    if (mesh_room_num != room_num) {
        M_AddToRoomAndNeighbours(item_num, mesh_room_num, &bounds);
    }
}

// Splice the item out of the room item chain that collision and
// Item_FindTypeInRoom walk.
static void M_UnlinkChain(const int16_t item_num, const int16_t room_num)
{
    if (room_num == NO_ROOM) {
        return;
    }
    ITEM *const item = &m_Items[item_num];
    ROOM *const room = Room_Get(room_num);
    int16_t link_num = room->item_num;
    if (link_num == item_num) {
        room->item_num = item->next_item;
    } else {
        while (link_num != NO_ITEM) {
            if (m_Items[link_num].next_item == item_num) {
                m_Items[link_num].next_item = item->next_item;
                break;
            }
            link_num = m_Items[link_num].next_item;
        }
    }
}

// A body leaves the active list as it dies, so the fade cannot ride on the
// loop below. The OG counts it off while drawing the room, which leaves a
// corpse nobody is looking at hanging around; this runs either way.
static void M_ControlFades(void)
{
    // Read every frame, so changing the rule mid-fade changes the slope from
    // here on.
    const int32_t speed = g_Rules.corpse.fade_speed;
    for (int16_t item_num = 0; item_num < m_MaxUsedItemCount; item_num++) {
        ITEM *const item = &m_Items[item_num];
        if (item->fade <= 0) {
            continue;
        }
        item->fade -= speed;
        if (item->fade <= 0) {
            Item_Destroy(item_num);
        }
    }
}

static bool M_IsEnemy(const ITEM *const item)
{
    return ObjectFamily_Has(item->object_id, OBJ_FAMILY_CREATURE)
        && !ObjectFamily_Has(item->object_id, OBJ_FAMILY_LOYAL)
        && !Creature_IsAlly(item);
}

static float M_GetHitPointsScale(const ITEM *const item)
{
    if (item->object_id == O_LARA) {
        return 1.0f;
    }
    float scale = g_Rules.health.scale;
    if (M_IsEnemy(item)) {
        scale *= g_Config.gameplay.enemy_health_scale;
    }
    return scale;
}

// The one place that moves an item's maximum. The current hit points move by
// as much, and a dead item stays dead.
static void M_SyncHitPoints(ITEM *const item)
{
    TRX_VALUE base;
    if (!ObjectProperty_GetItemValue(item, "max_hit_points", &base)) {
        return;
    }
    int32_t max_hit_points =
        Math_ApplyPercent(base.as_int, M_GetHitPointsScale(item));
    CLAMP(max_hit_points, 0, INT16_MAX);
    if (max_hit_points == item->max_hit_points) {
        return;
    }
    if (item->max_hit_points == 0) {
        item->hit_points = max_hit_points;
    } else if (item->hit_points > 0) {
        item->hit_points += max_hit_points - item->max_hit_points;
        CLAMP(item->hit_points, 1, max_hit_points);
    }
    item->max_hit_points = max_hit_points;
}

// The scale can change under a live item - a rule a script sets once the level
// is up - so every item is held to it once a frame.
static void M_SyncAllHitPoints(void)
{
    for (int16_t item_num = 0; item_num < m_MaxUsedItemCount; item_num++) {
        M_SyncHitPoints(&m_Items[item_num]);
    }
}

// The level loads its items before initialising any, and the items a level
// item makes as it is initialised are made again with the level, so they are
// level items too.
static bool M_CountsIntoLevel(void)
{
    if (!Game_IsSettingUpItems()) {
        return false;
    }
    if (m_Creation.initialising_item_num == NO_ITEM) {
        return !m_Creation.has_initialised_items;
    }
    return m_Creation.initialising_item_num < m_LevelItemCount;
}

static void M_ResetSlot(const int16_t item_num)
{
    ITEM *const item = &m_Items[item_num];
    if (M_GetCreator(item_num) != NO_ITEM) {
        m_Creation.reserved_count--;
    }
    M_SetCreator(
        item_num,
        m_Creation.initialising_item_num >= m_LevelItemCount
            ? m_Creation.initialising_item_num
            : NO_ITEM);
    item->init_flags = 0;
    item->trigger = (ITEM_TRIGGER_STATE) { 0 };
    item->is_destroyed = false;
    item->is_finished = false;
    // A recycled slot must not inherit the previous occupant's name.
    item->name = nullptr;
    Handle_RegistryBump(&m_ItemHandles, item_num);
    ObjectProperty_ResetItem(item);
    m_MaxUsedItemCount = MAX(m_MaxUsedItemCount, item_num + 1);
}

static int16_t M_FindFreeSlot(const int16_t reserved_for)
{
    for (int16_t free_num = m_NextItemFree; free_num != NO_ITEM;
         free_num = m_Items[free_num].next_item) {
        if (M_GetCreator(free_num) == reserved_for) {
            return free_num;
        }
    }
    return NO_ITEM;
}

static bool M_TakeFreeSlot(const int16_t item_num)
{
    int16_t prev_num = NO_ITEM;
    for (int16_t free_num = m_NextItemFree; free_num != NO_ITEM;
         free_num = m_Items[free_num].next_item) {
        if (free_num == item_num) {
            if (prev_num == NO_ITEM) {
                m_NextItemFree = m_Items[item_num].next_item;
            } else {
                m_Items[prev_num].next_item = m_Items[item_num].next_item;
            }
            M_ResetSlot(item_num);
            return true;
        }
        prev_num = free_num;
    }
    return false;
}

static bool M_IsFreeSlot(const int16_t item_num)
{
    for (int16_t free_num = m_NextItemFree; free_num != NO_ITEM;
         free_num = m_Items[free_num].next_item) {
        if (free_num == item_num) {
            return true;
        }
    }
    return false;
}

void Item_InitialiseItems(const int32_t num_items)
{
    // From here until live play begins, the level's cast and any save overlaid
    // on it are wired up; keep their lifecycle events quiet (see
    // Game_IsSettingUpItems).
    Game_SetIsSettingUpItems(true);

    m_Items = GameBuf_Alloc(sizeof(ITEM) * MAX_ITEMS, GBUF_ITEMS);
    m_LevelItemCount = num_items;
    m_MaxUsedItemCount = num_items;
    m_NextItemFree = num_items;
    m_NextItemSimulated = NO_ITEM;

    m_Creation = (typeof(m_Creation)) {
        .initialising_item_num = NO_ITEM,
    };

    for (int32_t i = 0; i < MAX_ITEMS; i++) {
        m_Items[i].properties = (ITEM_PROPERTY_SET) {};
    }

    // A handle retained across a level change must not rebind to what now
    // occupies the same slot index, so the whole pool is retired at once.
    if (m_ItemHandles.gens == nullptr) {
        Handle_RegistryInit(&m_ItemHandles, m_ItemGens, MAX_ITEMS);
    }
    Handle_RegistryBumpAll(&m_ItemHandles);

    for (int32_t i = m_NextItemFree; i < MAX_ITEMS - 1; i++) {
        ITEM *const item = &m_Items[i];
        item->is_simulated = false;
        item->is_destroyed = true;
        item->next_item = i + 1;
    }
    m_Items[MAX_ITEMS - 1].next_item = NO_ITEM;
}

void Item_Reset(void)
{
    for (int32_t i = 0; i < Item_GetTotalCount(); i++) {
        ObjectProperty_ResetItem(Item_Get(i));
    }
    m_LevelItemCount = 0;
    m_MaxUsedItemCount = 0;
    m_Items = nullptr;
    m_NextItemSimulated = NO_ITEM;
    m_NextItemFree = NO_ITEM;
    m_Creation = (typeof(m_Creation)) {
        .initialising_item_num = NO_ITEM,
    };
}

ITEM *Item_Get(const int16_t item_num)
{
    if (item_num == NO_ITEM || m_Items == nullptr || item_num < 0
        || item_num >= MAX_ITEMS) {
        return nullptr;
    }
    return &m_Items[item_num];
}

int16_t Item_GetIndex(const ITEM *const item)
{
    if (item == nullptr || m_Items == nullptr || item < m_Items
        || item >= m_Items + MAX_ITEMS) {
        return NO_ITEM;
    }
    return item - m_Items;
}

TRX_HANDLE Item_GetHandle(const int16_t item_num)
{
    return Handle_RegistryMint(&m_ItemHandles, item_num);
}

ITEM *Item_FromHandle(const TRX_HANDLE handle)
{
    if (!Handle_RegistryIsLive(&m_ItemHandles, handle)
        || handle.id >= m_MaxUsedItemCount) {
        return nullptr;
    }
    return Item_Get((int16_t)handle.id);
}

bool Item_SetName(const int16_t item_num, const char *const name)
{
    ITEM *const item = Item_Get(item_num);
    if (item == nullptr) {
        return false;
    }
    if (name != nullptr) {
        ITEM *const existing = Item_GetByName(name);
        if (existing != nullptr && existing != item) {
            return false;
        }
    }
    if (name != nullptr) {
        item->name = GameBuf_Alloc(strlen(name) + 1, GBUF_ITEMS);
        strcpy(item->name, name);
    } else {
        item->name = nullptr;
    }
    return true;
}

ITEM *Item_GetByName(const char *const name)
{
    if (name == nullptr) {
        return nullptr;
    }
    // search through all items for matching name
    for (int32_t i = 0; i < Item_GetTotalCount(); i++) {
        ITEM *const item = Item_Get(i);
        if (item->name != nullptr && strcmp(item->name, name) == 0) {
            return item;
        }
    }
    return nullptr;
}

int32_t Item_GetLevelCount(void)
{
    return m_LevelItemCount;
}

int32_t Item_GetTotalCount(void)
{
    return m_MaxUsedItemCount;
}

int16_t Item_GetNextSimulated(void)
{
    return m_NextItemSimulated;
}

int16_t Item_Create(void)
{
    int16_t item_num = NO_ITEM;
    if (m_Creation.reserved_count > 0
        && m_Creation.initialising_item_num != NO_ITEM) {
        item_num = M_FindFreeSlot(m_Creation.initialising_item_num);
    }
    if (item_num == NO_ITEM) {
        item_num = M_FindFreeSlot(NO_ITEM);
    }
    if (item_num == NO_ITEM || !M_TakeFreeSlot(item_num)) {
        return NO_ITEM;
    }
    if (M_CountsIntoLevel()) {
        m_LevelItemCount = MAX(m_LevelItemCount, item_num + 1);
    }
    return item_num;
}

bool Item_Reserve(const int16_t item_num, const int16_t creator_num)
{
    if (item_num < 0 || item_num >= MAX_ITEMS) {
        return false;
    }
    if (creator_num == NO_ITEM) {
        return M_TakeFreeSlot(item_num);
    }
    if (M_GetCreator(item_num) != NO_ITEM || !M_IsFreeSlot(item_num)) {
        return false;
    }
    M_SetCreator(item_num, creator_num);
    m_Creation.reserved_count++;
    return true;
}

int16_t Item_GetCreator(const int16_t item_num)
{
    const ITEM *const item = Item_Get(item_num);
    if (item == nullptr || item->is_destroyed) {
        return NO_ITEM;
    }
    return M_GetCreator(item_num);
}

int16_t Item_Spawn(const ITEM *const item, const OBJECT_ID obj_id)
{
    const int16_t spawn_num = Item_Create();
    if (spawn_num != NO_ITEM) {
        ITEM *const spawn = Item_Get(spawn_num);
        spawn->object_id = obj_id;
        spawn->room_num = item->room_num;
        spawn->pos = item->pos;
        spawn->rot = item->rot;
        Item_Initialise(spawn_num);
        spawn->shade.value_1 = SHADE_NEUTRAL;
    }
    return spawn_num;
}

void Item_Initialise(const int16_t item_num)
{
    m_Creation.has_initialised_items = true;
    ITEM *const item = Item_Get(item_num);
    if (Room_Get(item->room_num) == nullptr) {
        LOG_WARNING(
            "Item %d names room %d, which the level does not have", item_num,
            item->room_num);
        return;
    }
    const OBJECT *const obj = Object_Get(item->object_id);

    Item_SwitchToAnim(item, 0, 0);
    if (item->anim_num != NO_ANIM) {
        item->goal_anim_state = Item_GetAnim(item)->current_anim_state;
        item->current_anim_state = item->goal_anim_state;
    } else {
        item->goal_anim_state = 0;
        item->current_anim_state = 0;
    }
    item->required_anim_state = 0;
    item->rot.x = 0;
    item->rot.z = 0;
    item->speed = 0;
    item->fall_speed = 0;
    // Both are seeded from the max_hit_points property, once the item is far
    // enough along to hold it.
    item->hit_points = 0;
    item->max_hit_points = 0;
    item->timer = 0;
    item->mesh_bits = 0xFFFFFFFF;
    item->touch_bits = 0;
    item->ai_bits = 0;
    item->ai_tag = 0;
    item->after_death = 0;
    item->fade = 0;
    item->is_poisoned = false;
    item->creature_data = nullptr;
    item->extra_rotations = nullptr;
    item->priv = nullptr;
    item->carried_item = nullptr;

    item->interp.result.pos = item->pos;
    item->interp.result.rot = item->rot;

    item->is_simulated = false;
    item->is_present = false;
    item->is_destroyed = false;
    item->trigger.spent = false;
    item->is_visible = true;
    item->is_finished = false;
    item->gravity = false;
    item->hit_status = false;
    item->is_collidable = true;
    item->looked_at = false;
    item->enable_interpolation = true;
    item->enable_shadow = true;
    item->dynamic_light = false;
    item->include_in_kill_stats = true;

    // The level-format word decodes into the trigger fields and the axes it
    // seeds. Bit IF_INVISIBLE shares its value with IF_ONE_SHOT; in a level
    // seed it always means invisible, so it is read as such here.
    const uint16_t init_flags = item->init_flags;
    item->trigger = (ITEM_TRIGGER_STATE) {
        .mask = (init_flags & IF_CODE_BITS) >> TRIGGER_MASK_SHIFT,
        .reversed = (init_flags & IF_REVERSE) != 0,
    };

    item->clear_body = (init_flags & IF_DESTROYED) != 0;

    if ((init_flags & IF_INVISIBLE) != 0) {
        item->is_visible = false;
    } else if (g_TRVersion >= 2 && obj->intelligent) {
        item->is_visible = false;
    }

    if (item->trigger.mask == TRIGGER_MASK_ALL) {
        item->trigger.mask = 0;
        item->trigger.reversed = true;
        Item_AddSimulated(item_num);
        item->is_visible = true;
    }

    ROOM *const room = Room_Get(item->room_num);
    item->next_item = room->item_num;
    room->item_num = item_num;
    item->is_present = true;

    const SECTOR *const sector =
        Room_GetWorldSector(room, item->pos.x, item->pos.z);
    item->floor = sector->floor.height;

    if (obj->priv_size != 0) {
        if (item->priv != nullptr) {
            memset(item->priv, 0, obj->priv_size);
        } else {
            item->priv = GameBuf_Alloc(obj->priv_size, GBUF_ITEM_DATA);
        }
    }

    // Before the object's own initialiser, so it reads what it declared.
    ObjectProperty_ApplyToItem(item);
    M_SyncHitPoints(item);

    if (obj->initialise_func != nullptr) {
        const int16_t outer_item_num = m_Creation.initialising_item_num;
        m_Creation.initialising_item_num = item_num;
        obj->initialise_func(item_num);
        m_Creation.initialising_item_num = outer_item_num;
    }

    if (item->room_num != NO_ROOM) {
        const int16_t draw_room_num = M_GetDrawRoomNum(item);
        Room_AddDrawnItem(
            draw_room_num != NO_ROOM ? draw_room_num : item->room_num,
            item_num);
        if (draw_room_num != NO_ROOM) {
            Room_AddDrawnItem(item->room_num, item_num);
        }
    }

    // The gate keeps the level's starting cast quiet: only an item initialised
    // during live play - a runtime spawn - counts as entering the world.
    if (!Game_IsSettingUpItems()) {
        LUA_FireEventInt32(LUA_EVENT_ENTER_WORLD, item_num);
    }
}

void Item_StartFade(ITEM *const item)
{
    if (g_Rules.corpse.fade_speed <= 0 || item->fade > 0) {
        return;
    }
    item->fade = 255;
}

bool Item_IsFading(const ITEM *const item)
{
    return item->fade > 0;
}

void Item_Control(void)
{
    M_SyncAllHitPoints();

    int16_t item_num = Item_GetNextSimulated();
    while (item_num != NO_ITEM) {
        const ITEM *const item = Item_Get(item_num);
        const int16_t next = item->next_simulated;
        const OBJECT *obj = Object_Get(item->object_id);
        if (!item->is_destroyed && obj->control_func != nullptr) {
            obj->control_func(item_num);
        }
        item_num = next;
    }

    M_ControlFades();
    Carrier_AnimateDrops();
}

void Item_Destroy(const int16_t item_num)
{
    Sparks_DetachItem(item_num);
    Item_RemoveSimulated(item_num);
    Item_DetachFromRoom(item_num);

    ITEM *const item = &m_Items[item_num];
    LARA_INFO *const lara = Lara_GetLaraInfo();
    if (item == lara->target) {
        lara->target = nullptr;
    }

    item->is_destroyed = true;
    M_SetCreator(item_num, NO_ITEM);
    if (!Game_IsSettingUpItems()) {
        Carrier_OnItemDestroyed(item_num);
    }
    M_CREATOR *entry;
    M_CREATOR *tmp;
    HASH_ITER(hh, m_Creation.creators, entry, tmp)
    {
        if (entry->creator_num == item_num
            && !m_Items[entry->item_num].is_destroyed) {
            entry->creator_num = NO_ITEM;
        }
    }

    // The removals above are what makes is_destroyed terminal; the struct's
    // axis invariants lean on it, so pin it at the sole writer.
    ASSERT(!item->is_simulated && !item->is_present);

    // Fired while the item still resolves: the handler runs synchronously, so
    // it can read the item, but only until the handle below goes stale.
    // on_leave_sim and on_leave_world have already fired for it.
    if (!Game_IsSettingUpItems()) {
        LUA_FireEventInt32(LUA_EVENT_DESTROY, item_num);
    }
    // Invalidate any script handle to this item, whether or not the slot is
    // recycled below.
    Handle_RegistryBump(&m_ItemHandles, item_num);

    if (item_num >= m_LevelItemCount) {
        item->next_item = m_NextItemFree;
        m_NextItemFree = item_num;
    }

    // The count stops at the level items, whose slots are never handed out
    // again however many of them are destroyed. A count below them hides
    // live slots from every caller that reads it.
    while (m_MaxUsedItemCount > m_LevelItemCount
           && m_Items[m_MaxUsedItemCount - 1].is_destroyed) {
        m_MaxUsedItemCount--;
    }
}

void Item_RemoveSimulated(const int16_t item_num)
{
    ITEM *const item = &m_Items[item_num];
    if (!item->is_simulated) {
        return;
    }

    item->is_simulated = false;

    int16_t link_num = m_NextItemSimulated;
    if (link_num == item_num) {
        m_NextItemSimulated = item->next_simulated;
    } else {
        while (link_num != NO_ITEM) {
            if (m_Items[link_num].next_simulated == item_num) {
                m_Items[link_num].next_simulated = item->next_simulated;
                break;
            }
            link_num = m_Items[link_num].next_simulated;
        }
    }

    if (!Game_IsSettingUpItems()) {
        LUA_FireEventInt32(LUA_EVENT_LEAVE_SIM, item_num);
    }
}

void Item_DetachFromRoom(const int16_t item_num)
{
    ITEM *const item = &m_Items[item_num];
    const bool was_present = item->is_present;
    item->is_present = false;

    M_RemoveFromDrawQueues(item_num);
    M_UnlinkChain(item_num, item->room_num);

    // Only when it was in the world, so an already-detached item does not fire.
    if (was_present && !Game_IsSettingUpItems()) {
        LUA_FireEventInt32(LUA_EVENT_LEAVE_WORLD, item_num);
    }
}

void Item_AddSimulated(const int16_t item_num)
{
    ITEM *const item = &m_Items[item_num];
    // A control-less item cannot simulate; leaving is_simulated false is the
    // whole of the resting state this used to force here.
    if (Object_Get(item->object_id)->control_func == nullptr) {
        return;
    }

    if (item->is_simulated) {
        return;
    }

    item->is_simulated = true;
    item->next_simulated = m_NextItemSimulated;
    m_NextItemSimulated = item_num;

    if (!Game_IsSettingUpItems()) {
        LUA_FireEventInt32(LUA_EVENT_ENTER_SIM, item_num);
    }
}

void Item_Activate(const int16_t item_num, const bool force)
{
    ITEM *const item = &m_Items[item_num];
    const OBJECT *const obj = Object_Get(item->object_id);

    if (item->is_simulated) {
        return;
    }

    if (obj->activate_func != nullptr) {
        obj->activate_func(item);
    } else if (obj->intelligent) {
        if (item->is_visible && !item->is_finished) { // sleeping visible item
            item->touch_bits = 0;
            Item_AddSimulated(item_num);
            LOT_EnableBaddieAI(item_num, true);
        } else if (!item->is_visible) { // hidden ambush item
            item->touch_bits = 0;
            if (LOT_EnableBaddieAI(item_num, force)) {
                Item_SetVisible(item, true);
            }
            Item_AddSimulated(item_num);
        }
    } else {
        item->touch_bits = 0;
        Item_SetVisible(item, true);
        Item_SetFinished(item, false);
        Item_AddSimulated(item_num);
    }

    // The front door ran on an item that was not already simulated.
    // on_enter_sim has fired for whichever of the branches above simulated it;
    // this is the operation on top of that, the one a trigger drives.
    if (!Game_IsSettingUpItems()) {
        LUA_FireEventInt32(LUA_EVENT_ACTIVATE, item_num);
    }
}

void Item_Deactivate(const int16_t item_num)
{
    ITEM *const item = &m_Items[item_num];
    const OBJECT *const obj = Object_Get(item->object_id);
    const bool was_simulated = item->is_simulated;

    // RemoveActive clears is_simulated, which is the whole of the downgrade:
    // is_visible and is_finished are untouched, so a spent item stays spent and
    // an ambushing creature stays hidden, while a running item merely stops.
    Item_RemoveSimulated(item_num);
    if (obj->intelligent) {
        LOT_DisableBaddieAI(item_num);
    }

    // Only when it was running, so an antitrigger on an idle item is not
    // reported as a stop. on_leave_sim has already fired for it.
    if (was_simulated && !Game_IsSettingUpItems()) {
        LUA_FireEventInt32(LUA_EVENT_DEACTIVATE, item_num);
    }
}

void Item_Respawn(const int16_t item_num, const int16_t room_num)
{
    ITEM *const item = Item_Get(item_num);
    // A recycled slot may still be simulated - a creature whose AI slot was
    // reclaimed keeps is_simulated with no creature data. Item_Activate no-ops
    // on an already-simulated item, so drop it first to force a full wake.
    if (item->is_simulated) {
        Item_RemoveSimulated(item_num);
    }
    // The previous occupant died in this slot, leaving it visible and finished.
    // Clear finished so Item_Activate takes the visible item back into play
    // rather than reading it as a spent corpse. Any fade it had left goes with
    // it, or the new occupant is drawn part-transparent and destroyed once the
    // count reaches zero.
    Item_SetFinished(item, false);
    item->fade = 0;
    // Force the slot back into the room's item chain: a same-room update alone
    // will not relink a slot Item_Destroy left detached, so bounce it through
    // NO_ROOM. Item_Activate then enables the AI with the room settled.
    Item_UpdateRoom(item_num, NO_ROOM);
    Item_UpdateRoom(item_num, room_num);
    Item_Activate(item_num, true);
}

void Item_SetVisible(ITEM *const item, const bool value)
{
    if (item->is_visible == value) {
        return;
    }
    item->is_visible = value;
    if (!Game_IsSettingUpItems()) {
        LUA_FireEventInt32(
            value ? LUA_EVENT_SHOW : LUA_EVENT_HIDE, Item_GetIndex(item));
    }
}

void Item_SetFinished(ITEM *const item, const bool value)
{
    if (item->is_finished == value) {
        return;
    }

    item->is_finished = value;
    if (value && !Game_IsSettingUpItems()) {
        LUA_FireEventInt32(LUA_EVENT_FINISH, Item_GetIndex(item));
    }
}

void Item_SetObject(const int16_t item_num, const OBJECT_ID object_id)
{
    ITEM *const item = &m_Items[item_num];
    item->object_id = object_id;
    M_RemoveFromDrawQueues(item_num);
    M_AddToDrawQueues(item_num, item->room_num);
}

void Item_UpdateRoom(const int16_t item_num, const int16_t room_num)
{
    ITEM *const item = &m_Items[item_num];
    const int16_t old_room_num = item->room_num;

    M_RemoveFromDrawQueues(item_num);
    M_AddToDrawQueues(item_num, room_num);

    if (old_room_num != room_num) {
        M_UnlinkChain(item_num, old_room_num);

        if (room_num == NO_ROOM) {
            Item_DetachFromRoom(item_num);
            item->room_num = NO_ROOM;
        } else {
            ROOM *const room = Room_Get(room_num);
            item->room_num = room_num;
            item->next_item = room->item_num;
            room->item_num = item_num;
        }

        // After the room lists above settle, so a handler reads a consistent
        // world.
        if (!Game_IsSettingUpItems()) {
            const LUA_EVENT_ARG args[] = {
                { .type = LUA_EVENT_ARG_INT32, .value = { .i32 = item_num } },
                { .type = LUA_EVENT_ARG_INT32,
                  .value = { .i32 = old_room_num } },
                { .type = LUA_EVENT_ARG_INT32, .value = { .i32 = room_num } },
            };
            LUA_FireEventEx(LUA_EVENT_ROOM_CHANGE, args, 3);
        }
    }
}

void Item_InitialiseDrawQueues(void)
{
    for (int32_t i = 0; i < m_LevelItemCount; i++) {
        M_AddToDrawQueues(i, m_Items[i].room_num);
    }
}

int32_t Item_GlobalReplace(
    const OBJECT_ID src_obj_id, const OBJECT_ID dst_obj_id)
{
    int32_t changed = 0;

    for (int32_t item_num = 0; item_num < m_MaxUsedItemCount; item_num++) {
        ITEM *const item = &m_Items[item_num];
        if (item->object_id == src_obj_id) {
            Item_SetObject(item_num, dst_obj_id);
            changed++;
        }
    }

    return changed;
}
