#include <trx/core/json/util/read_io.h>
#include <trx/core/json/util/write_io.h>
#include <trx/core/math.h>
#include <trx/core/utils.h>
#include <trx/game/collision.h>
#include <trx/game/creature.h>
#include <trx/game/items.h>
#include <trx/game/lara.h>
#include <trx/game/objects.h>
#include <trx/game/objects/projectiles/enemy_missile.h>
#include <trx/game/objects/property.h>
#include <trx/game/output.h>
#include <trx/game/pathing.h>
#include <trx/game/random.h>
#include <trx/game/rooms.h>
#include <trx/game/sparks.h>
#include <trx/game/spawn.h>

// clang-format off
#define M_HIT_POINTS        500
#define M_RADIUS            (WALL_L / 3) // = 341
#define M_PIVOT             50
#define M_CLAW_DAMAGE       200
#define M_PUNCH_DAMAGE      250
#define M_WALK_TURN         (DEG_1 * 7) // = 1274
#define M_RUN_TURN          (DEG_1 * 11) // = 2002
#define M_AIM_TURN          (DEG_1 * 3) // = 546
#define M_MELEE_RANGE       SQUARE(WALL_L) // = 1048576
#define M_CAST_RANGE        SQUARE(WALL_L * 5 / 2) // = 6553600
#define M_NEAR_RANGE        SQUARE(WALL_L * 3) // = 9437184
#define M_FAR_RANGE         SQUARE(WALL_L * 4) // = 16777216
#define M_STAGGER_RANGE     SQUARE(WALL_L * 2) // = 4194304
#define M_CLAW_ARC          (DEG_45 * 3 / 4) // = 6144
#define M_PROBE_STEP        870
#define M_JUMP_RISE         (STEP_L + STEP_L / 2)
#define M_LAIR_RISE         (WALL_L * 3 / 2)
#define M_LAIR_HEIGHT       (WALL_L * 7 / 4)
#define M_LAIR_FLOOR        WALL_L
#define M_ABOVE_LARA        WALL_L
#define M_FLY_SPEED         (STEP_L / 16)
#define M_FLY_CLEARANCE     (STEP_L * 2)
#define M_EFFECT_SECTORS    16
#define M_LEFT_TOUCH        0xE0000
#define M_RIGHT_TOUCH       0xE000
#define M_HIT_DONE          1
// clang-format on

typedef enum {
    // clang-format off
    M_ANIM_INITIAL      = 4,
    M_ANIM_STAGGER      = 11,
    M_ANIM_CLAW_JUMP    = 15,
    M_ANIM_CLAW         = 16,
    M_ANIM_STAGGER_LOW  = 17,
    M_ANIM_STAGGER_FLY  = 25,
    M_ANIM_FLY_START    = 26,
    // clang-format on
} M_ANIM;

typedef enum {
    // clang-format off
    M_STATE_EMPTY       = 0,
    M_STATE_STOP        = 1,
    M_STATE_WALK        = 2,
    M_STATE_RUN         = 3,
    M_STATE_CLAW        = 4,
    M_STATE_JUMP        = 5,
    M_STATE_STAGGER     = 6,
    M_STATE_STAGGER_LOW = 7,
    M_STATE_PUNCH       = 8,
    M_STATE_RECOVER     = 10,
    M_STATE_CAST_BOLTS  = 11,
    M_STATE_CAST_VOLLEY = 12,
    M_STATE_CAST_BIG    = 13,
    M_STATE_FLY         = 14,
    M_STATE_FLY_CAST    = 15,
    M_STATE_STAGGER_FLY = 16,
    // clang-format on
} M_STATE;

typedef struct {
    int32_t claw_damage;
    int32_t punch_damage;
    int32_t cast_timer;
} M_PRIV;

typedef struct {
    int32_t ceiling;
    int32_t floor;
    bool can_jump;
} M_PROBE;

static const BITE m_LeftHand = {
    .pos = { .x = 0, .y = 220, .z = 50 },
    .mesh_num = 17,
};

static const BITE m_RightHand = {
    .pos = { .x = 0, .y = 220, .z = 50 },
    .mesh_num = 13,
};

static const BITE m_LeftPalm = {
    .pos = { .x = 16, .y = 200, .z = 32 },
    .mesh_num = 17,
};

static const BITE m_RightPalm = {
    .pos = { .x = -16, .y = 200, .z = 32 },
    .mesh_num = 13,
};

