#include <trx/core/log.h>
#include <trx/core/math/const.h>
#include <trx/core/math/trig.h>
#include <trx/core/memory.h>
#include <trx/core/strings.h>
#include <trx/core/utils.h>
#include <trx/core/vector.h>
#include <trx/debug.h>
#include <trx/game/const.h>
#include <trx/game/game_buf.h>
#include <trx/game/game_flow/common.h>
#include <trx/game/game_flow/util.h>
#include <trx/game/items.h>
#include <trx/game/level/finalize.h>
#include <trx/game/objects.h>
#include <trx/game/pathing/box.h>
#include <trx/game/pathing/const.h>
#include <trx/game/rooms.h>
#include <trx/version.h>

#include <string.h>

// How far a static must reach into the room next door before that room draws
// it. The bounds are turned corner by corner and carry a few units of slop,
// which any test on a bare touch would read as a reach.
#define M_MIN_REACH (WALL_L / 16)

// TR4 sets aside static IDs 50-59 for scenery that breaks. A vehicle breaks
// all ten, and gunfire breaks only the first eight.
#define M_SHATTER_FIRST 50
#define M_BURIAL_CHAMBERS 4
#define M_SHATTER_IMPACT_LAST 59
#define M_SHATTER_SHOT_LAST 57

// One placed static reaching one room. The placement is what bleeds, and what
// the level author has to move; the static it is placed from only says what
// the shape is.
typedef struct {
    int16_t draw_num;
    int16_t static_num;
    int16_t home_room;
    int16_t room_num;
} M_BLEED;

static inline BOUNDS_32 M_GetStaticBounds(const STATIC_MESH *const mesh)
{
    const STATIC_OBJECT_3D *const obj = Object_Get3DStatic(mesh->static_num);

    // The draw bounds are the object's own, and the mesh is drawn turned by
    // its Y rotation (see M_DrawSingleRoom). A box taken without that turn
    // sits askew of the mesh it stands for, and one at an angle the axes do
    // not share misses the portal it leans through.
    const int32_t xs[2] = { obj->draw_bounds.min.x, obj->draw_bounds.max.x };
    const int32_t zs[2] = { obj->draw_bounds.min.z, obj->draw_bounds.max.z };

    BOUNDS_32 bounds = {
        .min = {
            .x = INT32_MAX,
            .y = mesh->pos.y + obj->draw_bounds.min.y,
            .z = INT32_MAX,
        },
        .max = {
            .x = INT32_MIN,
            .y = mesh->pos.y + obj->draw_bounds.max.y,
            .z = INT32_MIN,
        },
    };
    for (int32_t i = 0; i < 2; i++) {
        for (int32_t j = 0; j < 2; j++) {
            const XYZ_32 corner = XYZ_32_OffsetLocalYaw(
                mesh->pos, (XYZ_32) { .x = xs[i], .z = zs[j] }, mesh->rot.y);
            bounds.min.x = MIN(bounds.min.x, corner.x);
            bounds.max.x = MAX(bounds.max.x, corner.x);
            bounds.min.z = MIN(bounds.min.z, corner.z);
            bounds.max.z = MAX(bounds.max.z, corner.z);
        }
    }

    return bounds;
}

// Reports how deep two boxes reach into one another, measured along the axis
// they share least. A box that only touches another reaches no depth at all.
static int32_t M_GetOverlapDepth(
    const BOUNDS_32 *const a, const BOUNDS_32 *const b)
{
    const int32_t x = MIN(a->max.x, b->max.x) - MAX(a->min.x, b->min.x);
    const int32_t y = MIN(a->max.y, b->max.y) - MAX(a->min.y, b->min.y);
    const int32_t z = MIN(a->max.z, b->max.z) - MAX(a->min.z, b->min.z);
    return MIN(MIN(x, y), z);
}

