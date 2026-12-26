#include <trx/core/math/func.h>
#include <trx/core/utils.h>
#include <trx/game/collision/common.h>
#include <trx/game/creature.h>
#include <trx/game/lara.h>
#include <trx/game/objects.h>
#include <trx/game/objects/projectiles/grenade_tr4.h>
#include <trx/game/pathing.h>
#include <trx/game/random.h>
#include <trx/game/rooms.h>
#include <trx/game/sparks.h>

// clang-format off
#define M_HIT_POINTS      40
#define M_RADIUS          (WALL_L / 10) // = 102
#define M_PIVOT           50
#define M_DAMAGE          15
#define M_WALK_TURN       (DEG_1 * 5) // = 910
#define M_RUN_TURN        (DEG_1 * 10) // = 1820
#define M_AIM_TURN        (DEG_1 * 10) // = 1820
#define M_VEHICLE_TURN    (DEG_1 * 2) // = 364
#define M_SHOOT_RANGE     SQUARE(WALL_L * 3) // = 9437184
#define M_WALK_RANGE      SQUARE(WALL_L * 2) // = 4194304
#define M_SHOT_DELAY      5
#define M_BLIND_TIME      100
#define M_GRENADE_FRAME   20
#define M_GRENADE_SPEED   128
#define M_GRENADE_SMOKE   32
#define M_GRENADE_PUFFS   5
#define M_GRENADE_LOB     1024
#define M_GRENADE_SPREAD  0x1FF
#define M_SUPER_MASK      3
// clang-format on

typedef enum {
    // clang-format off
    M_ANIM_STOP      = 12,
    M_ANIM_STOP_TURN = 17,
    M_ANIM_DEATH     = 19,
    M_ANIM_BLIND     = 28,
    // clang-format on
} M_ANIM;

typedef enum {
    // clang-format off
    M_STATE_STOP          = 1,
    M_STATE_WALK          = 2,
    M_STATE_RUN           = 3,
    M_STATE_WAIT          = 4,
    M_STATE_SHOOT         = 5,
    M_STATE_WALK_SHOOT    = 6,
    M_STATE_DEATH         = 7,
    M_STATE_AIM           = 8,
    M_STATE_WALK_AIM      = 9,
    M_STATE_AIM_BURST     = 10,
    M_STATE_BURST         = 11,
    M_STATE_AIM_ALT       = 12,
    M_STATE_BURST_ALT     = 13,
    M_STATE_BURST_ALT_END = 14,
    M_STATE_GRENADE_AIM   = 15,
    M_STATE_GRENADE_FIRE  = 16,
    M_STATE_BLIND         = 17,
    // clang-format on
} M_STATE;

typedef struct {
    int32_t damage;
} M_PRIV;

static const CREATURE_GUN m_Gun = {
    .muzzle = { .pos = { 0, 300, 64 }, .mesh_num = 7 },
};

static void M_Initialise(const int16_t item_num)
{
    Creature_Initialise(item_num);
    ITEM *const item = Item_Get(item_num);
    Item_SwitchToAnim(item, M_ANIM_STOP, 0);
    item->current_anim_state = M_STATE_STOP;
    item->goal_anim_state = M_STATE_STOP;
}

static bool M_IsFollowDone(
    const ITEM *const item, const CREATURE *const soldier,
    const int32_t lara_dist)
{
    return (item->ai_bits & AI_FOLLOW) != 0
        && (soldier->reached_goal || lara_dist > M_WALK_RANGE);
}

static void M_FireGrenade(
    const ITEM *const item, const int16_t torso_x, const int16_t torso_y)
{
    XYZ_32 pos = m_Gun.muzzle.pos;
    Collide_GetJointAbsPosition(item, &pos, m_Gun.muzzle.mesh_num);
    const XYZ_32 smoke_pos = pos;

    int16_t room_num = item->room_num;
    const SECTOR *const sector = Room_GetSector(pos, &room_num);
    if (Room_GetHeight(sector, pos) < pos.y) {
        pos.x = item->pos.x;
        pos.z = item->pos.z;
        room_num = item->room_num;
    }

    for (int32_t i = 0; i < M_GRENADE_PUFFS; i++) {
        Sparks_TriggerGunSmoke(
            (GAME_VECTOR) { .pos = smoke_pos, .room_num = item->room_num },
            true, LGT_GRENADE, M_GRENADE_SMOKE);
    }

    // A grenade is a super grenade one time in four.
    const GRENADE_TR4_KIND kind = (Random_GetControl() & M_SUPER_MASK) != 0
        ? GRENADE_TR4_KIND_NORMAL
        : GRENADE_TR4_KIND_SUPER;
    Grenade_TR4_Fire(
        pos, room_num,
        (XYZ_16) { .x = torso_x + item->rot.x, .y = torso_y + item->rot.y },
        M_GRENADE_SPEED, kind);
}

