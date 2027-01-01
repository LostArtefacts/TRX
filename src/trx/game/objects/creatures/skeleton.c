#include <trx/core/utils.h>
#include <trx/game/creature.h>
#include <trx/game/fx/debris.h>
#include <trx/game/gun/misc.h>
#include <trx/game/lara.h>
#include <trx/game/objects.h>
#include <trx/game/objects/effects/body_part.h>
#include <trx/game/pathing.h>
#include <trx/game/random.h>
#include <trx/game/rooms.h>
#include <trx/game/sound.h>
#include <trx/game/sparks.h>
#include <trx/game/spawn.h>

// clang-format off
#define M_TOUCH_BITS         0b00000001'10000000'00000000 // = 0x18000
#define M_HIT_POINTS         15
#define M_REVIVE_HIT_POINTS  25
#define M_RADIUS             (WALL_L / 8) // = 128
#define M_PIVOT              50
#define M_DAMAGE             80
#define M_PROBE_DIST         870
#define M_PROBE_SIDE_DROP    512
#define M_SHIELD_MESH        (1 << 9)
#define M_BROKEN_MESH        11
#define M_BROKEN_FACES       (-24)
#define M_SHATTER_FACES      (-64)
#define M_SHATTER_FIRST      50
#define M_JOINT_HAND         16
#define M_SHOTGUN_RANGE      SQUARE(WALL_L * 7 / 2) // = 12845056
#define M_SHOTGUN_FRONT      (DEG_90 * 3 / 4) // = 12288
#define M_FOV                (DEG_90 * 5 / 8) // = 10240
#define M_SIDE_JUMP_ANGLE    (DEG_45)
#define M_SIDE_JUMP_FAR      (DEG_90 * 7 / 8) // = 14336
#define M_ALERT_RANGE        SQUARE(WALL_L) // = 1048576
#define M_FAR_RANGE          SQUARE(WALL_L * 2) // = 4194304
#define M_ATTACK_RANGE       SQUARE(WALL_L * 2 / 3) // = 465124
#define M_TURN_SLOW          (DEG_1 * 2) // = 364
#define M_TURN_ATTACK        (DEG_1 * 6) // = 1092
#define M_TURN_RUN           (DEG_1 * 7) // = 1274
#define M_FALL_HEIGHT        (WALL_L)
#define M_JUMP_FALL_HEIGHT   (WALL_L + STEP_L) // = 1280
// How fast the parts of a skeleton that falls apart fly off, at most.
#define M_GIB_SPEED          8
#define M_RISE_DEBRIS_SPEED  16
#define M_RISE_DEBRIS_FALL   32
#define M_RISE_SHADE         0x4210
#define M_RISE_FRAMES        32
#define M_RISE_DEBRIS_DROP   48
#define M_RISE_SPREAD        128
#define M_OCB_JUMP_RIGHT     1
#define M_OCB_JUMP_LEFT      2
#define M_OCB_LYING          3
// clang-format on

typedef enum {
    // clang-format off
    M_ANIM_RISE            = 0,
    M_ANIM_KNOCKED_FRONT   = 17,
    M_ANIM_KNOCKED_BACK    = 33,
    M_ANIM_JUMP_OUT_LEFT   = 34,
    M_ANIM_JUMP_OUT_RIGHT  = 37,
    M_ANIM_JUMP            = 40,
    M_ANIM_JUMP_AIR        = 43,
    M_ANIM_FALL            = 44,
    M_ANIM_LYING           = 46,
    M_ANIM_FALL_LYING      = 47,
    // clang-format on
} M_ANIM;