static RESULT M_LoadPriv(ITEM *const item, JSON_READ_IO *const io)
{
    M_PRIV *const p = item->priv;
    MUST(JSON_READ_OPT(io, "cast_timer", &p->cast_timer));
    return OK;
}

static void M_SavePriv(const ITEM *const item, JSON_WRITE_IO *const io)
{
    const M_PRIV *const p = item->priv;
    JSONW_WRITE(io, "cast_timer", p->cast_timer);
}

static void M_Initialise(const int16_t item_num)
{
    Creature_Initialise(item_num);

    ITEM *const item = Item_Get(item_num);
    Item_SwitchToAnim(item, M_ANIM_INITIAL, 0);
    item->current_anim_state = M_STATE_CAST_VOLLEY;
    item->goal_anim_state = M_STATE_CAST_VOLLEY;
}

static bool M_IsNearLara(const XYZ_32 pos)
{
    return Sparks_IsPosInRange(pos, M_EFFECT_SECTORS);
}

static bool M_CanTarget(const ITEM *const item, const AI_INFO *const info)
{
    const CREATURE *const creature = item->creature_data;
    return info->ahead && Creature_HasLineOfFire(item, creature->enemy);
}

static XYZ_32 M_GetPalmPos(const ITEM *const item, const BITE *const palm)
{
    XYZ_32 pos = palm->pos;
    Collide_GetJointAbsPosition(item, &pos, palm->mesh_num);
    return pos;
}

static void M_TriggerSparks(const XYZ_32 pos, const XYZ_32 vel)
{
    if (!M_IsNearLara(pos)) {
        return;
    }

    SPARK *const spark = Sparks_InitialiseSpark(SPARK_CONTEXT_PARTICLE);
    if (spark == nullptr) {
        return;
    }

    spark->src_color = (RGB_888) { .r = 0, .g = 0, .b = 0 };
    spark->dst_color.r = 64;
    spark->dst_color.g = (Random_GetControl() & 0x7F) + 64;
    spark->dst_color.b = spark->dst_color.g + 32;
    spark->life = 16;
    spark->s_life = 16;
    spark->col_fade_speed = 4;
    spark->draw_type = DRAW_BLEND_ADD;
    spark->fade_to_black = 4;
    spark->extras = 0;
    spark->dynamic = -1;
    spark->pos = pos;
    spark->vel = vel;
    spark->friction = 34;
    spark->scalar = 1;
    spark->flags = SPARK_F_NONE;
    spark->size.width = (Random_GetControl() & 3) + 4;
    spark->src_size.width = spark->size.width;
    spark->dst_size.width = (Random_GetControl() & 1) + 1;
    spark->max_y_vel = 0;
    spark->gravity = 0;
    Sparks_FinishSetup(spark);
}

static void M_TriggerFlame(
    const int16_t item_num, const uint8_t node_num, const int32_t size)
{
    const ITEM *const item = Item_Get(item_num);
    if (!M_IsNearLara(item->pos)) {
        return;
    }

    SPARK *const spark =
        Sparks_InitialiseSpriteSpark(SPARK_TYPE_EXPLOSION, SPARK_CONTEXT_FIRE);
    if (spark == nullptr) {
        return;
    }

    spark->src_color = (RGB_888) { .r = 0, .g = 0, .b = 0 };
    spark->dst_color.r = 0;
    spark->dst_color.g = (Random_GetControl() & 0x7F) + 32;
    spark->dst_color.b = spark->dst_color.g + 64;
    spark->col_fade_speed = (Random_GetControl() & 3) + 4;
    spark->fade_to_black = 8;
    spark->life = (Random_GetControl() & 7) + 20;
    spark->s_life = spark->life;
    spark->draw_type = DRAW_BLEND_ADD;
    spark->extras = 0;
    spark->dynamic = -1;
    spark->pos.x = (Random_GetControl() & 0xF) - 8;
    spark->pos.y = 0;
    spark->pos.z = (Random_GetControl() & 0xF) - 8;
    spark->vel.x = (Random_GetControl() & 0xFF) - 128;
    spark->vel.y = 0;
    spark->vel.z = (Random_GetControl() & 0xFF) - 128;
    spark->friction = 5;
    spark->flags = SPARK_F_ATTACHED_NODE | SPARK_F_ALT_SPRITE | SPARK_F_ITEM
        | SPARK_F_ROTATE | SPARK_F_SPRITE | SPARK_F_SCALE;
    spark->rot_angle = Random_GetControl() & 0xFFF;
    if ((Random_GetControl() & 1) != 0) {
        spark->rot_add = -32 - (Random_GetControl() & 0x1F);
    } else {
        spark->rot_add = (Random_GetControl() & 0x1F) + 32;
    }
    spark->gravity = (Random_GetControl() & 0x1F) + 16;
    spark->max_y_vel = 0;
    spark->item_num = item_num;
    spark->node_num = node_num;
    spark->scalar = 2;

    const uint8_t flame_size = size + (Random_GetControl() & 0xF);
    spark->src_size.width = flame_size;
    spark->size.width = flame_size;
    spark->src_size.height = flame_size;
    spark->size.height = flame_size;
    spark->dst_size.width = flame_size >> 4;
    spark->dst_size.height = flame_size >> 4;
    Sparks_FinishSetup(spark);
}

