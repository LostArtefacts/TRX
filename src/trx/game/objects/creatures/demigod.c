#include <trx/core/math/func.h>
#include <trx/core/math/trig.h>
#include <trx/core/utils.h>
#include <trx/game/camera.h>
#include <trx/game/collision.h>
#include <trx/game/creature.h>
#include <trx/game/fx/shockwave.h>
#include <trx/game/items.h>
#include <trx/game/lara.h>
#include <trx/game/objects.h>
#include <trx/game/objects/projectiles/enemy_missile.h>
#include <trx/game/output.h>
#include <trx/game/random.h>
#include <trx/game/rooms.h>
#include <trx/game/sparks/spawners.h>
#include <trx/game/waypoint.h>

// clang-format off
#define M_HIT_POINTS        200
#define M_RADIUS            (WALL_L / 3)
#define M_PIVOT             50
#define M_TURN              (DEG_1 * 7)
#define M_NEAR_RANGE        SQUARE(WALL_L * 2)
#define M_MID_RANGE         SQUARE(WALL_L * 3)
#define M_FAR_RANGE         SQUARE(WALL_L * 5)
#define M_BARRAGE_START     8
#define M_BARRAGE_END       64
#define M_BARRAGE_JOINT_A   17
#define M_BARRAGE_JOINT_B   18
#define M_BARRAGE_NEAR      192
#define M_BARRAGE_FAR       384
#define M_SHOT_JOINT        16
#define M_SHOT_NEAR         (-544)
#define M_SHOT_FAR          (-900)
#define M_SHOT_HEIGHT       96
#define M_HAMMER_FRAME      26
#define M_HAMMER_JOINT      17
#define M_HAMMER_SHAKE      (-128)
#define M_SMOKE_COUNT       8
#define M_HAMMER_RISE       128
#define M_FALL_SPEED        2
// clang-format on

typedef enum {
    // clang-format off
    M_STATE_STOP          = 0,
    M_STATE_WALK          = 1,
    M_STATE_RUN           = 2,
    M_STATE_BOLT_AIM      = 3,
    M_STATE_BOLT_SHOOT    = 4,
    M_STATE_RUN_FAST      = 5,
    M_STATE_UNUSED_6      = 6,
    M_STATE_UNUSED_7      = 7,
    M_STATE_DEATH         = 8,
    M_STATE_BARRAGE_START = 9,
    M_STATE_BARRAGE       = 10,
    M_STATE_AIM           = 11,
    M_STATE_SHOOT         = 12,
    M_STATE_HAMMER_AIM    = 13,
    M_STATE_HAMMER        = 14,
    M_STATE_RUN_DEATH     = 15,
    // clang-format on
} M_STATE;

typedef enum {
    M_ANIM_AIM = 6,
    M_ANIM_DEATH = 12,
    M_ANIM_RUN_DEATH = 27,
    M_ANIM_BARRAGE = 16,
    M_ANIM_SHOT_A = 8,
    M_ANIM_SHOT_B = 19,
} M_ANIM;

typedef struct {
    bool follows_waypoints;
    bool has_partner;
    int16_t partner_num;
} M_PRIV;

static const LARA_STATE_ID m_ClimbingStates[] = {
    // clang-format off
    LS_CLIMB_STANCE,
    LS_CLIMBING,
    LS_CLIMB_LEFT,
    LS_CLIMB_END,
    LS_CLIMB_RIGHT,
    LS_CLIMB_DOWN,
    NO_CATALOG_ID,
    // clang-format on
};

static bool M_IsHammerDemigod(const ITEM *const item)
{
    return item->object_id == O_DEMIGOD_1;
}

static bool M_IsBoltDemigod(const ITEM *const item)
{
    return item->object_id == O_DEMIGOD_2;
}

static bool M_IsLaraClimbing(void)
{
    return Lara_HasState(m_ClimbingStates) && Waypoint_Get() == 0;
}

static bool M_CanHammer(const AI_INFO *const info)
{
    return info->distance < M_MID_RANGE && (info->bite || M_IsLaraClimbing());
}

static void M_Initialise(const int16_t item_num)
{
    Creature_Initialise(item_num);
    ITEM *const item = Item_Get(item_num);
    Item_SwitchToAnim(item, 0, 0);
    item->current_anim_state = M_STATE_STOP;
    item->goal_anim_state = M_STATE_STOP;

    M_PRIV *const p = item->priv;
    for (int32_t i = 0; i < Item_GetLevelCount(); i++) {
        const ITEM *const other = Item_Get(i);
        if (i == item_num || other->object_id != O_DEMIGOD_3
            || other->priv == nullptr) {
            continue;
        }
        if (i > item_num || !((const M_PRIV *)other->priv)->has_partner) {
            p->has_partner = true;
            p->partner_num = i;
            return;
        }
    }
}

