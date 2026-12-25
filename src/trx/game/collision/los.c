#include <trx/game/collision/los.h>

#include <trx/core/utils.h>
#include <trx/game/collision/common.h>
#include <trx/game/items.h>
#include <trx/game/matrix.h>
#include <trx/game/objects.h>
#include <trx/game/objects/families.h>
#include <trx/game/rooms.h>

#include <math.h>

#define M_CLIP_1 8
#define M_CLIP_2 8
#define M_MAX_LOS_ROOMS 200

static int32_t m_LOSRooms[M_MAX_LOS_ROOMS] = {};
static int32_t m_LOSNumRooms = 0;

static inline bool M_TryPushLOSRoom(const int16_t room_num)
{
    if (m_LOSNumRooms < M_MAX_LOS_ROOMS) {
        m_LOSRooms[m_LOSNumRooms++] = room_num;
        return true;
    }
    return false;
}

static inline bool M_ResetLOSRooms(const int16_t room_num)
{
    m_LOSNumRooms = 0;
    return M_TryPushLOSRoom(room_num);
}

static inline bool M_RoomInLOSRooms(const int16_t room_num)
{
    for (int32_t i = 0; i < m_LOSNumRooms; i++) {
        if (m_LOSRooms[i] == room_num) {
            return true;
        }
    }
    return false;
}

static XYZ_32 M_GetMidPos(const ITEM *const item)
{
    const BOUNDS_16 *const bounds = Item_GetBoundsAccurate(item);
    const XYZ_32 mid = {
        .x = (bounds->min.x + bounds->max.x) / 2,
        .y = (bounds->min.y + bounds->max.y) / 2,
        .z = (bounds->min.z + bounds->max.z) / 2,
    };

    Matrix_PushUnit();
    Matrix_Rot16(item->rot);
    Matrix_TranslateRel32(mid);
    const XYZ_32 pos = {
        .x = item->pos.x + (g_MatrixPtr->_03 >> W2V_SHIFT),
        .y = item->pos.y + (g_MatrixPtr->_13 >> W2V_SHIFT),
        .z = item->pos.z + (g_MatrixPtr->_23 >> W2V_SHIFT),
    };
    Matrix_Pop();

    return pos;
}

// Returns how far the line moves along one axis per sector along another.
static int32_t M_GetSlope(const int32_t delta, const int32_t span)
{
    return ((int64_t)delta * WALL_L) / span;
}

static int32_t M_ApplySlope(const int32_t slope, const int32_t delta)
{
    return ((int64_t)slope * delta) >> WALL_SHIFT;
}

static int32_t M_CheckX(
    const GAME_VECTOR *const start, GAME_VECTOR *const target)
{
    const int32_t dx = target->x - start->x;
    if (dx == 0) {
        return 1;
    }

    const int32_t dy = M_GetSlope(target->y - start->y, dx);
    const int32_t dz = M_GetSlope(target->z - start->z, dx);

    int16_t room_num = start->room_num;
    int16_t last_room_num = start->room_num;

    M_ResetLOSRooms(room_num);

    if (dx < 0) {
        XYZ_32 cur_pos;
        cur_pos.x = ROUND_TO_SECTOR(start->x);
        cur_pos.y = start->y + M_ApplySlope(dy, cur_pos.x - start->x);
        cur_pos.z = start->z + M_ApplySlope(dz, cur_pos.x - start->x);

        while (cur_pos.x > target->x) {
            XYZ_32 sample_pos = cur_pos;

            {
                const SECTOR *const sector =
                    Room_GetSector(sample_pos, &room_num);
                const int32_t height = Room_GetHeight(sector, sample_pos);
                const int32_t ceiling = Room_GetCeiling(sector, sample_pos);
                if (cur_pos.y > height || cur_pos.y < ceiling) {
                    target->pos = cur_pos;
                    target->room_num = room_num;
                    return -1;
                }
            }

            if (room_num != last_room_num) {
                last_room_num = room_num;
                M_TryPushLOSRoom(room_num);
            }

            sample_pos.x -= 1;

            {
                const SECTOR *const sector =
                    Room_GetSector(sample_pos, &room_num);
                const int32_t height = Room_GetHeight(sector, sample_pos);
                const int32_t ceiling = Room_GetCeiling(sector, sample_pos);
                if (cur_pos.y > height || cur_pos.y < ceiling) {
                    target->pos = cur_pos;
                    target->room_num = last_room_num;
                    return 0;
                }
            }

            cur_pos.x -= WALL_L;
            cur_pos.y -= dy;
            cur_pos.z -= dz;
        }
    } else {
        XYZ_32 cur_pos;
        cur_pos.x = ROUND_TO_SECTOR_END(start->x);
        cur_pos.y = start->y + M_ApplySlope(dy, cur_pos.x - start->x);
        cur_pos.z = start->z + M_ApplySlope(dz, cur_pos.x - start->x);

        while (cur_pos.x < target->x) {
            XYZ_32 sample_pos = cur_pos;

            {
                const SECTOR *const sector =
                    Room_GetSector(sample_pos, &room_num);
                const int32_t height = Room_GetHeight(sector, sample_pos);
                const int32_t ceiling = Room_GetCeiling(sector, sample_pos);
                if (cur_pos.y > height || cur_pos.y < ceiling) {
                    target->pos = cur_pos;
                    target->room_num = room_num;
                    return -1;
                }
            }

            if (room_num != last_room_num) {
                last_room_num = room_num;
                M_TryPushLOSRoom(room_num);
            }

            sample_pos.x += 1;

            {
                const SECTOR *const sector =
                    Room_GetSector(sample_pos, &room_num);
                const int32_t height = Room_GetHeight(sector, sample_pos);
                const int32_t ceiling = Room_GetCeiling(sector, sample_pos);
                if (cur_pos.y > height || cur_pos.y < ceiling) {
                    target->pos = cur_pos;
                    target->room_num = last_room_num;
                    return 0;
                }
            }

            cur_pos.x += WALL_L;
            cur_pos.y += dy;
            cur_pos.z += dz;
        }
    }

    target->room_num = room_num;
    return 1;
}

