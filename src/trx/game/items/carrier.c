#include <trx/game/items/carrier.h>

#include <trx/core/log.h>
#include <trx/core/vector.h>
#include <trx/game/game_buf.h>
#include <trx/game/game_flow.h>
#include <trx/game/game_flow/vars.h>
#include <trx/game/inventory.h>
#include <trx/game/objects.h>
#include <trx/game/objects/families.h>
#include <trx/game/objects/links.h>
#include <trx/game/rooms.h>
#include <trx/game/rooms/utils.h>
#include <trx/game/rules.h>

#define M_DROP_FAST_RATE GRAVITY
#define M_DROP_SLOW_RATE 1
#define M_DROP_FAST_TURN (DEG_1 * 5)
#define M_DROP_SLOW_TURN (DEG_1 * 3)

static int16_t m_AnimatingCount = 0;

static const GAME_OBJECT_PAIR m_LegacyMap[] = {
    { O_PIERRE, O_SCION_ITEM_2 }, { O_COWBOY, O_MAGNUMS_ITEM },
    { O_SKATE_KID, O_UZIS_ITEM }, { O_BALDY, O_SHOTGUN_ITEM },
    { NO_OBJECT, NO_OBJECT },
};

static bool M_ReadFlag(
    const ITEM *const item, const char *const name, const bool fallback)
{
    TRX_VALUE value;
    if (!ObjectProperty_GetItemValue(item, name, &value)) {
        return fallback;
    }
    return value.as_bool;
}

static bool M_ShouldSnapDrop(const ITEM *const pickup)
{
    return g_Rules.carrier.snap_to_sector
        && M_ReadFlag(pickup, "snap_to_sector", true);
}

static void M_Drop(ITEM *const pickup)
{
    Item_SetVisible(pickup, true);
    if (M_ReadFlag(pickup, "keep_simulated", false)) {
        Item_AddSimulated(Item_GetIndex(pickup));
    }
}

static OBJECT_ID M_ConvertDroppedGun(const OBJECT_ID obj_id)
{
    if (g_GameFlow.convert_dropped_guns
        && ObjectFamily_Has(obj_id, OBJ_FAMILY_GUN) && Inv_HasItem(obj_id)
        && obj_id != O_PISTOLS_ITEM) {
        return ObjectLink_Get(obj_id, OBJ_LINK_GUN_TO_AMMO);
    }
    return obj_id;
}

static ITEM *M_GetCarrier(const int16_t item_num)
{
    if (item_num < 0 || item_num >= Item_GetLevelCount()) {
        return nullptr;
    }

    // Allow carried items to be allocated to holder objects (pods/statues),
    // but then have those items dropped by the actual creatures within.
    ITEM *item = Item_Get(item_num);
    const OBJECT *obj = Object_Get(item->object_id);
    if (obj->carrier_item_num_func != nullptr) {
        const int16_t child_item_num = obj->carrier_item_num_func(item);
        if (child_item_num == NO_ITEM) {
            return nullptr;
        }
        item = Item_Get(child_item_num);
    }

    obj = Object_Get(item->object_id);
    if (!obj->loaded) {
        return nullptr;
    }

    return item;
}

// A drop's slot can be recycled once its pickup is collected, so the number
// alone does not say the pickup is still there.
static ITEM *M_GetOwnPickup(const CARRIED_ITEM *const carried_item)
{
    if (carried_item->spawn_num == NO_ITEM
        || carried_item->spawn_num >= Item_GetTotalCount()) {
        return nullptr;
    }
    ITEM *const pickup = Item_Get(carried_item->spawn_num);
    if (pickup == nullptr || pickup->is_destroyed) {
        return nullptr;
    }
    if (pickup->object_id != carried_item->object_id
        && pickup->object_id != M_ConvertDroppedGun(carried_item->object_id)) {
        return nullptr;
    }
    return pickup;
}