static void M_KnockLaraDown(void)
{
    ITEM *const lara_item = Lara_GetItem();
    LARA_INFO *const lara = Lara_GetLaraInfo();
    lara->torso_rot = (XYZ_16) {};
    lara->head_rot = (XYZ_16) {};
    Item_SwitchToAnim(lara_item, LA(LA_FALL_START), 0);
    lara_item->current_anim_state = LS(LS_JUMP_FORWARD);
    lara_item->goal_anim_state = LS(LS_JUMP_FORWARD);
    lara_item->gravity = true;
    lara_item->speed = M_FALL_SPEED;
    lara_item->fall_speed = 1;
    lara->gun_status = LGS_ARMLESS;
}

static void M_DoHammerEffects(const ITEM *const item)
{
    if (Item_GetRelativeFrame(item) != M_HAMMER_FRAME) {
        return;
    }

    XYZ_32 pos = { .x = 80, .y = -8, .z = -40 };
    Collide_GetJointAbsPosition(item, &pos, M_HAMMER_JOINT);
    int16_t room_num = item->room_num;
    const SECTOR *const sector = Room_GetSector(pos, &room_num);
    const int32_t height = Room_GetHeight(sector, pos);
    pos.y = (height != NO_HEIGHT ? height : pos.y) - M_HAMMER_RISE;

    FX_Shockwave_Create(&(FX_SHOCKWAVE_SETUP) {
        .pos = pos,
        .inner_radius = 24,
        .outer_radius = 88,
        .speed = 256,
        .color = { .r = 0x80, .g = 0x80, .b = 0x80 },
        .life = 32,
        .flags = FX_SHOCKWAVE_F_HURT_LESS,
    });
    pos.y += M_HAMMER_RISE;
    Sparks_TriggerHammerSmoke(pos, M_SMOKE_COUNT, Lara_GetItem()->room_num);
    g_Camera.bounce = M_HAMMER_SHAKE;

    if (M_IsLaraClimbing()) {
        M_KnockLaraDown();
    }
}

static void M_LaunchMissile(
    const ITEM *const item, const XYZ_32 from, const XYZ_32 to,
    const ENEMY_MISSILE_MODE mode)
{
    int16_t angles[2];
    Math_GetVectorAngles(to.x - from.x, to.y - from.y, to.z - from.z, angles);
    EnemyMissile_Trigger(
        O_DEMIGOD_MISSILE, from, angles[0], angles[1], item->room_num, mode);
}

static void M_DoEffects(const ITEM *const item)
{
    const int16_t anim_idx = Item_GetRelativeAnim(item);
    if (anim_idx == M_ANIM_BARRAGE) {
        const int16_t frame_idx = Item_GetRelativeFrame(item);
        if (frame_idx < M_BARRAGE_START || frame_idx > M_BARRAGE_END) {
            return;
        }

        const int32_t joint = ((int32_t)Output_GetTimeInGame() & 1) == 0
            ? M_BARRAGE_JOINT_A
            : M_BARRAGE_JOINT_B;
        XYZ_32 from = { .x = 0, .y = 0, .z = M_BARRAGE_NEAR };
        XYZ_32 to = { .x = 0, .y = 0, .z = M_BARRAGE_FAR };
        Collide_GetJointAbsPosition(item, &from, joint);
        Collide_GetJointAbsPosition(item, &to, joint);
        M_LaunchMissile(item, from, to, ENEMY_MISSILE_SPRAY);
    } else if (
        (anim_idx == M_ANIM_SHOT_A || anim_idx == M_ANIM_SHOT_B)
        && Item_GetRelativeFrame(item) == 0) {
        XYZ_32 from = { .x = M_SHOT_NEAR, .y = M_SHOT_HEIGHT, .z = 0 };
        XYZ_32 to = { .x = M_SHOT_FAR, .y = M_SHOT_HEIGHT, .z = 0 };
        Collide_GetJointAbsPosition(item, &from, M_SHOT_JOINT);
        Collide_GetJointAbsPosition(item, &to, M_SHOT_JOINT);
        M_LaunchMissile(
            item, from, to,
            M_IsBoltDemigod(item) ? ENEMY_MISSILE_SCATTERED
                                  : ENEMY_MISSILE_AIMED);
    }
}

static void M_ControlDead(ITEM *const item)
{
    item->hit_points = 0;
    if (item->current_anim_state == M_STATE_DEATH
        || item->current_anim_state == M_STATE_RUN_DEATH) {
        return;
    }

    if (item->current_anim_state == M_STATE_WALK
        || item->current_anim_state == M_STATE_RUN) {
        Item_SwitchToAnim(item, M_ANIM_RUN_DEATH, 0);
        item->current_anim_state = M_STATE_RUN_DEATH;
    } else {
        Item_SwitchToAnim(item, M_ANIM_DEATH, 0);
        item->current_anim_state = M_STATE_DEATH;
    }
}