typedef enum {
    // clang-format off
    M_STATE_RISE           = 0,
    M_STATE_WAIT           = 1,
    M_STATE_STOP           = 2,
    M_STATE_GUARD_1        = 3,
    M_STATE_GUARD_2        = 4,
    M_STATE_REACT_1        = 5,
    M_STATE_REACT_2        = 6,
    M_STATE_SHIELD         = 7,
    M_STATE_ATTACK_1       = 8,
    M_STATE_ATTACK_2       = 9,
    M_STATE_ATTACK_BIG     = 10,
    M_STATE_ATTACK_END     = 11,
    M_STATE_KNOCKED_FRONT  = 12,
    M_STATE_KNOCKED_BACK   = 13,
    M_STATE_GET_UP         = 14,
    M_STATE_WALK           = 15,
    M_STATE_RUN            = 16,
    M_STATE_SHIELD_HIT     = 17,
    M_STATE_WALK_ATTACK    = 18,
    M_STATE_JUMP_OUT_LEFT  = 19,
    M_STATE_JUMP_OUT_RIGHT = 20,
    M_STATE_JUMP           = 21,
    M_STATE_LONG_JUMP      = 22,
    M_STATE_FALL           = 23,
    M_STATE_FALL_LYING     = 24,
    M_STATE_LYING          = 25,
    // clang-format on
} M_STATE;

typedef struct {
    int32_t damage;
} M_PRIV;

static const BITE m_Hit = {
    .pos = { .x = 180, .y = 0, .z = 0 },
    .mesh_num = 16,
};

static int32_t M_GetOCB(const ITEM *const item)
{
    TRX_VALUE value;
    if (!ObjectProperty_GetItemValue(item, "ocb", &value)) {
        return 0;
    }
    return value.as_int;
}

static void M_SetAnim(ITEM *const item, const M_ANIM anim, const M_STATE state)
{
    Item_SwitchToAnim(item, anim, 0);
    item->current_anim_state = state;
    item->goal_anim_state = state;
}

static void M_Initialise(const int16_t item_num)
{
    Creature_Initialise(item_num);
    ITEM *const item = Item_Get(item_num);
    switch (M_GetOCB(item)) {
    case M_OCB_JUMP_RIGHT:
        M_SetAnim(item, M_ANIM_JUMP_OUT_RIGHT, M_STATE_JUMP_OUT_RIGHT);
        break;
    case M_OCB_JUMP_LEFT:
        M_SetAnim(item, M_ANIM_JUMP_OUT_LEFT, M_STATE_JUMP_OUT_LEFT);
        break;
    case M_OCB_LYING:
        M_SetAnim(item, M_ANIM_LYING, M_STATE_LYING);
        Item_SetVisible(item, true);
        break;
    default:
        M_SetAnim(item, M_ANIM_RISE, M_STATE_RISE);
        break;
    }
}

// Zeroes the damage of everything except a blast.
static bool M_GunHit(
    ITEM *const item, const GAME_VECTOR *const start,
    const GAME_VECTOR *const hit_pos, int32_t *const damage)
{
    if (!Gun_IsBlastHit()) {
        *damage = 0;
        if (item->creature_data != nullptr) {
            item->creature_data->hurt_by_lara = true;
        }
    }
    return true;
}

static bool M_CanBeProjectileTarget(const ITEM *const item)
{
    return item->is_collidable && item->is_visible && item->hit_points > 0;
}

static ITEM_HIT_EFFECT M_GetHitEffect(const ITEM *const item)
{
    return ITEM_HIT_SMOKE;
}

static int32_t M_GetFloorAt(const ITEM *const item, const XYZ_32 pos)
{
    int16_t room_num = item->room_num;
    const SECTOR *const sector = Room_GetSector(pos, &room_num);
    return Room_GetHeight(sector, pos);
}

static int32_t M_GetFloorAtAngle(const ITEM *const item, const int16_t angle)
{
    XYZ_32 pos = XYZ_32_OffsetYaw(item->pos, angle, M_PROBE_DIST);
    pos.y = item->pos.y;
    return M_GetFloorAt(item, pos);
}

static bool M_CanJumpSide(
    const ITEM *const item, const int16_t near_angle, const int16_t far_angle)
{
    const int32_t near_height = M_GetFloorAtAngle(item, near_angle);
    const int32_t far_height = M_GetFloorAtAngle(item, far_angle);
    return ABS(far_height - item->pos.y) <= STEP_L
        && near_height + M_PROBE_SIDE_DROP < item->pos.y;
}

