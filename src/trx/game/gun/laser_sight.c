#include <trx/game/gun/laser_sight.h>

#include <trx/game/collision/los.h>
#include <trx/game/fx/laser_sight.h>
#include <trx/game/gun/common.h>
#include <trx/game/gun/misc.h>
#include <trx/game/gun/registry.h>
#include <trx/game/gun/smashing.h>
#include <trx/game/items.h>
#include <trx/game/lara.h>
#include <trx/game/objects.h>
#include <trx/game/objects/families.h>
#include <trx/game/rooms.h>
#include <trx/game/spawn.h>
#include <trx/game/stats.h>

// The share of the line that the dot stands back from where the line ends,
// so that it does not sink into what it is on.
#define M_DOT_PULL_SHIFT 5

#define M_PISTOL_RECOIL_ANIM 3
#define M_RIFLE_RECOIL_ANIM 2

// Returns the creature nearest the start that the line meets before it ends,
// or nullptr where it meets none, and shortens the line to where it meets
// the creature.
static ITEM *M_FindCreature(const GAME_VECTOR start, GAME_VECTOR *const end)
{
    ITEM *best = nullptr;
    int32_t best_dist = INT32_MAX;
    for (int16_t item_num = 0; item_num < Item_GetTotalCount(); item_num++) {
        ITEM *const item = Item_Get(item_num);
        if (item->is_finished || item->hit_points <= 0 || !Item_IsInPlay(item)
            || !ObjectFamily_Has(item->object_id, OBJ_FAMILY_CREATURE)) {
            continue;
        }
        GAME_VECTOR hit = *end;
        if (!LOS_CheckItemIntersectSegment(&start, &hit, item)) {
            continue;
        }
        const int32_t dist = XYZ_32_GetDistance(start.pos, hit.pos);
        if (dist < best_dist) {
            best_dist = dist;
            best = item;
            *end = hit;
        }
    }
    return best;
}

static XYZ_32 M_PullBack(const XYZ_32 start, const XYZ_32 end)
{
    return (XYZ_32) {
        .x = end.x - ((end.x - start.x) >> M_DOT_PULL_SHIFT),
        .y = end.y - ((end.y - start.y) >> M_DOT_PULL_SHIFT),
        .z = end.z - ((end.z - start.z) >> M_DOT_PULL_SHIFT),
    };
}

void Gun_LaserSight_Aim(
    const LARA_GUN_TYPE gun_type, const GAME_VECTOR start, GAME_VECTOR target,
    const bool fire)
{
    const bool reaches = LOS_Check(&start, &target, true);
    ITEM *const creature = M_FindCreature(start, &target);
    Room_GetSector(target.pos, &target.room_num);

    const WEAPON_INFO *const weapon = Gun_Registry_Get(gun_type);
    if (fire && weapon->attachment.fire_func != nullptr) {
        weapon->attachment.fire_func(gun_type, start, target);
    } else if (fire && !Gun_ShootStatic(start, target)) {
        if (Gun_SmashItems(start, target, &target.pos, NO_OBJECT)
            == PROJECTILE_HIT_STOP) {
            Room_GetSector(target.pos, &target.room_num);
        } else if (creature != nullptr) {
            Stats_AddAmmoHits();
            Gun_HitTarget(creature, &start, &target, weapon->damage);
        } else if (!reaches) {
            Spawn_RicochetRay(start, target, 8, false);
        }
    }

    FX_LaserSight_SetDot(M_PullBack(start.pos, target.pos));
}

void Gun_LaserSight_PoseArms(void)
{
    LARA_INFO *const lara = Lara_GetLaraInfo();
    const LARA_GUN_TYPE gun_type = lara->gun_type;
    if (!Gun_Registry_IsValidType(gun_type)
        || Gun_GetAttachedAnimObject(gun_type) == NO_OBJECT) {
        return;
    }

    int32_t anim_idx;
    bool is_frame_absolute;
    switch (Gun_Registry_Get(gun_type)->type) {
    case WEAPON_TYPE_SINGLE_PISTOL:
        anim_idx = M_PISTOL_RECOIL_ANIM;
        is_frame_absolute = true;
        break;
    case WEAPON_TYPE_RIFLE:
        anim_idx = M_RIFLE_RECOIL_ANIM;
        is_frame_absolute = false;
        break;
    default:
        return;
    }

    const OBJECT *const obj = Object_Get(Gun_GetLaraAnim(gun_type));
    const ANIM *const anim = Object_GetAnim(obj, anim_idx);
    // The pistol draw code counts frames from the start of the level and the
    // rifle draw code from the start of the animation.
    const int16_t frame_num = is_frame_absolute ? (int16_t)anim->frame_base : 0;
    LARA_ARM *const arms[] = { &lara->left_arm, &lara->right_arm };
    for (int32_t i = 0; i < 2; i++) {
        arms[i]->anim_num = (int16_t)(obj->anim_idx + anim_idx);
        arms[i]->frame_num = frame_num;
        arms[i]->frame_base = anim->frame_ptr;
    }
}