static int32_t M_CheckZ(
    const GAME_VECTOR *const start, GAME_VECTOR *const target)
{
    const int32_t dz = target->z - start->z;
    if (dz == 0) {
        return 1;
    }

    const int32_t dx = M_GetSlope(target->x - start->x, dz);
    const int32_t dy = M_GetSlope(target->y - start->y, dz);

    int16_t room_num = start->room_num;
    int16_t last_room_num = start->room_num;

    M_ResetLOSRooms(room_num);

    if (dz < 0) {
        XYZ_32 cur_pos;
        cur_pos.z = ROUND_TO_SECTOR(start->z);
        cur_pos.x = start->x + M_ApplySlope(dx, cur_pos.z - start->z);
        cur_pos.y = start->y + M_ApplySlope(dy, cur_pos.z - start->z);

        while (cur_pos.z > target->z) {
            XYZ_32 sample_pos = cur_pos;

            {
                const SECTOR *const sector =
                    Room_GetSector(sample_pos, &room_num);
                const int32_t height = Room_GetHeight(sector, sample_pos);
                const int32_t ceiling = Room_GetCeiling(sector, sample_pos);
                if (cur_pos.y > height || cur_pos.y < ceiling) {
                    target->pos = cur_pos;
                    target->room_num = room_num;
                    return -1;
                }
            }

            if (room_num != last_room_num) {
                last_room_num = room_num;
                M_TryPushLOSRoom(room_num);
            }

            sample_pos.z -= 1;

            {
                const SECTOR *const sector =
                    Room_GetSector(sample_pos, &room_num);
                const int32_t height = Room_GetHeight(sector, sample_pos);
                const int32_t ceiling = Room_GetCeiling(sector, sample_pos);
                if (cur_pos.y > height || cur_pos.y < ceiling) {
                    target->pos = cur_pos;
                    target->room_num = last_room_num;
                    return 0;
                }
            }

            cur_pos.z -= WALL_L;
            cur_pos.x -= dx;
            cur_pos.y -= dy;
        }
    } else {
        XYZ_32 cur_pos;
        cur_pos.z = ROUND_TO_SECTOR_END(start->z);
        cur_pos.x = start->x + M_ApplySlope(dx, cur_pos.z - start->z);
        cur_pos.y = start->y + M_ApplySlope(dy, cur_pos.z - start->z);

        while (cur_pos.z < target->z) {
            XYZ_32 sample_pos = cur_pos;

            {
                const SECTOR *const sector =
                    Room_GetSector(sample_pos, &room_num);
                const int32_t height = Room_GetHeight(sector, sample_pos);
                const int32_t ceiling = Room_GetCeiling(sector, sample_pos);
                if (cur_pos.y > height || cur_pos.y < ceiling) {
                    target->pos = cur_pos;
                    target->room_num = room_num;
                    return -1;
                }
            }

            if (room_num != last_room_num) {
                last_room_num = room_num;
                M_TryPushLOSRoom(room_num);
            }

            sample_pos.z += 1;

            {
                const SECTOR *const sector =
                    Room_GetSector(sample_pos, &room_num);
                const int32_t height = Room_GetHeight(sector, sample_pos);
                const int32_t ceiling = Room_GetCeiling(sector, sample_pos);
                if (cur_pos.y > height || cur_pos.y < ceiling) {
                    target->pos = cur_pos;
                    target->room_num = last_room_num;
                    return 0;
                }
            }

            cur_pos.z += WALL_L;
            cur_pos.x += dx;
            cur_pos.y += dy;
        }
    }

    target->room_num = room_num;
    return 1;
}