static void M_ShatterStatics(const ITEM *const item)
{
    // The hand is placed from the item as the game tick left it, not from the
    // last interpolated frame drawn.
    ITEM tick_item = *item;
    tick_item.enable_interpolation = false;
    XYZ_32 pos = {};
    Collide_GetJointAbsPosition(&tick_item, &pos, M_JOINT_HAND);
    const ROOM *const room = Room_Get(item->room_num);
    const SECTOR *const sector = Room_GetWorldSector(room, pos.x, pos.z);
    if (!sector->stopper) {
        return;
    }

    for (int32_t i = 0; i < room->num_static_meshes; i++) {
        STATIC_MESH *const mesh = &room->static_meshes[i];
        if (Room_IsStaticShattered(mesh)
            || ROUND_TO_SECTOR(mesh->pos.x) != ROUND_TO_SECTOR(pos.x)
            || ROUND_TO_SECTOR(mesh->pos.z) != ROUND_TO_SECTOR(pos.z)) {
            continue;
        }

        if (mesh->static_num < M_SHATTER_FIRST) {
            continue;
        }

        FX_Debris_ShatterStatic(mesh, M_SHATTER_FACES, item->room_num, 0);
        Sound_Effect(SFX_HIT_ROCK, &item->pos, SPM_NORMAL);
        Room_ShatterStatic(mesh);
    }
}

static void M_TurnToEnemy(
    ITEM *const item, CREATURE *const creature, const AI_INFO *const info)
{
    creature->maximum_turn = 0;
    if (ABS(info->angle) < M_TURN_ATTACK) {
        item->rot.y += info->angle;
    } else if (info->angle < 0) {
        item->rot.y -= M_TURN_ATTACK;
    } else {
        item->rot.y += M_TURN_ATTACK;
    }
}

static bool M_HitLara(
    const ITEM *const item, CREATURE *const creature, const int16_t speed,
    const int16_t angle)
{
    if (creature->flags != 0 || (item->touch_bits & M_TOUCH_BITS) == 0) {
        return false;
    }

    const M_PRIV *const p = item->priv;
    Lara_TakeDamage(p->damage, true);
    Creature_EffectEx(item, &m_Hit, speed, angle, Spawn_Blood);
    Sound_Effect(SFX_LARA_THUD, &item->pos, SPM_NORMAL);
    creature->flags = 1;
    return true;
}

static bool M_KnockDown(
    ITEM *const item, CREATURE *const creature, const AI_INFO *const info)
{
    const LARA_INFO *const lara = Lara_GetLaraInfo();
    if (!item->hit_status || lara->gun_type != LGT_SHOTGUN
        || info->distance >= M_SHOTGUN_RANGE) {
        return false;
    }

    switch (item->current_anim_state) {
    case M_STATE_SHIELD:
    case M_STATE_SHIELD_HIT:
    case M_STATE_KNOCKED_FRONT:
    case M_STATE_KNOCKED_BACK:
    case M_STATE_LYING:
        return false;
    default:
        break;
    }

    if (info->angle < M_SHOTGUN_FRONT && info->angle > -M_SHOTGUN_FRONT) {
        Item_SwitchToAnim(item, M_ANIM_KNOCKED_FRONT, 0);
        item->current_anim_state = M_STATE_KNOCKED_FRONT;
        item->rot.y += info->angle;
    } else {
        Item_SwitchToAnim(item, M_ANIM_KNOCKED_BACK, 0);
        item->current_anim_state = M_STATE_KNOCKED_BACK;
        item->rot.y += info->angle + DEG_180;
    }
    creature->lot.is_jumping = true;
    item->hit_points = M_REVIVE_HIT_POINTS;
    return true;
}

static void M_Fall(
    ITEM *const item, CREATURE *const creature, const M_ANIM anim,
    const M_STATE state)
{
    creature->maximum_turn = 0;
    Item_SwitchToAnim(item, anim, 0);
    item->current_anim_state = state;
    item->gravity = true;
}