static void M_ComputePortalBounds(void)
{
    for (int32_t i = 0; i < Room_GetCount(); i++) {
        ROOM *const room = Room_Get(i);
        PORTALS *const portals = room->portals;
        if (portals == nullptr) {
            continue;
        }
        for (uint16_t p = 0; p < portals->count; p++) {
            PORTAL *const portal = &portals->portal[p];
            BOUNDS_32 *const bounds = &portal->bounds;
            bounds->min.x = room->pos.x + portal->vertex[0].x;
            bounds->min.y = room->pos.y + portal->vertex[0].y;
            bounds->min.z = room->pos.z + portal->vertex[0].z;
            bounds->max.x = room->pos.x + portal->vertex[0].x;
            bounds->max.y = room->pos.y + portal->vertex[0].y;
            bounds->max.z = room->pos.z + portal->vertex[0].z;
            for (int32_t k = 1; k < 4; k++) {
                bounds->min.x =
                    MIN(bounds->min.x, room->pos.x + portal->vertex[k].x);
                bounds->min.y =
                    MIN(bounds->min.y, room->pos.y + portal->vertex[k].y);
                bounds->min.z =
                    MIN(bounds->min.z, room->pos.z + portal->vertex[k].z);
                bounds->max.x =
                    MAX(bounds->max.x, room->pos.x + portal->vertex[k].x);
                bounds->max.y =
                    MAX(bounds->max.y, room->pos.y + portal->vertex[k].y);
                bounds->max.z =
                    MAX(bounds->max.z, room->pos.z + portal->vertex[k].z);
            }
        }
    }
}

// Reports every placed static that reaches past the room it stands in, as one
// list. A placement is what the level author has to move; the static it is
// placed from only says what the shape is.
static void M_ReportBleeds(const VECTOR *const bleeds)
{
    if (bleeds->count == 0) {
        return;
    }

    VECTOR *const named = Vector_Create(sizeof(int16_t));
    VECTOR *const rooms = Vector_Create(sizeof(int16_t));
    char *text = nullptr;

    for (int32_t i = 0; i < bleeds->count; i++) {
        const M_BLEED *const bleed = Vector_Get(bleeds, i);
        if (Vector_Contains(named, &bleed->draw_num)) {
            continue;
        }
        Vector_Add(named, &(int16_t) { bleed->draw_num });

        Vector_Clear(rooms);
        for (int32_t j = i; j < bleeds->count; j++) {
            const M_BLEED *const other = Vector_Get(bleeds, j);
            if (other->draw_num != bleed->draw_num
                || Vector_Contains(rooms, &other->room_num)) {
                continue;
            }
            // In room order, so the same placement reads the same way
            // whichever portal happened to reach it first.
            int32_t at = rooms->count;
            while (at > 0
                   && *(int16_t *)Vector_Get(rooms, at - 1) > other->room_num) {
                at--;
            }
            Vector_Insert(rooms, at, &(int16_t) { other->room_num });
        }

        char *list = nullptr;
        for (int32_t j = 0; j < rooms->count; j++) {
            const int16_t room_num = *(int16_t *)Vector_Get(rooms, j);
            char *const grown = list == nullptr
                ? String_Format("#%d", room_num)
                : String_Format("%s, #%d", list, room_num);
            Memory_FreePointer(&list);
            list = grown;
        }

        char *const grown = String_Format(
            "%s\n  - mesh #%d of static #%d in room #%d extends into %s %s",
            text != nullptr ? text : "", bleed->draw_num, bleed->static_num,
            bleed->home_room, rooms->count == 1 ? "room" : "rooms", list);
        Memory_FreePointer(&list);
        Memory_FreePointer(&text);
        text = grown;
    }

    LOG_WARNING("Statics found to extend beyond their room:%s", text);
    Memory_FreePointer(&text);
    Vector_Free(rooms);
    Vector_Free(named);
}

