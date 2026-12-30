#include <trx/game/gun/smashing.h>

#include <trx/game/collision/los.h>
#include <trx/game/fx/debris.h>
#include <trx/game/gun/misc.h>
#include <trx/game/objects/families.h>
#include <trx/game/objects/general/smashable_switch.h>
#include <trx/game/rooms.h>
#include <trx/game/sound.h>
#include <trx/game/spawn.h>

#define M_STATIC_DEBRIS_FACES 128

// TODO: meh
extern void Smashable_Smash(int16_t item_num);

GUN_SMASH_POLICY Gun_GetSmashPolicy(const ITEM *const item)
{
    if (ObjectFamily_Has(item->object_id, OBJ_FAMILY_SHATTERABLE)) {
        return GUN_SMASH_POLICY_CONTINUE;
    }
    if (ObjectFamily_Has(item->object_id, OBJ_FAMILY_SMASHABLE)) {
        return GUN_SMASH_POLICY_STOP;
    }
    if (ObjectFamily_Has(item->object_id, OBJ_FAMILY_HEAVY_SHATTERABLE)) {
        return GUN_SMASH_POLICY_HEAVY;
    }
    return GUN_SMASH_POLICY_NONE;
}

void Gun_SmashItem(const int16_t item_num)
{
    ITEM *const item = Item_Get(item_num);

    switch (item->object_id) {
    case O_SMASHABLE_1:
    case O_SMASHABLE_4:
        Smashable_Smash(item_num);
        break;

    case O_BELL:
    case O_CARCASS:
    case O_FUSE_BOX:
    case O_SMASHABLE_2:
    case O_SMASHABLE_3:
        if (!Item_IsInPlay(item)) {
            Item_AddSimulated(item_num);
        }
        break;

    case O_SCION_ITEM_3:
        Gun_HitTarget(item, nullptr, nullptr, item->hit_points);
        break;

    case O_SMASHABLE_SWITCH_1:
    case O_SMASHABLE_SWITCH_2:
        SmashableSwitch_Shoot(item_num);
        break;

    default:
        break;
    }
}

void Gun_ShatterStatic(const STATIC_MESH *const mesh, const GAME_VECTOR hit_pos)
{
    FX_Debris_ShatterStatic(mesh, M_STATIC_DEBRIS_FACES, hit_pos.room_num, 0);
    Sound_Effect(SFX_HIT_ROCK, &mesh->pos, SPM_NORMAL);
    Room_ShatterStatic(mesh);
}

bool Gun_ShootStatic(const GAME_VECTOR start, const GAME_VECTOR target)
{
    GAME_VECTOR static_pos;
    const STATIC_MESH *const mesh =
        LOS_FindShatterableStatic(&start, &target, &static_pos);
    if (mesh == nullptr) {
        return false;
    }

    if (Gun_SmashItems(start, static_pos, nullptr, NO_OBJECT)
        != PROJECTILE_HIT_STOP) {
        Gun_ShatterStatic(mesh, static_pos);
        Spawn_RicochetRay(start, static_pos, 8, false);
    }
    return true;
}

PROJECTILE_HIT Gun_SmashItems(
    const GAME_VECTOR start, const GAME_VECTOR target,
    XYZ_32 *const out_hit_pos, const OBJECT_ID missile_obj_id)
{
    int32_t hits = 0;
    int16_t last_item_num = NO_ITEM;
    const bool is_heavy_missile =
        ObjectFamily_Has(missile_obj_id, OBJ_FAMILY_HEAVY_MISSILE);
    while (true) {
        const int16_t item_num = LOS_CheckSmashable(start, target, out_hit_pos);
        if (item_num == NO_ITEM || item_num == last_item_num) {
            break;
        }
        last_item_num = item_num;

        const ITEM *const item = Item_Get(item_num);
        const GUN_SMASH_POLICY policy = Gun_GetSmashPolicy(item);
        switch (policy) {
        case GUN_SMASH_POLICY_HEAVY:
            if (is_heavy_missile) {
                Gun_SmashItem(item_num);
            }
            return PROJECTILE_HIT_STOP;
        case GUN_SMASH_POLICY_STOP:
            Gun_SmashItem(item_num);
            if (SmashableSwitch_Is(item->object_id)
                && missile_obj_id == NO_OBJECT && out_hit_pos != nullptr) {
                Spawn_Ricochet(
                    (GAME_VECTOR) {
                        .x = out_hit_pos->x - ((out_hit_pos->x - start.x) >> 5),
                        .y = out_hit_pos->y - ((out_hit_pos->y - start.y) >> 5),
                        .z = out_hit_pos->z - ((out_hit_pos->z - start.z) >> 5),
                        .room_num = start.room_num,
                    },
                    false);
            }
            return PROJECTILE_HIT_STOP;
        case GUN_SMASH_POLICY_CONTINUE:
            Gun_SmashItem(item_num);
            hits++;
            break;
        default:
            break;
        }
    }
    return hits > 0 ? PROJECTILE_HIT_SHATTER : PROJECTILE_HIT_NONE;
}