// Throws up dust and a piece of debris where the skeleton climbs out of the
// ground.
static void M_TriggerRiseEffect(const ITEM *const item)
{
    const OBJECT *const debris = Object_Get(O_AHMET_MIP);
    if (!debris->loaded) {
        return;
    }

    int16_t room_num = item->room_num;
    const SECTOR *const sector = Room_GetSector(item->pos, &room_num);
    const XYZ_32 pos = {
        .x = item->pos.x + (Random_GetControl() & 0xFF) - M_RISE_SPREAD,
        .y = Room_GetHeight(sector, item->pos) - M_RISE_DEBRIS_DROP,
        .z = item->pos.z + (Random_GetControl() & 0xFF) - M_RISE_SPREAD,
    };
    const EFFECT *const effect = BodyPart_Create(&(BODY_PART_ARGS) {
        .pos = pos,
        .room_num = item->room_num,
        .mesh_idx = debris->mesh_idx,
        .shade = M_RISE_SHADE,
        .gib_flags = GIB_DEBRIS,
        .speed = M_RISE_DEBRIS_SPEED,
        .fall_speed = M_RISE_DEBRIS_FALL,
    });
    if (effect == nullptr) {
        return;
    }
    Sparks_TriggerRiseDust(pos, effect->rot.y);
}

static void M_Die(const int16_t item_num)
{
    Creature_Die(
        item_num,
        (CREATURE_DIE_ARGS) {
            .explode = true,
            .gib_flags = GIB_DEBRIS,
            .speed = M_GIB_SPEED,
            .fall_speed = M_GIB_SPEED,
            .sender = Lara_GetItem(),
        });
}