static void M_GatherSparks(const XYZ_32 right, const XYZ_32 left)
{
    for (int32_t i = 0; i < 2; i++) {
        const XYZ_32 sides[2] = { right, left };
        for (int32_t j = 0; j < 2; j++) {
            const XYZ_32 pos = {
                .x = (Random_GetControl() & 0x7FF) + sides[j].x - 1024,
                .y = (Random_GetControl() & 0x7FF) + sides[j].y - 1024,
                .z = (Random_GetControl() & 0x7FF) + sides[j].z - 1024,
            };
            M_TriggerSparks(
                pos,
                (XYZ_32) {
                    .x = (int16_t)((sides[j].x - pos.x) << 3),
                    .y = (int16_t)((sides[j].y - pos.y) << 3),
                    .z = (int16_t)((sides[j].z - pos.z) << 3),
                });
        }
    }
}

static void M_Fire(
    const ITEM *const item, const BITE *const palm, const XYZ_32 hand,
    const OBJECT_ID missile_id)
{
    const BITE aim = {
        .pos = { .x = palm->pos.x, .y = palm->pos.y * 2, .z = palm->pos.z },
        .mesh_num = palm->mesh_num,
    };
    const XYZ_32 target = M_GetPalmPos(item, &aim);
    int16_t angles[2];
    Math_GetVectorAngles(
        target.x - hand.x, target.y - hand.y, target.z - hand.z, angles);
    EnemyMissile_Trigger(
        missile_id, hand, angles[0], angles[1], item->room_num,
        ENEMY_MISSILE_AIMED);
}

static void M_FireFlames(
    const int16_t item_num, const int32_t timer, const int32_t size,
    const int32_t left_limit, const int32_t right_limit)
{
    const int32_t time = (int32_t)Output_GetTimeInGame();
    if (time % 4 == 2) {
        if (timer < left_limit) {
            M_TriggerFlame(item_num, SPARK_NODE_HORUS_LEFT_HAND, size);
        }
    } else if (time % 4 == 0 && timer < right_limit) {
        M_TriggerFlame(item_num, SPARK_NODE_HORUS_RIGHT_HAND, size);
    }
}

static void M_DoEffects(const int16_t item_num, ITEM *const item)
{
    M_PRIV *const p = item->priv;
    p->cast_timer++;
    const int32_t timer = p->cast_timer;
    const XYZ_32 right = M_GetPalmPos(item, &m_RightPalm);
    const XYZ_32 left = M_GetPalmPos(item, &m_LeftPalm);
    const int32_t time = (int32_t)Output_GetTimeInGame();

    switch (item->current_anim_state) {
    case M_STATE_CAST_BOLTS:
    case M_STATE_FLY_CAST:
        if (timer < 78 && (Random_GetControl() & 0x1F) < timer) {
            M_GatherSparks(right, left);
        }
        M_FireFlames(item_num, timer, MIN(timer * 2, 128), 127, 103);
        if (timer >= 96 && timer <= 99) {
            M_Fire(item, &m_RightPalm, right, O_HORUS_MISSILE);
        } else if (timer >= 122 && timer <= 125) {
            M_Fire(item, &m_LeftPalm, left, O_HORUS_MISSILE);
        }
        break;

    case M_STATE_CAST_VOLLEY:
        M_FireFlames(item_num, timer, MIN(timer * 4, 160), 132, 132);
        if (((timer >= 60 && timer <= 74) || (timer >= 112 && timer <= 124))
            && (time & 1) != 0) {
            M_Fire(item, &m_RightPalm, right, O_HORUS_MISSILE);
            M_Fire(item, &m_LeftPalm, left, O_HORUS_MISSILE);
        }
        break;

    case M_STATE_CAST_BIG:
        if (timer > 40 && timer < 100
            && (Random_GetControl() & 7) < timer - 40) {
            M_GatherSparks(right, left);
        }
        M_FireFlames(item_num, timer, MIN(timer * 2, 128), 103, 103);
        if (timer == 102) {
            M_Fire(item, &m_RightPalm, right, O_HORUS_BIG_MISSILE);
        }
        break;
    }
}