static void M_Die(ITEM *const item)
{
    if (item->current_anim_state == M_STATE_DEATH) {
        return;
    }
    Item_SwitchToAnim(item, M_ANIM_DEATH, 0);
    item->current_anim_state = M_STATE_DEATH;
}

static void M_Control(const int16_t item_num)
{
    if (!Creature_Activate(item_num)) {
        return;
    }

    ITEM *const item = Item_Get(item_num);
    CREATURE *const soldier = item->creature_data;
    const M_PRIV *const p = item->priv;
    int16_t angle = 0;
    int16_t tilt = 0;
    int16_t torso_x = 0;
    int16_t torso_y = 0;
    int16_t head = 0;

    if (item->hit_points <= 0) {
        M_Die(item);
        goto finish;
    }

    ITEM *const lara_item = Lara_GetItem();
    const bool is_vehicle = Lara_Vehicle_IsMounted();
    if (item->ai_bits != 0) {
        Creature_GetAITarget(soldier);
    } else {
        soldier->enemy = lara_item;
    }

    AI_INFO info = {};
    Creature_AIInfo(item, &info);

    int32_t lara_dist;
    int16_t lara_angle;
    if (soldier->enemy == lara_item) {
        lara_dist = info.distance;
        lara_angle = info.angle;
    } else {
        const int32_t dx = lara_item->pos.x - item->pos.x;
        const int32_t dz = lara_item->pos.z - item->pos.z;
        lara_angle = (int16_t)(Math_Atan(dz, dx) - item->rot.y);
        lara_dist = SQUARE(dx) + SQUARE(dz);
    }

    const bool is_violent = soldier->enemy != lara_item;
    Creature_UpdateMood(item, &info, is_violent);
    if (is_vehicle && info.bite) {
        soldier->mood = MOOD_ESCAPE;
    }
    Creature_ApplyMood(item, &info, is_violent);
    angle = Creature_Turn(item, soldier->maximum_turn);

    if (item->hit_status) {
        Creature_AlertAllGuards(item_num);
    }

    switch (item->current_anim_state) {
    case M_STATE_STOP:
        head = lara_angle;
        soldier->flags = 0;
        soldier->maximum_turn = 0;

        if (Item_TestAnimEqual(item, M_ANIM_STOP_TURN)) {
            Creature_TurnTo(item, info.angle, M_AIM_TURN);
        } else if (item->ai_bits == AI_MODIFY || is_vehicle) {
            Creature_TurnTo(item, info.angle, M_VEHICLE_TURN);
        }

        if ((item->ai_bits & AI_GUARD) != 0) {
            head = Creature_AIGuard(soldier);
            if ((Random_GetControl() & 0xFF) == 0) {
                item->goal_anim_state = M_STATE_WAIT;
            }
        } else if (
            (item->ai_bits & AI_PATROL_1) != 0 && item->ai_bits != AI_MODIFY
            && !is_vehicle) {
            item->goal_anim_state = M_STATE_WALK;
            head = 0;
        } else if (Creature_CanTargetEnemy(item, &info)) {
            if (info.distance >= M_SHOOT_RANGE
                && info.zone_num == info.enemy_zone_num) {
                if (item->ai_bits != AI_MODIFY) {
                    item->goal_anim_state = M_STATE_WALK;
                }
            } else if ((Random_GetControl() & 1) != 0) {
                item->goal_anim_state = M_STATE_AIM;
            } else if ((Random_GetControl() & 1) != 0) {
                item->goal_anim_state = M_STATE_AIM_BURST;
            } else {
                item->goal_anim_state = M_STATE_AIM_ALT;
            }
        } else if (item->ai_bits == AI_MODIFY) {
            item->goal_anim_state = M_STATE_STOP;
        } else if (soldier->mood == MOOD_ESCAPE) {
            item->goal_anim_state = M_STATE_RUN;
        } else if (
            (soldier->alerted || soldier->mood != MOOD_BORED)
            && ((item->ai_bits & AI_FOLLOW) == 0
                || (!soldier->reached_goal && lara_dist <= M_WALK_RANGE))) {
            if (soldier->mood != MOOD_BORED && info.distance > M_WALK_RANGE) {
                item->goal_anim_state = M_STATE_RUN;
            } else {
                item->goal_anim_state = M_STATE_WALK;
            }
        } else {
            item->goal_anim_state = M_STATE_STOP;
        }
        break;

    case M_STATE_WAIT:
        head = lara_angle;
        soldier->flags = 0;
        soldier->maximum_turn = 0;

        if ((item->ai_bits & AI_GUARD) != 0) {
            head = Creature_AIGuard(soldier);
            if ((Random_GetControl() & 0xFF) == 0) {
                item->goal_anim_state = M_STATE_STOP;
            }
        } else if (
            Creature_CanTargetEnemy(item, &info) || soldier->mood != MOOD_BORED
            || !info.ahead || item->ai_bits == AI_MODIFY || is_vehicle) {
            item->goal_anim_state = M_STATE_STOP;
        }
        break;

    case M_STATE_WALK:
        head = lara_angle;
        soldier->flags = 0;
        soldier->maximum_turn = M_WALK_TURN;

        if ((item->ai_bits & AI_PATROL_1) != 0) {
            item->goal_anim_state = M_STATE_WALK;
        } else if (
            is_vehicle && (item->ai_bits == AI_MODIFY || item->ai_bits == 0)) {
            item->goal_anim_state = M_STATE_STOP;
        } else if (soldier->mood == MOOD_ESCAPE) {
            item->goal_anim_state = M_STATE_RUN;
        } else if (
            (item->ai_bits & AI_GUARD) != 0
            || M_IsFollowDone(item, soldier, lara_dist)) {
            item->goal_anim_state = M_STATE_STOP;
        } else if (Creature_CanTargetEnemy(item, &info)) {
            if (info.distance >= M_SHOOT_RANGE
                && info.zone_num == info.enemy_zone_num) {
                item->goal_anim_state = M_STATE_WALK_AIM;
            } else {
                item->goal_anim_state = M_STATE_STOP;
            }
        } else if (soldier->mood == MOOD_BORED && info.ahead) {
            item->goal_anim_state = M_STATE_STOP;
        } else if (
            soldier->mood != MOOD_BORED && info.distance > M_WALK_RANGE) {
            item->goal_anim_state = M_STATE_RUN;
        }
        break;

    case M_STATE_RUN:
        if (info.ahead) {
            head = info.angle;
        }
        soldier->maximum_turn = M_RUN_TURN;
        tilt = angle / 2;

        if (is_vehicle && (item->ai_bits == AI_MODIFY || item->ai_bits == 0)) {
            item->goal_anim_state = M_STATE_WALK;
        } else if (
            (item->ai_bits & AI_GUARD) != 0
            || M_IsFollowDone(item, soldier, lara_dist)) {
            item->goal_anim_state = M_STATE_WALK;
        } else if (soldier->mood != MOOD_ESCAPE) {
            if (Creature_CanTargetEnemy(item, &info)) {
                item->goal_anim_state = M_STATE_WALK;
            } else if (
                soldier->mood == MOOD_BORED
                || (soldier->mood == MOOD_STALK
                    && (item->ai_bits & AI_FOLLOW) == 0
                    && info.distance < M_WALK_RANGE)) {
                item->goal_anim_state = M_STATE_WALK;
            }
        }
        break;

    case M_STATE_AIM:
    case M_STATE_AIM_BURST:
    case M_STATE_AIM_ALT:
        soldier->flags = 0;
        if (info.ahead) {
            torso_y = info.angle;
            torso_x = info.x_angle;
            if (!Creature_CanTargetEnemy(item, &info)) {
                item->goal_anim_state = M_STATE_STOP;
            } else if (item->current_anim_state == M_STATE_AIM) {
                item->goal_anim_state = M_STATE_SHOOT;
            } else if (item->current_anim_state == M_STATE_AIM_ALT) {
                item->goal_anim_state = M_STATE_BURST_ALT;
            } else if ((Random_GetControl() & 1) != 0) {
                item->goal_anim_state = M_STATE_BURST;
            } else {
                item->goal_anim_state = M_STATE_GRENADE_AIM;
            }
        }
        break;

    case M_STATE_WALK_AIM:
        soldier->flags = 0;
        if (info.ahead) {
            torso_y = info.angle;
            torso_x = info.x_angle;
            if (Creature_CanTargetEnemy(item, &info)) {
                item->goal_anim_state = M_STATE_WALK_SHOOT;
            } else {
                item->goal_anim_state = M_STATE_WALK;
            }
        }
        break;

    case M_STATE_GRENADE_AIM:
        if (info.ahead) {
            torso_y = info.angle;
            torso_x = info.x_angle;
        }
        break;

    case M_STATE_GRENADE_FIRE:
        if (info.ahead) {
            torso_y = info.angle;
            torso_x = info.x_angle;
            if (info.distance > M_SHOOT_RANGE) {
                torso_x = (int16_t)(Math_Sqrt(info.distance) + torso_x
                                    - M_GRENADE_LOB);
            }
        }

        if (Item_TestFrameEqual(item, M_GRENADE_FRAME)) {
            if (soldier->enemy->speed == 0) {
                torso_x += (Random_GetControl() & M_GRENADE_SPREAD)
                    - (M_GRENADE_SPREAD + 1) / 2;
                torso_y += (Random_GetControl() & M_GRENADE_SPREAD)
                    - (M_GRENADE_SPREAD + 1) / 2;
            }
            M_FireGrenade(item, torso_x, torso_y);
            if (Creature_CanTargetEnemy(item, &info)) {
                item->goal_anim_state = M_STATE_GRENADE_AIM;
            }
        }
        break;

    case M_STATE_BURST:
    case M_STATE_BURST_ALT:
    case M_STATE_SHOOT:
    case M_STATE_WALK_SHOOT:
        if ((item->current_anim_state == M_STATE_BURST
             || item->current_anim_state == M_STATE_BURST_ALT)
            && item->goal_anim_state != M_STATE_STOP
            && item->goal_anim_state != M_STATE_BURST_ALT_END
            && (soldier->mood == MOOD_ESCAPE
                || !Creature_CanTargetEnemy(item, &info))) {
            item->goal_anim_state = item->current_anim_state == M_STATE_BURST
                ? M_STATE_STOP
                : M_STATE_BURST_ALT_END;
        }

        if (info.ahead) {
            torso_y = info.angle;
            torso_x = info.x_angle;
        }

        if (soldier->flags == 0) {
            Creature_Shoot(item, &info, &m_Gun, torso_y, p->damage);
            soldier->flags = M_SHOT_DELAY;
        } else {
            soldier->flags--;
        }
        break;

    case M_STATE_BLIND:
        if (Lara_GetLaraInfo()->blind_timer == 0
            && (Random_GetControl() & 0x7F) == 0) {
            item->goal_anim_state = M_STATE_WAIT;
        }
        break;

    default:
        break;
    }

    if (Lara_GetLaraInfo()->blind_timer > M_BLIND_TIME
        && item->current_anim_state != M_STATE_BLIND) {
        soldier->maximum_turn = 0;
        Item_SwitchToAnim(item, M_ANIM_BLIND, Random_GetControl() & 7);
        item->current_anim_state = M_STATE_BLIND;
    }

finish:
    Creature_Tilt(item, tilt);
    Creature_Joint(item, 0, torso_y);
    Creature_Joint(item, 1, torso_x);
    Creature_Joint(item, 2, head);
    Creature_Animate(item_num, angle, 0);
}

static void M_Setup(OBJECT *const obj)
{
    if (!obj->loaded) {
        return;
    }

    obj->initialise_func = M_Initialise;
    obj->collision_func = Creature_Collision;
    obj->control_func = M_Control;

    obj->shadow_size = UNIT_SHADOW / 2;
    obj->radius = M_RADIUS;
    obj->pivot_length = M_PIVOT;

    obj->priv_size = sizeof(M_PRIV);
    obj->intelligent = true;
    obj->save_flags = true;
    obj->save_anim = true;
    obj->save_hitpoints = true;
    obj->save_position = true;

    Object_GetBone(obj, 0)->rot.x = true;
    Object_GetBone(obj, 0)->rot.y = true;
    Object_GetBone(obj, 7)->rot.x = true;
    Object_GetBone(obj, 7)->rot.y = true;

    OBJECT_PROPERTIES(
        obj, ITEM_PROPERTY_MAX_HIT_POINTS(M_HIT_POINTS),
        OBJECT_PROPERTY(
            M_PRIV, damage, M_DAMAGE, "Damage dealt by each shot that hits."));
}

REGISTER_OBJECT(O_SOLDIER_2, M_Setup)