static int32_t M_ClipTargetSimple(
    const GAME_VECTOR *const start, GAME_VECTOR *const target)
{
    const SECTOR *sector = Room_GetSector(target->pos, &target->room_num);

    // This function exists because of issue #4070.
    int32_t dx = target->x - start->x;
    int32_t dy = target->y - start->y;
    int32_t dz = target->z - start->z;

    const int32_t height = Room_GetHeight(sector, target->pos);
    if (target->y > height && start->y < height) {
        target->y = height;
        target->x = start->x + dx * (height - start->y) / dy;
        target->z = start->z + dz * (height - start->y) / dy;
        return false;
    }

    const int32_t ceiling = Room_GetCeiling(sector, target->pos);
    if (target->y < ceiling && start->y > ceiling) {
        target->y = ceiling;
        target->x = start->x + dx * (ceiling - start->y) / dy;
        target->z = start->z + dz * (ceiling - start->y) / dy;
        return false;
    }

    return true;
}

static int32_t M_ClipTargetWithSlopes(
    const GAME_VECTOR *const start, GAME_VECTOR *const target)
{
    int16_t room_num = target->room_num;
    const SECTOR *sector = Room_GetSector(target->pos, &room_num);

    if (target->y > Room_GetHeight(sector, target->pos)) {
        const XYZ_32 origin = {
            start->x + ((M_CLIP_1 - 1) * (target->x - start->x) / M_CLIP_1),
            start->y + ((M_CLIP_1 - 1) * (target->y - start->y) / M_CLIP_1),
            start->z + ((M_CLIP_1 - 1) * (target->z - start->z) / M_CLIP_1),
        };
        XYZ_32 delta;
        for (int32_t i = M_CLIP_2 - 1; i > 0; i--) {
            delta.x = origin.x + (i * (target->x - origin.x) / M_CLIP_2);
            delta.y = origin.y + (i * (target->y - origin.y) / M_CLIP_2);
            delta.z = origin.z + (i * (target->z - origin.z) / M_CLIP_2);
            sector = Room_GetSector(delta, &room_num);
            if (delta.y < Room_GetHeight(sector, delta)) {
                break;
            }
        }

        target->pos = delta;
        target->room_num = room_num;
        return 0;
    }

    if (target->y < Room_GetCeiling(sector, target->pos)) {
        const XYZ_32 origin = {
            start->x + ((M_CLIP_1 - 1) * (target->x - start->x) / M_CLIP_1),
            start->y + ((M_CLIP_1 - 1) * (target->y - start->y) / M_CLIP_1),
            start->z + ((M_CLIP_1 - 1) * (target->z - start->z) / M_CLIP_1),
        };
        XYZ_32 delta;
        for (int32_t i = M_CLIP_2 - 1; i > 0; i--) {
            delta.x = origin.x + (i * (target->x - origin.x) / M_CLIP_2);
            delta.y = origin.y + (i * (target->y - origin.y) / M_CLIP_2);
            delta.z = origin.z + (i * (target->z - origin.z) / M_CLIP_2);

            sector = Room_GetSector(delta, &room_num);
            if (delta.y > Room_GetCeiling(sector, delta)) {
                break;
            }
        }

        target->pos = delta;
        target->room_num = room_num;
        return 0;
    }

    return 1;
}