static M_PROBE M_GetProbe(const ITEM *const item)
{
    const int32_t y = item->pos.y;
    int16_t room_num = item->room_num;
    const SECTOR *sector = Room_GetSector(item->pos, &room_num);
    const int32_t ceiling = Room_GetCeiling(sector, item->pos);

    const XYZ_32 step =
        XYZ_32_OffsetYaw((XYZ_32) {}, item->rot.y, M_PROBE_STEP);
    CREATURE_PROBE ahead;
    Creature_ProbeAhead(item, M_PROBE_STEP, &ahead);
    const int32_t *const heights = ahead.heights;

    const XYZ_32 pos = (XYZ_32) {
        .x = item->pos.x - step.x,
        .y = y,
        .z = item->pos.z - step.z,
    };
    room_num = item->room_num;
    sector = Room_GetSector(pos, &room_num);

    return (M_PROBE) {
        .ceiling = ceiling,
        .floor = Room_GetHeight(sector, pos),
        .can_jump =
            (y < heights[0] - M_JUMP_RISE || y < heights[1] - M_JUMP_RISE)
            && ((y < heights[2] + STEP_L && y > heights[2] - STEP_L)
                || heights[2] == NO_HEIGHT),
    };
}

static void M_Claw(
    ITEM *const item, CREATURE *const horus, const M_PRIV *const p)
{
    if (horus->flags != 0 || item->touch_bits == 0
        || !Item_TestAnimEqual(item, M_ANIM_CLAW)) {
        return;
    }

    if ((item->touch_bits & M_RIGHT_TOUCH) != 0) {
        Lara_TakeDamage(p->claw_damage, true);
        horus->flags = M_HIT_DONE;
        Creature_EffectEx(item, &m_RightHand, 25, -1, Spawn_Blood);
    }
    if ((item->touch_bits & M_LEFT_TOUCH) != 0) {
        Lara_TakeDamage(p->claw_damage, true);
        horus->flags = M_HIT_DONE;
        Creature_EffectEx(item, &m_LeftHand, 25, -1, Spawn_Blood);
    }
}

static void M_ChooseAction(
    ITEM *const item, const AI_INFO *const info, const M_PROBE *const probe)
{
    CREATURE *const horus = item->creature_data;
    M_PRIV *const p = item->priv;
    const ITEM *const lara_item = Lara_GetItem();
    const int32_t y = item->pos.y;

    if (item->required_anim_state != M_STATE_EMPTY) {
        item->goal_anim_state = item->required_anim_state;
    } else if (info->distance < M_MELEE_RANGE && info->bite) {
        item->goal_anim_state = M_STATE_PUNCH;
    } else if (lara_item->pos.y < y - M_ABOVE_LARA) {
        if (horus->reached_goal) {
            item->goal_anim_state = M_STATE_FLY;
        } else {
            item->ai_bits = AI_AMBUSH;
            horus->hurt_by_lara = true;
            item->goal_anim_state = M_STATE_WALK;
        }
    } else if (
        info->distance < M_CAST_RANGE && info->ahead
        && (Random_GetControl() & 1) != 0 && M_CanTarget(item, info)) {
        p->cast_timer = 0;
        item->goal_anim_state = M_STATE_CAST_BOLTS;
    } else if (
        probe->ceiling != NO_HEIGHT && probe->ceiling < y - M_LAIR_HEIGHT
        && probe->floor != NO_HEIGHT && probe->floor > y - M_LAIR_FLOOR
        && (Random_GetControl() & 1) != 0) {
        item->pos.y -= M_LAIR_RISE;
        if (M_CanTarget(item, info)) {
            p->cast_timer = 0;
            item->goal_anim_state = M_STATE_CAST_VOLLEY;
        } else {
            item->goal_anim_state = M_STATE_WALK;
        }
        item->pos.y += M_LAIR_RISE;
    } else if (
        info->distance < M_NEAR_RANGE && ABS(info->angle) < M_CLAW_ARC
        && info->bite && M_CanTarget(item, info)) {
        item->goal_anim_state = M_STATE_CLAW;
    } else if (
        info->distance < M_FAR_RANGE && ABS(info->angle) < DEG_45
        && probe->floor != NO_HEIGHT && probe->floor >= y - STEP_L
        && M_CanTarget(item, info)) {
        p->cast_timer = 0;
        item->goal_anim_state = M_STATE_CAST_BIG;
    } else if (probe->can_jump) {
        item->goal_anim_state = M_STATE_JUMP;
    } else {
        item->goal_anim_state = M_STATE_WALK;
    }
}