static bool M_IsCarrierType(const OBJECT_ID obj_id)
{
    bool is_enemy = ObjectFamily_Has(obj_id, OBJ_FAMILY_CREATURE);
    // Eels are hostile but cannot be killed, so must be excluded. Monks may be
    // allocated drop items whether or not they are hostile. Drop items must be
    // assigned to the skidoo and not the rider to avoid issues with /kill. The
    // big scorpion grips its prey at the same position, so it must be
    // excluded to keep the carried item on the creature it is standing on.
    // Check O_DRAGON_BACK separately because including the active dragon in
    // the creature family causes problems with /kill.
    is_enemy &= obj_id != O_EEL && obj_id != O_BIG_EEL;
    is_enemy &= obj_id != O_SKIDOO_DRIVER;
    is_enemy &= obj_id != O_BIG_SCORPION;
    is_enemy |= obj_id == O_DRAGON_BACK || obj_id == O_SKIDOO_ARMED;
    return is_enemy;
}

static CARRIED_ITEM *M_GetFirstDropItem(const ITEM *const carrier)
{
    bool can_drop = carrier->hit_points <= 0;
    const OBJECT *const obj = Object_Get(carrier->object_id);
    if (obj->can_drop_items_func != nullptr) {
        can_drop = obj->can_drop_items_func(carrier);
    }
    return can_drop ? carrier->carried_item : nullptr;
}

static void M_AnimateDrop(CARRIED_ITEM *const item)
{
    if (item->status != DS_FALLING) {
        return;
    }

    ITEM *const pickup = Item_Get(item->spawn_num);
    int16_t room_num = pickup->room_num;
    // For cases where a flyer has dropped an item exactly on a portal, we need
    // to ensure that the initial sector is in the room above, hence we test
    // slightly above the initial y position.
    const SECTOR *const sector = Room_GetSector(
        (XYZ_32) { pickup->pos.x, pickup->pos.y - 10, pickup->pos.z },
        &room_num);
    const int32_t height = Room_GetHeightUntracked(sector, pickup->pos);
    const bool in_water = Room_Get(pickup->room_num)->flags.underwater;

    if (sector->portal_room.pit == NO_ROOM && pickup->pos.y >= height) {
        item->status = DS_DROPPED;
        M_Drop(pickup);
        pickup->pos.y = height;
        pickup->fall_speed = 0;
        m_AnimatingCount--;
    } else {
        pickup->fall_speed +=
            (!in_water && pickup->fall_speed < FAST_FALL_SPEED)
            ? M_DROP_FAST_RATE
            : M_DROP_SLOW_RATE;
        pickup->pos.y += pickup->fall_speed;
        pickup->rot.y += in_water ? M_DROP_SLOW_TURN : M_DROP_FAST_TURN;

        if (sector->portal_room.pit != NO_ROOM
            && pickup->pos.y > sector->floor.height) {
            room_num = sector->portal_room.pit;
        }
    }

    Item_UpdateRoom(item->spawn_num, room_num);

    // Track animating status in the carrier for saving/loading.
    item->pos = pickup->pos;
    item->rot = pickup->rot;
    item->room_num = pickup->room_num;
    item->fall_speed = pickup->fall_speed;
}

static void M_InitialiseDataDrops(void)
{
    VECTOR *const pickups = Vector_Create(sizeof(int16_t));

    for (int32_t i = 0; i < Item_GetLevelCount(); i++) {
        ITEM *const carrier = M_GetCarrier(i);
        if (carrier == nullptr || !M_IsCarrierType(carrier->object_id)) {
            continue;
        }

        const ROOM *const room = Room_Get(carrier->room_num);
        int16_t pickup_num = room->item_num;
        while (pickup_num != NO_ITEM) {
            ITEM *const pickup = Item_Get(pickup_num);
            if (ObjectFamily_Has(pickup->object_id, OBJ_FAMILY_PICKUP)
                && XYZ_32_AreEquivalent(pickup->pos, carrier->pos)) {
                Vector_Add(pickups, (void *)&pickup_num);
                Item_DetachFromRoom(pickup_num);
                pickup->room_num = NO_ROOM;
            }

            pickup_num = pickup->next_item;
        }

        if (pickups->count == 0) {
            continue;
        }

        carrier->carried_item =
            GameBuf_Alloc(sizeof(CARRIED_ITEM) * pickups->count, GBUF_ITEMS);
        CARRIED_ITEM *drop = carrier->carried_item;
        for (int32_t j = 0; j < pickups->count; j++) {
            drop->spawn_num = *(const int16_t *)Vector_Get(pickups, j);
            drop->object_id = Item_Get(drop->spawn_num)->object_id;
            Item_DetachFromRoom(drop->spawn_num);
            drop->room_num = NO_ROOM;
            drop->fall_speed = 0;
            drop->status = DS_CARRIED;

            if (j < pickups->count - 1) {
                drop->next_item = drop + 1;
                drop++;
            } else {
                drop->next_item = nullptr;
            }
        }

        Vector_Clear(pickups);
    }

    Vector_Free(pickups);
}