// This routine transforms the world-space LOS segment [start,target] into the
// object's local coordinates (undoing its translation and Y-rotation), then
// performs a slab intersection test against that local AABB. The first
// smashable item hit is returned, or NO_ITEM if none.
//
// (AABB = Axis-Aligned Bounding Box. It's the rectangular box defined by
// bounds->min/max along X,Y,Z in the object's local space (no rotation).)
//
// @param start  World-space ray origin
// @param target World-space ray end
// @param bounds Object-local box to check
// @param pos    World-space position of the object
// @param rot_y  Y rotation of the object
// @return       Whether the box collides with the segment
static bool M_CheckBoxIntersectSegment(
    const GAME_VECTOR *const start, GAME_VECTOR *const target,
    const BOUNDS_16 *const bounds, const XYZ_32 pos, const int16_t rot_y)
{
    const double dx = target->x - start->x;
    const double dy = target->y - start->y;
    const double dz = target->z - start->z;

    // Translate into object-local space
    const double ox = start->x - pos.x;
    const double oy = start->y - pos.y;
    const double oz = start->z - pos.z;

    // Unrotate by -rot.y around Y axis
    const float c = cosf(-rot_y * M_PI / DEG_180);
    const float s = sinf(-rot_y * M_PI / DEG_180);
    const double lx = ox * c + oz * s;
    const double ly = oy;
    const double lz = oz * c - ox * s;
    const double ldx = dx * c + dz * s;
    const double ldy = dy;
    const double ldz = dz * c - dx * s;

    // Parametric interval [t0..t1] in Q14 fixed-point
    double t0 = 0.0;
    double t1 = 1.0;

    // X slab
    if (ldx != 0) {
        double t_near = (double)(bounds->min.x - lx) / ldx;
        double t_far = (double)(bounds->max.x - lx) / ldx;
        if (t_near > t_far) {
            SWAP(t_near, t_far);
        }
        if (t_near > t1 || t_far < t0) {
            return false;
        }
        CLAMPL(t0, t_near);
        CLAMPG(t1, t_far);
    } else if (lx < bounds->min.x || lx > bounds->max.x) {
        return false;
    }

    // Y slab
    if (ldy != 0) {
        double t_near = (double)(bounds->min.y - ly) / ldy;
        double t_far = (double)(bounds->max.y - ly) / ldy;
        if (t_near > t_far) {
            SWAP(t_near, t_far);
        }
        if (t_near > t1 || t_far < t0) {
            return false;
        }
        CLAMPL(t0, t_near);
        CLAMPG(t1, t_far);
    } else if (ly < bounds->min.y || ly > bounds->max.y) {
        return false;
    }

    // Z slab
    if (ldz != 0) {
        double t_near = (double)(bounds->min.z - lz) / ldz;
        double t_far = (double)(bounds->max.z - lz) / ldz;
        if (t_near > t_far) {
            SWAP(t_near, t_far);
        }
        if (t_near > t1 || t_far < t0) {
            return false;
        }
        CLAMPL(t0, t_near);
        CLAMPG(t1, t_far);
    } else if (lz < bounds->min.z || lz > bounds->max.z) {
        return false;
    }

    // world-space hit position = start + t0 * (target-start)
    target->x = start->x + t0 * dx;
    target->y = start->y + t0 * dy;
    target->z = start->z + t0 * dz;

    return true;
}

// Returns whether the segment passes through the bounding sphere of the last
// mesh of the item, which is the nearest mesh sphere the segment crosses.
static bool M_HitsLastMesh(
    const GAME_VECTOR *const start, const GAME_VECTOR *const target,
    const ITEM *const item)
{
    SPHERE spheres[34];
    const int32_t count = Collide_GetSpheres(item, spheres, false);
    if (count <= 0 || count > 34) {
        return false;
    }

    const double dx = target->x - start->x;
    const double dy = target->y - start->y;
    const double dz = target->z - start->z;
    const double len_sq = dx * dx + dy * dy + dz * dz;
    if (len_sq == 0.0) {
        return false;
    }

    int32_t best = -1;
    double best_dist = 0.0;
    for (int32_t i = 0; i < count; i++) {
        if ((item->mesh_bits & (1 << i)) == 0) {
            continue;
        }
        const SPHERE *const sphere = &spheres[i];
        const double cx = sphere->pos.x - start->x;
        const double cy = sphere->pos.y - start->y;
        const double cz = sphere->pos.z - start->z;
        const double t = (cx * dx + cy * dy + cz * dz) / len_sq;
        if (t < 0.0 || t > 1.0) {
            continue;
        }
        const double px = cx - t * dx;
        const double py = cy - t * dy;
        const double pz = cz - t * dz;
        if (px * px + py * py + pz * pz >= (double)SQUARE(sphere->r)) {
            continue;
        }
        const double dist = cx * cx + cy * cy + cz * cz;
        if (best < 0 || dist < best_dist) {
            best = i;
            best_dist = dist;
        }
    }
    return best == count - 1;
}

bool LOS_CheckItemIntersectSegment(
    const GAME_VECTOR *const start, GAME_VECTOR *const target,
    const ITEM *const item)
{
    return M_CheckBoxIntersectSegment(
        start, target, Item_GetBoundsAccurate(item), item->pos, item->rot.y);
}