static void M_FixStaticsVisibility(void)
{
    int32_t total_rooms = Room_GetCount();
    int32_t draw_num = 0;
    VECTOR **room_stat_vecs =
        Memory_Alloc(sizeof(*room_stat_vecs) * total_rooms);

    // A flip swaps the two rooms of a pair in place, so the base slot always
    // holds the active variant. Statics of the alternate room store the base
    // slot, so that their owner lookup lands on the active variant after a
    // flip.
    int16_t *home_slots = Memory_Alloc(sizeof(int16_t) * total_rooms);
    for (int32_t i = 0; i < total_rooms; i++) {
        home_slots[i] = i;
    }
    for (int32_t i = 0; i < total_rooms; i++) {
        const ROOM *const room = Room_Get(i);
        if (room->flipped_room != NO_ROOM) {
            home_slots[room->flipped_room] = i;
        }
    }

    for (int32_t i = 0; i < total_rooms; i++) {
        room_stat_vecs[i] = Vector_Create(sizeof(STATIC_MESH));
        ROOM *const room = Room_Get(i);
        for (int32_t m = 0; m < room->num_static_meshes; m++) {
            STATIC_MESH *const static_mesh = &room->static_meshes[m];
            if (Object_IsValidStatid3D(static_mesh->static_num)) {
                ASSERT(draw_num < MAX_ITEMS);
                static_mesh->draw_num = draw_num++;
                static_mesh->room_num = home_slots[i];
                Vector_Add(room_stat_vecs[i], static_mesh);
            } else {
                LOG_WARNING(
                    "Invalid static 3D (id %d) in room %d",
                    static_mesh->static_num, i);
            }
        }
    }
    Memory_FreePointer(&home_slots);

    // A room lends out the statics it holds, not the ones it was lent. Reading
    // the vector as it grows would pass a mesh on from room to room, into ones
    // it never reaches.
    int32_t *own_counts = Memory_Alloc(sizeof(int32_t) * total_rooms);
    for (int32_t i = 0; i < total_rooms; i++) {
        own_counts[i] = room_stat_vecs[i]->count;
    }

    VECTOR *const bleeds = Vector_Create(sizeof(M_BLEED));
    for (int32_t i = 0; i < total_rooms; i++) {
        ROOM *const room = Room_Get(i);
        PORTALS *const portals = room->portals;
        if (portals == nullptr) {
            continue;
        }
        for (uint16_t p = 0; p < portals->count; p++) {
            const PORTAL *const portal = &portals->portal[p];
            ROOM *const dest_room = Room_Get(portal->room_num);
            if (room->flip_status != dest_room->flip_status) {
                continue;
            }
            const BOUNDS_32 dest_bounds = Room_GetRoomBounds(dest_room);
            for (int32_t m = 0; m < own_counts[i]; m++) {
                const STATIC_MESH *const mesh =
                    Vector_Get(room_stat_vecs[i], m);
                const BOUNDS_32 bounds = M_GetStaticBounds(mesh);
                // A static standing wholly past the wall reaches no portal,
                // so the room it reaches into answers for it instead.
                if (!Room_BoundsReachPortal(&bounds, portal)
                    && M_GetOverlapDepth(&bounds, &dest_bounds) < M_MIN_REACH) {
                    continue;
                }
                if (Vector_Contains(room_stat_vecs[portal->room_num], mesh)) {
                    continue;
                }
                Vector_Add(room_stat_vecs[portal->room_num], mesh);
                Vector_Add(
                    bleeds,
                    &(M_BLEED) {
                        .draw_num = mesh->draw_num,
                        .static_num = mesh->static_num,
                        .home_room = mesh->room_num,
                        .room_num = portal->room_num,
                    });
            }
        }
    }

    M_ReportBleeds(bleeds);
    Vector_Free(bleeds);

    Memory_FreePointer(&own_counts);

    int32_t total_needed = 0;
    for (int32_t i = 0; i < total_rooms; i++) {
        total_needed += room_stat_vecs[i]->count;
    }
    if (total_needed == 0) {
        for (int32_t i = 0; i < total_rooms; i++) {
            Vector_Free(room_stat_vecs[i]);
        }
        Memory_FreePointer(&room_stat_vecs);
    } else {
        STATIC_MESH *all_statics = GameBuf_Alloc(
            sizeof(STATIC_MESH) * total_needed, GBUF_ROOM_STATIC_MESHES);
        int32_t offset = 0;
        for (int32_t i = 0; i < total_rooms; i++) {
            ROOM *const room = Room_Get(i);
            room->static_meshes = &all_statics[offset];
            room->num_static_meshes = 0;
            VECTOR *vec = room_stat_vecs[i];
            for (int32_t m = 0; m < vec->count; m++) {
                room->static_meshes[room->num_static_meshes++] =
                    *(STATIC_MESH *)Vector_Get(vec, m);
            }
            offset += vec->count;
            Vector_Free(vec);
        }
        Memory_FreePointer(&room_stat_vecs);
    }
}