static void M_Control(const int16_t item_num)
{
    if (!Creature_Activate(item_num)) {
        return;
    }

    ITEM *const item = Item_Get(item_num);
    ITEM *const lara_item = Lara_GetItem();
    LARA_INFO *const lara = Lara_GetLaraInfo();
    CREATURE *const creature = item->creature_data;
    int16_t angle = 0;

    CREATURE_PROBE probe = {};
    Creature_ProbeAhead(item, M_PROBE_DIST, &probe);
    const bool has_shield = (item->mesh_bits & M_SHIELD_MESH) != 0;
    if (item->box_num == lara_item->box_num && has_shield) {
        probe.jump_ahead = false;
        probe.long_jump_ahead = false;
    }

    if (item->ai_bits != 0) {
        Creature_GetAITarget(creature);
    } else {
        creature->enemy = lara_item;
    }

    AI_INFO info = {};
    Creature_AIInfo(item, &info);

    if (M_KnockDown(item, creature, &info)) {
        Creature_Animate(item_num, 0, 0);
        return;
    }

    AI_INFO lara_info = info;
    if (creature->enemy != lara_item) {
        const int32_t dz = lara_item->pos.z - item->pos.z;
        const int32_t dx = lara_item->pos.x - item->pos.x;
        lara_info.angle = (int16_t)(Math_Atan(dz, dx) - item->rot.y);
        lara_info.distance = SQUARE(dz) + SQUARE(dx);
        lara_info.ahead = lara_info.angle > -DEG_90 && lara_info.angle < DEG_90;
    }

    Creature_UpdateMood(item, &info, true);
    if (!has_shield) {
        creature->mood = MOOD_ESCAPE;
    }
    Creature_ApplyMood(item, &info, true);
    angle = Creature_Turn(item, creature->maximum_turn);

    ITEM *const enemy = creature->enemy;
    creature->enemy = lara_item;
    if (item->hit_status || lara_info.distance < M_ALERT_RANGE
        || Creature_CanSeeEnemy(item, &lara_info)) {
        creature->alerted = true;
    }
    creature->enemy = enemy;

    bool jump_right = false;
    bool jump_left = false;
    if (item == lara->target && lara_info.distance > M_PROBE_DIST
        && lara_info.angle > -M_FOV && lara_info.angle < M_FOV) {
        jump_right = M_CanJumpSide(
            item, item->rot.y + M_SIDE_JUMP_ANGLE,
            item->rot.y + M_SIDE_JUMP_FAR);
        jump_left = M_CanJumpSide(
            item, item->rot.y - M_SIDE_JUMP_ANGLE,
            item->rot.y - M_SIDE_JUMP_FAR);
    }

    const bool has_shotgun = lara->gun_type == LGT_SHOTGUN;
    switch (item->current_anim_state) {
    case M_STATE_WAIT:
        if ((Random_GetControl() & 0xF) == 0) {
            item->goal_anim_state = M_STATE_STOP;
        }
        break;

    case M_STATE_STOP:
        creature->lot.is_jumping = false;
        creature->flags = 0;
        creature->maximum_turn = creature->mood == MOOD_BORED ? 0 : M_TURN_SLOW;
        if ((item->ai_bits & AI_GUARD) != 0
            || ((Random_GetControl() & 0x1F) == 0
                && (info.distance > M_ALERT_RANGE
                    || creature->mood != MOOD_ATTACK))) {
            if ((Random_GetControl() & 0x3F) == 0) {
                item->goal_anim_state = (Random_GetControl() & 1) != 0
                    ? M_STATE_GUARD_1
                    : M_STATE_GUARD_2;
            }
        } else if ((item->ai_bits & AI_PATROL_1) != 0) {
            item->goal_anim_state = M_STATE_WALK;
        } else if (probe.jump_ahead || probe.long_jump_ahead) {
            creature->maximum_turn = 0;
            Item_SwitchToAnim(item, M_ANIM_JUMP, 0);
            item->current_anim_state = M_STATE_JUMP;
            item->goal_anim_state =
                probe.long_jump_ahead ? M_STATE_LONG_JUMP : M_STATE_JUMP;
            creature->lot.is_jumping = true;
        } else if (jump_left) {
            M_SetAnim(item, M_ANIM_JUMP_OUT_LEFT, M_STATE_JUMP_OUT_LEFT);
        } else if (jump_right) {
            M_SetAnim(item, M_ANIM_JUMP_OUT_RIGHT, M_STATE_JUMP_OUT_RIGHT);
        } else if (creature->mood == MOOD_ESCAPE) {
            if (lara->target != item && info.ahead && !item->hit_status
                && has_shield) {
                item->goal_anim_state = M_STATE_STOP;
            } else {
                item->goal_anim_state = M_STATE_WALK;
            }
        } else if (
            creature->mood == MOOD_BORED
            || ((item->ai_bits & AI_FOLLOW) != 0
                && (creature->reached_goal
                    || lara_info.distance > M_FAR_RANGE))) {
            if (item->required_anim_state != 0) {
                item->goal_anim_state = item->required_anim_state;
            } else if ((Random_GetControl() & 0x3F) == 0) {
                item->goal_anim_state = M_STATE_WALK;
            }
        } else if (
            lara->target == item && lara_info.ahead
            && lara_info.distance < M_FAR_RANGE
            && (Random_GetControl() & 1) != 0
            && (has_shotgun || (Random_GetControl() & 0xF) == 0)
            && item->mesh_bits == UINT32_MAX) {
            item->goal_anim_state = M_STATE_SHIELD;
        } else if (info.bite && info.distance < M_ATTACK_RANGE) {
            if ((Random_GetControl() & 3) == 0 || lara_item->hit_points <= 0) {
                item->goal_anim_state = M_STATE_ATTACK_BIG;
            } else if ((Random_GetControl() & 1) != 0) {
                item->goal_anim_state = M_STATE_ATTACK_1;
            } else {
                item->goal_anim_state = M_STATE_ATTACK_2;
            }
        } else if (!item->hit_status && item->required_anim_state == 0) {
            item->goal_anim_state = M_STATE_WALK;
        } else {
            item->goal_anim_state = (Random_GetControl() & 1) != 0
                ? M_STATE_REACT_1
                : M_STATE_REACT_2;
            item->required_anim_state = item->goal_anim_state;
        }
        break;

    case M_STATE_WALK:
        creature->lot.is_jumping = false;
        creature->flags = 0;
        creature->maximum_turn =
            creature->mood == MOOD_BORED ? M_TURN_SLOW : M_TURN_ATTACK;
        if ((item->ai_bits & AI_PATROL_1) != 0) {
            item->goal_anim_state = M_STATE_WALK;
        } else if (item->hit_status) {
            item->goal_anim_state = M_STATE_STOP;
            item->required_anim_state = (Random_GetControl() & 1) != 0
                ? M_STATE_REACT_1
                : M_STATE_REACT_2;
        } else if (jump_right || jump_left) {
            item->goal_anim_state = M_STATE_STOP;
        } else if (creature->mood == MOOD_ESCAPE) {
            item->goal_anim_state = M_STATE_RUN;
        } else if (creature->mood == MOOD_BORED) {
            if ((Random_GetControl() & 0x3F) == 0) {
                item->goal_anim_state = M_STATE_STOP;
            }
        } else if (info.distance < M_ATTACK_RANGE) {
            item->goal_anim_state = M_STATE_STOP;
        } else if (info.bite && info.distance < M_ALERT_RANGE) {
            item->goal_anim_state = M_STATE_WALK_ATTACK;
        } else if (probe.jump_ahead || probe.long_jump_ahead) {
            creature->maximum_turn = 0;
            item->goal_anim_state = M_STATE_STOP;
        } else if (!info.ahead || info.distance > M_FAR_RANGE) {
            item->goal_anim_state = M_STATE_RUN;
        }
        break;

    case M_STATE_RUN:
        creature->maximum_turn = M_TURN_RUN;
        creature->lot.is_jumping = false;
        if ((item->ai_bits & AI_GUARD) != 0 || probe.jump_ahead
            || probe.long_jump_ahead) {
            if (has_shield) {
                creature->maximum_turn = 0;
                item->goal_anim_state = M_STATE_STOP;
            } else {
                creature->lot.is_jumping = true;
                if (M_GetFloorAt(item, item->pos)
                    > item->pos.y + M_FALL_HEIGHT) {
                    M_Fall(item, creature, M_ANIM_FALL, M_STATE_FALL);
                    creature->lot.is_jumping = false;
                }
            }
        } else if (creature->mood == MOOD_ESCAPE) {
            if (lara->target != item && info.ahead && has_shield) {
                item->goal_anim_state = M_STATE_STOP;
            }
        } else if (
            (item->ai_bits & AI_FOLLOW) != 0
            && (creature->reached_goal || lara_info.distance > M_FAR_RANGE)) {
            item->goal_anim_state = M_STATE_STOP;
        } else if (creature->mood == MOOD_BORED) {
            item->goal_anim_state = M_STATE_WALK;
        } else if (info.ahead && info.distance < M_FAR_RANGE) {
            item->goal_anim_state = M_STATE_WALK;
        }
        break;

    case M_STATE_ATTACK_BIG:
        M_TurnToEnemy(item, creature, &info);
        M_HitLara(item, creature, 15, -1);
        if ((Random_GetControl() & 0x3F) == 0 || lara_item->hit_points <= 0) {
            item->goal_anim_state = M_STATE_ATTACK_END;
        }
        break;

    case M_STATE_ATTACK_1:
    case M_STATE_ATTACK_2:
    case M_STATE_WALK_ATTACK:
        M_TurnToEnemy(item, creature, &info);
        if (Item_GetRelativeFrame(item) > 15) {
            M_ShatterStatics(item);
            M_HitLara(item, creature, 10, item->rot.y);
        }
        break;

    case M_STATE_SHIELD:
        if (item->hit_status) {
            if (item->mesh_bits != UINT32_MAX || !lara_info.ahead
                || !has_shotgun) {
                item->goal_anim_state = M_STATE_STOP;
            } else if ((Random_GetControl() & 3) != 0) {
                item->goal_anim_state = M_STATE_SHIELD_HIT;
            } else if (
                FX_Debris_ShatterItemMesh(
                    item, M_BROKEN_MESH, M_BROKEN_FACES, 1, false)) {
                Sound_Effect(SFX_HIT_ROCK, &item->pos, SPM_NORMAL);
            }
        } else if (
            lara->target != item || item->mesh_bits != UINT32_MAX
            || !has_shotgun || (Random_GetControl() & 0x7F) == 0) {
            item->goal_anim_state = M_STATE_STOP;
        }
        break;

    case M_STATE_JUMP:
        if (Item_TestAnimEqual(item, M_ANIM_JUMP_AIR)
            && M_GetFloorAt(item, item->pos)
                > item->pos.y + M_JUMP_FALL_HEIGHT) {
            M_Fall(item, creature, M_ANIM_FALL, M_STATE_FALL);
            creature->lot.is_jumping = false;
        }
        break;

    case M_STATE_FALL:
    case M_STATE_FALL_LYING:
        if (M_GetFloorAt(item, item->pos) <= item->pos.y
            && item->is_simulated) {
            M_Die(item_num);
            return;
        }
        break;

    case M_STATE_ATTACK_END:
        creature->maximum_turn = 0;
        break;

    case M_STATE_KNOCKED_FRONT:
    case M_STATE_KNOCKED_BACK:
    case M_STATE_LYING:
        if (item->current_anim_state != M_STATE_LYING
            && Item_GetRelativeFrame(item) < 20) {
            item->hit_points = M_REVIVE_HIT_POINTS;
            creature->maximum_turn = 0;
            break;
        }

        item->hit_points = M_REVIVE_HIT_POINTS;
        creature->lot.is_jumping = false;
        creature->maximum_turn = 0;
        if (M_GetFloorAt(item, item->pos) > item->pos.y + M_FALL_HEIGHT) {
            M_Fall(item, creature, M_ANIM_FALL_LYING, M_STATE_FALL_LYING);
        } else if ((Random_GetControl() & 0x1F) == 0) {
            item->goal_anim_state = M_STATE_GET_UP;
        }
        break;

    case M_STATE_RISE:
        if (Item_GetRelativeFrame(item) < M_RISE_FRAMES) {
            M_TriggerRiseEffect(item);
        }
        break;

    case M_STATE_JUMP_OUT_LEFT:
    case M_STATE_JUMP_OUT_RIGHT:
        creature->alerted = false;
        creature->maximum_turn = 0;
        item->ai_bits |= AI_GUARD;
        break;

    default:
        break;
    }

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
    obj->gun_hit_func = M_GunHit;
    obj->explodable_meshbits = M_SHIELD_MESH | (1 << M_BROKEN_MESH);
    obj->can_be_projectile_target_func = M_CanBeProjectileTarget;
    obj->get_hit_effect_func = M_GetHitEffect;

    obj->shadow_size = UNIT_SHADOW / 2;
    obj->radius = M_RADIUS;
    obj->pivot_length = M_PIVOT;
    obj->lot_setup = (LOT_SETUP) {
        .step = STEP_L,
        .drop = -STEP_L * 2,
        .block_mask = BOX_BLOCKED,
        .zone = LOT_ZONE_SKELETON,
        .can_jump = true,
    };

    obj->priv_size = sizeof(M_PRIV);
    obj->intelligent = true;
    obj->save_flags = true;
    obj->save_anim = true;
    obj->save_hitpoints = true;
    obj->save_position = true;

    OBJECT_PROPERTIES(
        obj, ITEM_PROPERTY_MAX_HIT_POINTS(M_HIT_POINTS),
        OBJECT_PROPERTY(
            M_PRIV, damage, M_DAMAGE, "Damage dealt by each of its blows."));
}

REGISTER_OBJECT(O_SKELETON, M_Setup)
