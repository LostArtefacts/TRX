#include <trx/game/gun/laser_sight.h>

#include <trx/game/collision/los.h>
#include <trx/game/fx/laser_sight.h>
#include <trx/game/gun/misc.h>
#include <trx/game/gun/registry.h>
#include <trx/game/gun/smashing.h>
#include <trx/game/items.h>
#include <trx/game/rooms.h>
#include <trx/game/spawn.h>
#include <trx/game/stats.h>

// The share of the line that the dot stands back from where the line ends,
// so that it does not sink into what it is on.
#define M_DOT_PULL_SHIFT 5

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
    ITEM *const creature = Gun_FindCreatureOnLine(start, &target);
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