static void M_FixStaticsCollision(void)
{
    char *degenerate = nullptr;
    const int32_t count = Object_GetStaticObjects3DCount();
    for (int32_t i = 0; i < count; i++) {
        STATIC_OBJECT_3D *const obj = Object_Get3DStatic(i);
        if (!obj->loaded || !obj->collidable) {
            continue;
        }

        const XYZ_32 hitbox = {
            .x = obj->collision_bounds.max.x - obj->collision_bounds.min.x,
            .y = obj->collision_bounds.max.y - obj->collision_bounds.min.y,
            .z = obj->collision_bounds.max.z - obj->collision_bounds.min.z,
        };

        if (hitbox.x <= 0 && hitbox.y <= 0 && hitbox.z <= 0) {
            char *const grown = String_Format(
                "%s\n  - static #%d (%d x %d x %d)",
                degenerate != nullptr ? degenerate : "", i, hitbox.x, hitbox.y,
                hitbox.z);
            Memory_FreePointer(&degenerate);
            degenerate = grown;
            obj->collidable = false;
        }
    }

    if (degenerate != nullptr) {
        LOG_WARNING(
            "Collidable statics found to have degenerate hitboxes (their "
            "meshes will have no collision):%s",
            degenerate);
        Memory_FreePointer(&degenerate);
    }
}

static void M_MarkShatterableStatics(void)
{
    if (g_TRVersion < 4) {
        return;
    }

    const int32_t count = Object_GetStaticObjects3DCount();
    for (int32_t i = M_SHATTER_FIRST; i < count; i++) {
        STATIC_OBJECT_3D *const obj = Object_Get3DStatic(i);
        obj->shatter.by_impact = i <= M_SHATTER_IMPACT_LAST;
        obj->shatter.by_shot = i <= M_SHATTER_SHOT_LAST;
    }
}

static bool M_IsStopperStatic(
    const STATIC_MESH *const mesh, const SECTOR *const sector)
{
    const STATIC_OBJECT_3D *const obj = Object_Get3DStatic(mesh->static_num);
    const BOUNDS_16 *const bounds = &obj->collision_bounds;
    const int32_t floor_y = sector->floor.height;
    if (floor_y > mesh->pos.y - bounds->max.y + STEP_L * 2
        || floor_y >= mesh->pos.y - bounds->min.y) {
        return false;
    }

    const bool has_empty_bound = bounds->max.x == 0 || bounds->min.x == 0
        || bounds->max.z == 0 || bounds->min.z == 0;
    const bool straddles_origin =
        ((bounds->max.x ^ bounds->min.x) & 0x8000) != 0
        && ((bounds->max.z ^ bounds->min.z) & 0x8000) != 0;
    return has_empty_bound || straddles_origin;
}

static void M_MarkStatics(void)
{
    if (g_TRVersion != 4) {
        return;
    }

    const bool is_burial = GF_BadGetLevelNum() == M_BURIAL_CHAMBERS;
    for (int32_t i = 0; i < Room_GetCount(); i++) {
        // The original game skips these rooms of Burial Chambers.
        if (is_burial && (i == 16 || i == 19 || i == 23)) {
            continue;
        }
        const ROOM *const room = Room_Get(i);
        for (int32_t j = 0; j < room->num_static_meshes; j++) {
            const STATIC_MESH *const mesh = &room->static_meshes[j];
            SECTOR *const sector =
                Room_GetWorldSector(room, mesh->pos.x, mesh->pos.z);
            if (sector == nullptr || sector->box == NO_BOX) {
                continue;
            }
            const BOX_INFO *const box = Box_GetBox(sector->box);
            if ((box->overlap_index & BOX_BLOCKED) == 0
                && M_IsStopperStatic(mesh, sector)) {
                sector->stopper = true;
            }
        }
    }
}

void Level_Finalize_LoadRooms(LEVEL_CONTEXT *const ctx)
{
    M_ComputePortalBounds();
    M_FixStaticsCollision();
    M_MarkShatterableStatics();
    M_MarkStatics();
    M_FixStaticsVisibility();
    Room_InitialiseOverlapMap();
    Item_InitialiseDrawQueues();
}