static int16_t M_ControlAlive(ITEM *const item)
{
    CREATURE *const god = item->creature_data;
    const M_PRIV *const p = item->priv;
    ITEM *const lara_item = Lara_GetItem();

    if (p->follows_waypoints) {
        if (Creature_SameZone(god, lara_item)) {
            item->ai_bits = 0;
            god->enemy = lara_item;
        } else {
            item->ai_bits = AI_FOLLOW;
            item->ai_ocb = Waypoint_Get();
            god->enemy = nullptr;
        }
    }

    if (item->ai_bits != 0) {
        Creature_GetAITarget(god);
    }

    AI_INFO info;
    Creature_AIInfo(item, &info);

    int16_t lara_angle = info.angle;
    bool lara_ahead = info.ahead;
    int16_t lara_x_angle = info.x_angle;
    if (god->enemy != lara_item) {
        const int32_t dx = lara_item->pos.x - item->pos.x;
        const int32_t dz = lara_item->pos.z - item->pos.z;
        lara_angle = (int16_t)Math_Atan(dz, dx) - item->rot.y;
        lara_ahead = lara_angle > -DEG_90 && lara_angle < DEG_90;
        const int32_t adx = ABS(dx);
        const int32_t adz = ABS(dz);
        const int32_t dy = item->pos.y - lara_item->pos.y;
        lara_x_angle = (int16_t)(adx > adz ? Math_Atan(adx + (adz >> 1), dy)
                                           : Math_Atan(adz + (adx >> 1), dy));
    }

    Creature_Mood(item, &info, true);
    const int16_t angle = Creature_Turn(item, god->maximum_turn);

    int16_t head = 0;
    int16_t torso_x = 0;
    int16_t torso_y = 0;
    int16_t torso_z = 0;
    if (lara_ahead) {
        torso_z = lara_angle >> 1;
        torso_y = lara_angle >> 1;
        head = lara_angle >> 1;
        torso_x = -lara_x_angle;
    } else if (info.ahead) {
        torso_z = info.angle >> 1;
        torso_y = info.angle >> 1;
        head = info.angle >> 1;
        torso_x = -info.x_angle;
    }

    switch (item->current_anim_state) {
    case M_STATE_STOP:
        god->maximum_turn = 0;
        if (info.ahead) {
            torso_x = -info.x_angle;
        }
        if (M_IsHammerDemigod(item)) {
            item->goal_anim_state =
                M_CanHammer(&info) ? M_STATE_HAMMER_AIM : M_STATE_WALK;
        } else if (Creature_CanTargetEnemy(item, &info)) {
            god->flags = 1;
            item->goal_anim_state =
                M_IsBoltDemigod(item) ? M_STATE_BOLT_AIM : M_STATE_AIM;
        } else if (
            !M_IsBoltDemigod(item) && info.distance > M_NEAR_RANGE
            && info.distance < M_FAR_RANGE && (Random_GetControl() & 3) == 0) {
            item->goal_anim_state = M_STATE_BARRAGE_START;
        } else if (M_IsBoltDemigod(item) && info.distance > M_MID_RANGE) {
            item->goal_anim_state = M_STATE_RUN_FAST;
        } else {
            item->goal_anim_state = M_STATE_WALK;
        }
        break;

    case M_STATE_WALK:
        god->maximum_turn = M_TURN;
        if (info.distance < M_NEAR_RANGE
            || (M_IsHammerDemigod(item) && info.distance < M_MID_RANGE)
            || (!M_IsHammerDemigod(item)
                && Creature_CanTargetEnemy(item, &info))) {
            item->goal_anim_state = M_STATE_STOP;
        } else if (info.distance > M_MID_RANGE) {
            item->goal_anim_state =
                M_IsBoltDemigod(item) ? M_STATE_RUN_FAST : M_STATE_RUN;
        }
        break;

    case M_STATE_RUN:
        god->maximum_turn = M_TURN;
        if (M_IsHammerDemigod(item)) {
            if (info.distance < M_MID_RANGE) {
                item->goal_anim_state = M_STATE_STOP;
            }
        } else if (
            info.distance < M_NEAR_RANGE || Creature_CanTargetEnemy(item, &info)
            || info.distance > M_NEAR_RANGE) {
            item->goal_anim_state = M_STATE_STOP;
        } else if (info.distance < M_MID_RANGE) {
            item->goal_anim_state = M_STATE_WALK;
        }
        break;

    case M_STATE_UNUSED_6:
        god->maximum_turn = M_TURN;
        if (Creature_CanTargetEnemy(item, &info)) {
            item->goal_anim_state = M_STATE_UNUSED_7;
        }
        break;

    case M_STATE_BOLT_AIM:
    case M_STATE_AIM:
        if (item->current_anim_state == M_STATE_AIM) {
            torso_y = torso_z;
            torso_z = 0;
        }
        if (info.ahead) {
            torso_x = -info.x_angle;
        }
        god->maximum_turn = 0;
        if (Item_GetRelativeAnim(item) == M_ANIM_AIM) {
            Creature_TurnTo(item, info.angle, M_TURN);
        }
        if (Creature_CanTargetEnemy(item, &info) || god->flags != 0) {
            item->goal_anim_state =
                M_IsBoltDemigod(item) ? M_STATE_BOLT_SHOOT : M_STATE_SHOOT;
        } else {
            item->goal_anim_state = M_STATE_STOP;
        }
        god->flags = 0;
        break;

    case M_STATE_BOLT_SHOOT:
    case M_STATE_SHOOT:
        M_DoEffects(item);
        break;

    case M_STATE_HAMMER_AIM:
        god->maximum_turn = 0;
        torso_y = torso_z;
        torso_z = 0;
        Creature_TurnTo(item, info.angle, M_TURN);
        item->goal_anim_state =
            M_CanHammer(&info) ? M_STATE_HAMMER : M_STATE_STOP;
        break;

    case M_STATE_HAMMER:
        M_DoHammerEffects(item);
        break;

    case M_STATE_BARRAGE_START:
        god->maximum_turn = M_TURN;
        if (!Creature_CanTargetEnemy(item, &info)
            && info.distance < M_FAR_RANGE) {
            item->goal_anim_state = M_STATE_BARRAGE;
        }
        break;

    case M_STATE_BARRAGE:
        god->maximum_turn = M_TURN;
        M_DoEffects(item);
        if (!Creature_CanTargetEnemy(item, &info) || info.distance < M_FAR_RANGE
            || (Random_GetControl() & 0xFF) == 0) {
            item->goal_anim_state = M_STATE_STOP;
        }
        break;
    }

    Creature_Tilt(item, 0);
    Creature_Joint(item, 0, torso_z);
    Creature_Joint(item, 1, torso_x);
    Creature_Joint(item, 2, torso_y);
    Creature_Joint(item, 3, head);
    return angle;
}