static void M_ControlFly(ITEM *const item, const AI_INFO *const info)
{
    CREATURE *const horus = item->creature_data;
    M_PRIV *const p = item->priv;
    const ITEM *const lara_item = Lara_GetItem();

    if (!Item_TestAnimEqual(item, M_ANIM_FLY_START)) {
        horus->lot.setup.fly = M_FLY_SPEED;
        item->gravity = false;
        horus->maximum_turn = 0;
        horus->target.y = lara_item->pos.y;
        Creature_TurnTo(item, info->angle, M_AIM_TURN);
    }

    if (lara_item->pos.y > item->floor - M_FLY_CLEARANCE) {
        horus->lot.setup.fly = 0;
        item->gravity = true;
        if (item->pos.y >= item->floor) {
            item->goal_anim_state = M_STATE_STOP;
        }
    } else if (M_CanTarget(item, info)) {
        p->cast_timer = 0;
        item->goal_anim_state = M_STATE_FLY_CAST;
    }
}

static bool M_ControlPunch(ITEM *const item, const AI_INFO *const info)
{
    CREATURE *const horus = item->creature_data;
    const M_PRIV *const p = item->priv;
    ITEM *const lara_item = Lara_GetItem();
    const int16_t hit_points = lara_item->hit_points;

    horus->maximum_turn = 0;
    Creature_TurnTo(item, info->angle, M_AIM_TURN);
    if (horus->flags == 0 && item->touch_bits != 0
        && Item_GetRelativeFrame(item) > 15
        && Item_GetRelativeFrame(item) < 26) {
        Lara_TakeDamage(p->punch_damage, true);
        horus->flags = M_HIT_DONE;
        Creature_EffectEx(item, &m_RightHand, 25, -1, Spawn_Blood);
    }

    if (hit_points > 0 && lara_item->hit_points <= 0) {
        Creature_KillLara(item, 14, 9, LA_DEATH_SETH);
        horus->maximum_turn = 0;
        return false;
    }
    return true;
}

static bool M_ControlAlive(
    const int16_t item_num, ITEM *const item, int16_t *const angle,
    const M_PROBE *const probe, AI_INFO *const info)
{
    CREATURE *const horus = item->creature_data;
    ITEM *const lara_item = Lara_GetItem();

    if (item->ai_bits == AI_AMBUSH) {
        Creature_GetAITarget(horus);
    } else {
        horus->enemy = lara_item;
    }
    Creature_AIInfo(item, info);
    Creature_Mood(item, info, true);
    *angle = Creature_Turn(item, horus->maximum_turn);

    switch (item->current_anim_state) {
    case M_STATE_STOP:
        horus->lot.is_jumping = false;
        horus->flags = 0;
        M_ChooseAction(item, info, probe);
        break;

    case M_STATE_WALK:
        horus->maximum_turn = M_WALK_TURN;
        if ((info->ahead && info->distance < M_FAR_RANGE) || probe->can_jump
            || horus->reached_goal) {
            item->goal_anim_state = M_STATE_STOP;
        } else if (info->distance > M_NEAR_RANGE) {
            item->goal_anim_state = M_STATE_RUN;
        }
        break;

    case M_STATE_RUN:
        horus->maximum_turn = M_RUN_TURN;
        if ((info->ahead && info->distance < M_FAR_RANGE) || probe->can_jump
            || horus->reached_goal) {
            item->goal_anim_state = M_STATE_STOP;
        } else if (info->distance < M_NEAR_RANGE) {
            item->goal_anim_state = M_STATE_WALK;
        }
        break;

    case M_STATE_JUMP:
        horus->lot.is_jumping = true;
        horus->maximum_turn = 0;
        break;

    case M_STATE_CLAW:
        if (probe->can_jump && Item_TestAnimEqual(item, M_ANIM_CLAW_JUMP)
            && Item_TestFrameEqual(item, 0)) {
            horus->lot.is_jumping = true;
            horus->maximum_turn = 0;
        }
        M_Claw(item, horus, item->priv);
        break;

    case M_STATE_STAGGER_LOW:
        if (Item_TestAnimEqual(item, M_ANIM_STAGGER_LOW)
            && Item_TestFrameEqual(item, -1)
            && (Random_GetControl() & 1) != 0) {
            item->required_anim_state = M_STATE_RECOVER;
        }
        break;

    case M_STATE_FLY_CAST:
        horus->target.y = lara_item->pos.y;
        [[fallthrough]];
    case M_STATE_CAST_BOLTS:
    case M_STATE_CAST_VOLLEY:
    case M_STATE_CAST_BIG:
        horus->maximum_turn = 0;
        Creature_TurnTo(item, info->angle, M_AIM_TURN);
        M_DoEffects(item_num, item);
        break;

    case M_STATE_PUNCH:
        if (!M_ControlPunch(item, info)) {
            return false;
        }
        break;

    case M_STATE_FLY:
        M_ControlFly(item, info);
        break;
    }
    return true;
}