static void M_InitialiseGameFlowDrops(const GF_LEVEL *const level)
{
    int32_t total_item_count = Item_GetLevelCount();
    for (int32_t i = 0; i < level->item_drops.count; i++) {
        const GF_DROP_ITEM_DATA *const data = &level->item_drops.data[i];

        ITEM *const item = M_GetCarrier(data->enemy_num);
        if (!item) {
            LOG_WARNING("%d does not refer to a loaded item", data->enemy_num);
            continue;
        }

        if (total_item_count + data->count > MAX_ITEMS) {
            LOG_WARNING("Too many items being loaded");
            return;
        }

        if (item->carried_item) {
            LOG_WARNING("Item %d is already carrying", data->enemy_num);
            continue;
        }

        if (!M_IsCarrierType(item->object_id)) {
            LOG_WARNING(
                "Item %d of type %d cannot carry items", data->enemy_num,
                item->object_id);
            continue;
        }

        if (data->count == 0) {
            LOG_WARNING(
                "There are no drop items defined for enemy %d",
                data->enemy_num);
            continue;
        }

        item->carried_item =
            GameBuf_Alloc(sizeof(CARRIED_ITEM) * data->count, GBUF_ITEMS);
        CARRIED_ITEM *drop = item->carried_item;
        for (int32_t j = 0; j < data->count; j++) {
            drop->object_id = data->object_ids[j];
            drop->spawn_num = NO_ITEM;
            drop->room_num = NO_ROOM;
            drop->fall_speed = 0;

            if (ObjectFamily_Has(drop->object_id, OBJ_FAMILY_PICKUP)) {
                drop->status = DS_CARRIED;
                total_item_count++;
            } else {
                LOG_WARNING(
                    "Items of type %d cannot be carried", drop->object_id);
                drop->object_id = NO_OBJECT;
                drop->status = DS_COLLECTED;
            }

            if (j < data->count - 1) {
                drop->next_item = drop + 1;
                drop++;
            } else {
                drop->next_item = nullptr;
            }
        }
    }
}

void Carrier_InitialiseLevel(const GF_LEVEL *const level)
{
    m_AnimatingCount = 0;
    if (g_GameFlow.enable_tr2_item_drops) {
        M_InitialiseDataDrops();
    } else {
        M_InitialiseGameFlowDrops(level);
    }
}

int32_t Carrier_GetItemCount(const int16_t item_num)
{
    const ITEM *const carrier = M_GetCarrier(item_num);
    if (carrier == nullptr) {
        return 0;
    }

    const CARRIED_ITEM *item = carrier->carried_item;
    int32_t count = 0;
    while (item != nullptr) {
        if (item->object_id != NO_OBJECT) {
            count++;
        }
        item = item->next_item;
    }

    return count;
}

bool Carrier_IsItemCarried(const int16_t item_num)
{
    // This only applies to TR2-style drops; gameflow drop item numbers are not
    // assigned until they are dropped, so this would always logically be false.
    const ITEM *const item = Item_Get(item_num);
    return item->room_num == NO_ROOM;
}

DROP_STATUS Carrier_GetSaveStatus(const CARRIED_ITEM *item)
{
    if (item->status == DS_DROPPED) {
        const ITEM *const pickup = M_GetOwnPickup(item);
        return pickup == nullptr || !pickup->is_visible ? DS_COLLECTED
                                                        : DS_DROPPED;
    }
    return item->status;
}