static void M_Control(const int16_t item_num)
{
    ITEM *const item = Item_Get(item_num);
    const M_PRIV *const p = item->priv;
    if (p->has_partner) {
        const ITEM *const partner = Item_Get(p->partner_num);
        if (Item_IsInPlay(partner)) {
            item->hit_points = item->max_hit_points;
            return;
        }
    }

    if (!Creature_Activate(item_num)) {
        return;
    }

    int16_t angle = 0;
    if (item->hit_points <= 0) {
        M_ControlDead(item);
        Creature_Tilt(item, 0);
        Creature_Joint(item, 0, 0);
        Creature_Joint(item, 1, 0);
        Creature_Joint(item, 2, 0);
        Creature_Joint(item, 3, 0);
    } else {
        angle = M_ControlAlive(item);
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

    obj->shadow_size = UNIT_SHADOW / 2;
    obj->radius = M_RADIUS;
    obj->pivot_length = M_PIVOT;

    obj->priv_size = sizeof(M_PRIV);
    obj->intelligent = true;
    obj->save_anim = true;
    obj->save_hitpoints = true;
    obj->save_position = true;

    Object_GetBone(obj, 8)->rot =
        (XYZ_BOOL) { .x = true, .y = true, .z = true };
    Object_GetBone(obj, 20)->rot.y = true;

    OBJECT_PROPERTIES(
        obj, ITEM_PROPERTY_MAX_HIT_POINTS(M_HIT_POINTS),
        OBJECT_PROPERTY(
            M_PRIV, follows_waypoints, false,
            "Whether the demigod walks the waypoints while Lara is in another "
            "zone."));
}

// Zeroes the damage of every weapon, grenades included, as TR4 does for undead
// objects other than skeletons and mummies.
static bool M_GunHit(
    ITEM *const item, const GAME_VECTOR *const start,
    const GAME_VECTOR *const hit_pos, int32_t *const damage)
{
    *damage = 0;
    if (item->creature_data != nullptr) {
        item->creature_data->hurt_by_lara = true;
    }
    return true;
}

static ITEM_HIT_EFFECT M_GetHitEffect(const ITEM *const item)
{
    return ITEM_HIT_RICOCHET;
}

static void M_SetupHammer(OBJECT *const obj)
{
    M_Setup(obj);
    if (!obj->loaded) {
        return;
    }

    obj->gun_hit_func = M_GunHit;
    obj->get_hit_effect_func = M_GetHitEffect;
}

REGISTER_OBJECT(O_DEMIGOD_1, M_SetupHammer)
REGISTER_OBJECT(O_DEMIGOD_2, M_Setup)
REGISTER_OBJECT(O_DEMIGOD_3, M_Setup)