static void M_Stagger(ITEM *const item, const int32_t floor_diff)
{
    if (item->current_anim_state == M_STATE_CAST_VOLLEY) {
        return;
    }

    if (item->current_anim_state > M_STATE_CAST_BIG) {
        Item_SwitchToAnim(item, M_ANIM_STAGGER_FLY, 0);
        item->current_anim_state = M_STATE_STAGGER_FLY;
        item->goal_anim_state = M_STATE_STAGGER_FLY;
    } else if (floor_diff < STEP_L * 2) {
        Item_SwitchToAnim(item, M_ANIM_STAGGER_LOW, 0);
        item->current_anim_state = M_STATE_STAGGER_LOW;
        item->goal_anim_state = M_STATE_STAGGER_LOW;
    } else {
        Item_SwitchToAnim(item, M_ANIM_STAGGER, 0);
        item->current_anim_state = M_STATE_STAGGER;
        item->goal_anim_state = M_STATE_STAGGER;
    }
}

static void M_Control(const int16_t item_num)
{
    if (!Creature_Activate(item_num)) {
        return;
    }

    ITEM *const item = Item_Get(item_num);
    CREATURE *const horus = item->creature_data;
    const M_PROBE probe = M_GetProbe(item);
    AI_INFO info = {};
    int16_t angle = 0;

    if (item->hit_points <= 0) {
        item->hit_points = 0;
    } else {
        if (!M_ControlAlive(item_num, item, &angle, &probe, &info)) {
            return;
        }

        const LARA_INFO *const lara = Lara_GetLaraInfo();
        if (item->hit_status
            && (lara->gun_type == LGT_SHOTGUN || lara->gun_type == LGT_REVOLVER)
            && info.distance < M_STAGGER_RANGE && !horus->lot.is_jumping) {
            M_Stagger(item, ABS(probe.floor - item->pos.y));
        }
    }

    Creature_Animate(item_num, angle, 0);
}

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
    return ITEM_HIT_NONE;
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
    obj->get_hit_effect_func = M_GetHitEffect;

    obj->shadow_size = UNIT_SHADOW / 2;
    obj->radius = M_RADIUS;
    obj->pivot_length = M_PIVOT;
    obj->lot_setup = LOT_Setup(LOT_SETUP_DEFAULT);
    obj->lot_setup.zone = LOT_ZONE_SKELETON;
    obj->lot_setup.can_jump = true;

    obj->priv_size = sizeof(M_PRIV);
    obj->priv_load_func = M_LoadPriv;
    obj->priv_save_func = M_SavePriv;
    obj->intelligent = true;
    obj->save_flags = true;
    obj->save_anim = true;
    obj->save_hitpoints = true;
    obj->save_position = true;

    OBJECT_PROPERTIES(
        obj, ITEM_PROPERTY_MAX_HIT_POINTS(M_HIT_POINTS),
        OBJECT_PROPERTY(
            M_PRIV, claw_damage, M_CLAW_DAMAGE,
            "Damage dealt by each hand of the claw attack."),
        OBJECT_PROPERTY(
            M_PRIV, punch_damage, M_PUNCH_DAMAGE,
            "Damage dealt by the punch."));
}

REGISTER_OBJECT(O_HORUS, M_Setup)