void Carrier_SyncItem(CARRIED_ITEM *const carried_item)
{
    // A collected drop's slot may hold another item by now.
    if (carried_item->status == DS_COLLECTED) {
        return;
    }
    ITEM *const pickup_item = M_GetOwnPickup(carried_item);
    if (pickup_item == nullptr) {
        return;
    }

    switch (carried_item->status) {
    case DS_CARRIED:
        if (pickup_item->room_num != NO_ROOM) {
            Item_UpdateRoom(carried_item->spawn_num, NO_ROOM);
        }
        break;

    case DS_FALLING:
    case DS_DROPPED:
        pickup_item->pos = carried_item->pos;
        pickup_item->rot.y = carried_item->rot.y;
        pickup_item->fall_speed = carried_item->fall_speed;
        if (carried_item->status == DS_DROPPED) {
            M_Drop(pickup_item);
        } else {
            m_AnimatingCount++;
        }
        pickup_item->object_id = M_ConvertDroppedGun(pickup_item->object_id);
        Item_UpdateRoom(carried_item->spawn_num, carried_item->room_num);
        break;

    case DS_COLLECTED:
        break;
    }
}

void Carrier_TestItemDrops(const int16_t item_num)
{
    const ITEM *const carrier = Item_Get(item_num);
    CARRIED_ITEM *item = M_GetFirstDropItem(carrier);
    if (item == nullptr) {
        return;
    }

    const OBJECT *const carrier_obj = Object_Get(carrier->object_id);
    const XYZ_32 drop_pos = carrier_obj->drop_pos_func != nullptr
        ? carrier_obj->drop_pos_func(carrier)
        : carrier->pos;

    // The enemy is killed (plus is not runaway) and is carrying at
    // least one item. Ensure that each item has not already spawned,
    // convert guns to ammo if applicable, and spawn the items.
    do {
        if (item->status != DS_CARRIED) {
            continue;
        }

        if (item->spawn_num == NO_ITEM) {
            // This is a gameflow-defined drop, so a spawn number is required.
            const OBJECT_ID obj_id = M_ConvertDroppedGun(item->object_id);
            item->spawn_num = Item_Spawn(carrier, obj_id);
        } else {
            // TR2-style item drops will already have a spawn number.
            Item_UpdateRoom(item->spawn_num, carrier->room_num);
            ITEM *const pickup = Item_Get(item->spawn_num);
            pickup->pos = carrier->pos;
            if (g_Rules.carrier.inherit_facing) {
                pickup->rot = carrier->rot;
            }
            M_Drop(pickup);
        }

        ITEM *const pickup = Item_Get(item->spawn_num);
        if (M_ShouldSnapDrop(pickup)) {
            int16_t room_num = carrier->room_num;
            pickup->pos.x = ROUND_TO_SECTOR(drop_pos.x) + WALL_L / 2;
            pickup->pos.z = ROUND_TO_SECTOR(drop_pos.z) + WALL_L / 2;
            const SECTOR *const sector = Room_GetSector(pickup->pos, &room_num);
            pickup->pos.y = Room_GetHeight(
                sector,
                (XYZ_32) { pickup->pos.x, carrier->pos.y, pickup->pos.z });
        }

        item->status = DS_FALLING;
        m_AnimatingCount++;

        if (item->room_num != NO_ROOM) {
            // Handle reloading a save with a falling or landed item.
            pickup->pos = item->pos;
            pickup->fall_speed = item->fall_speed;
            Item_UpdateRoom(item->spawn_num, item->room_num);
        }

    } while ((item = item->next_item) != nullptr);
}

void Carrier_OnItemDestroyed(const int16_t item_num)
{
    for (int32_t i = 0; i < Item_GetTotalCount(); i++) {
        CARRIED_ITEM *item = Item_Get(i)->carried_item;
        for (; item != nullptr; item = item->next_item) {
            if (item->spawn_num != item_num || item->status == DS_COLLECTED) {
                continue;
            }
            if (item->status == DS_FALLING && m_AnimatingCount > 0) {
                m_AnimatingCount--;
            }
            item->status = DS_COLLECTED;
        }
    }
}

void Carrier_AnimateDrops(void)
{
    if (m_AnimatingCount == 0) {
        return;
    }

    // Make items that spawn in mid-air or water gracefully fall to the floor.
    for (int32_t i = 0; i < Item_GetLevelCount(); i++) {
        const ITEM *const carrier = Item_Get(i);
        CARRIED_ITEM *item = carrier->carried_item;
        while (item != nullptr) {
            M_AnimateDrop(item);
            item = item->next_item;
        }
    }
}