const STATIC_MESH *LOS_FindShatterableStatic(
    const GAME_VECTOR *const start, const GAME_VECTOR *const target,
    GAME_VECTOR *const out_hit_pos)
{
    GAME_VECTOR end = *target;
    LOS_Check(start, &end, true);

    const STATIC_MESH *best_mesh = nullptr;
    int64_t best_dist = INT64_MAX;
    for (int32_t i = 0; i < Room_GetCount(); i++) {
        const ROOM *const room = Room_Get(i);
        for (int32_t j = 0; j < room->num_static_meshes; j++) {
            const STATIC_MESH *const mesh = &room->static_meshes[j];
            const STATIC_OBJECT_3D *const obj =
                Object_Get3DStatic(mesh->static_num);
            if (!obj->shatter.by_shot || !obj->collidable
                || Room_IsStaticShattered(mesh)) {
                continue;
            }

            GAME_VECTOR hit_pos = end;
            if (!M_CheckBoxIntersectSegment(
                    start, &hit_pos, &obj->collision_bounds, mesh->pos,
                    mesh->rot.y)) {
                continue;
            }

            const int64_t dist = SQUARE((int64_t)(hit_pos.x - start->x))
                + SQUARE((int64_t)(hit_pos.y - start->y))
                + SQUARE((int64_t)(hit_pos.z - start->z));
            if (dist < best_dist) {
                best_dist = dist;
                best_mesh = mesh;
                *out_hit_pos = hit_pos;
                out_hit_pos->room_num = mesh->room_num;
            }
        }
    }

    if (best_mesh != nullptr) {
        Room_GetSector(out_hit_pos->pos, &out_hit_pos->room_num);
    }
    return best_mesh;
}

// Smashes all objects along the ray path.
//
// @param start  World-space ray origin
// @param target World-space ray end
// @return       First smashable item's index, or NO_ITEM if none hit
int32_t LOS_CheckSmashable(
    const GAME_VECTOR start, const GAME_VECTOR target,
    XYZ_32 *const out_hit_pos)
{
    int32_t best_dist = INT32_MAX;
    int16_t best_item_num = NO_ITEM;

    for (int16_t item_num = 0; item_num < Item_GetTotalCount(); item_num++) {
        const ITEM *const item = Item_Get(item_num);
        if (item->is_finished) {
            continue;
        }
        if (!ObjectFamily_Has(item->object_id, OBJ_FAMILY_SMASHABLE)
            && !ObjectFamily_Has(item->object_id, OBJ_FAMILY_SHATTERABLE)
            && !ObjectFamily_Has(
                item->object_id, OBJ_FAMILY_HEAVY_SHATTERABLE)) {
            continue;
        }

        GAME_VECTOR hit_pos = target;
        if (!LOS_CheckItemIntersectSegment(&start, &hit_pos, item)) {
            continue;
        }
        if (ObjectFamily_Has(item->object_id, OBJ_FAMILY_SHOT_ON_LAST_MESH)
            && !M_HitsLastMesh(&start, &target, item)) {
            continue;
        }

        // Confirm item is reachable via visible rooms
        {
            GAME_VECTOR start_tmp = start;
            GAME_VECTOR target_tmp = {
                .pos = M_GetMidPos(item),
            };
            if (!LOS_Check(&start_tmp, &target_tmp, false)) {
                continue;
            }
        }

        // Ray segment intersects the object's local AABB
        const int32_t dist = Item_GetDistance(item, start.pos);
        if (dist < best_dist) {
            best_dist = dist;
            best_item_num = item_num;
            if (out_hit_pos != nullptr) {
                *out_hit_pos = hit_pos.pos;
            }
        }
    }

    return best_item_num;
}

bool LOS_Check(
    const GAME_VECTOR *const start, GAME_VECTOR *const target,
    const bool use_slope_clipping)
{
    const int32_t dx = ABS(target->x - start->x);
    const int32_t dz = ABS(target->z - start->z);

    int32_t los1;
    int32_t los2;
    if (dz > dx) {
        los1 = M_CheckX(start, target);
        los2 = M_CheckZ(start, target);
    } else {
        los1 = M_CheckZ(start, target);
        los2 = M_CheckX(start, target);
    }

    if (!los2) {
        return false;
    }

    if (dx == 0 && dz == 0) {
        target->room_num = start->room_num;
    }

    const bool clip_result =
        (use_slope_clipping ? M_ClipTargetWithSlopes(start, target)
                            : M_ClipTargetSimple(start, target));
    return clip_result && los1 == 1 && los2 == 1;
}
