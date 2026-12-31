#include <trx/core/math/func.h>
#include <trx/core/utils.h>
#include <trx/game/collision.h>
#include <trx/game/creature.h>
#include <trx/game/items.h>
#include <trx/game/lara.h>
#include <trx/game/objects.h>
#include <trx/game/objects/projectiles/enemy_missile.h>
#include <trx/game/output.h>
#include <trx/game/pathing.h>
#include <trx/game/random.h>
#include <trx/game/sparks.h>
#include <trx/game/spawn.h>

// clang-format off
#define M_HIT_POINTS          60
#define M_RADIUS              (WALL_L * 2 / 5)
#define M_PIVOT               50
#define M_CLAW_DAMAGE         10
#define M_TAIL_DAMAGE         100
#define M_POISON_AMOUNT       2048
#define M_CLAW_TOUCH          0x14
#define M_LEFT_CLAW_TOUCH     0x10
#define M_TAIL_TOUCH          0x300000
#define M_TURN_FAST           (DEG_1 * 7)
#define M_TURN_SLOW           (DEG_1 * 2)
#define M_DIVE_HEIGHT         (WALL_L * 2)
#define M_REACH_HEIGHT        WALL_L
#define M_DECOY_RANGE         SQUARE(WALL_L / 2)
#define M_TAIL_RANGE          SQUARE(WALL_L / 3)
#define M_CLAW_RANGE          SQUARE(WALL_L * 2)
#define M_CAST_RANGE          SQUARE(WALL_L * 7 / 2)
#define M_FIRE_SPARKS_START   24
#define M_FIRE_SPARKS_END     47
#define M_FIRE_MISSILES_START 61
#define M_FIRE_MISSILES_END   65
#define M_FIRE_FLAME_END      80
#define M_FIRE_FLAME_MAX_SIZE 64
#define M_SPARK_RANGE         16
// clang-format on

typedef enum {
    // clang-format off
    M_STATE_HOVER         = 1,
    M_STATE_FLY           = 2,
    M_STATE_DIVE          = 3,
    M_STATE_CLAW_START    = 4,
    M_STATE_CLAW          = 5,
    M_STATE_TAIL          = 6,
    M_STATE_EVADE         = 7,
    M_STATE_CAST          = 8,
    M_STATE_DEATH_START   = 9,
    M_STATE_DEATH_FALL    = 10,
    M_STATE_DEATH         = 11,
    M_STATE_CAST_END      = 12,
    M_STATE_CLAW_END      = 13,
    // clang-format on
} M_STATE;

typedef enum {
    M_ANIM_INITIAL = 4,
    M_ANIM_DEATH = 5,
} M_ANIM;

typedef struct {
    int32_t claw_damage;
    int32_t tail_damage;
    bool is_venomous;
} M_PRIV;

static const BITE m_RightHand = { .pos = { .x = 0, .y = 128, .z = 0 },
                                  .mesh_num = 2 };
static const BITE m_LeftHand = { .pos = { .x = 0, .y = 128, .z = 0 },
                                 .mesh_num = 4 };
static const BITE m_RightClaw = { .pos = { .x = 0, .y = 0, .z = 0 },
                                  .mesh_num = 2 };
static const BITE m_LeftClaw = { .pos = { .x = 0, .y = 0, .z = 0 },
                                 .mesh_num = 4 };
static const BITE m_Tail = { .pos = { .x = 0, .y = 0, .z = 0 },
                             .mesh_num = 15 };

static void M_Initialise(const int16_t item_num)
{
    Creature_Initialise(item_num);
    ITEM *const item = Item_Get(item_num);
    Item_SwitchToAnim(item, M_ANIM_INITIAL, 0);
    item->current_anim_state = M_STATE_HOVER;
    item->goal_anim_state = M_STATE_HOVER;
}

static void M_TriggerSparks(const XYZ_32 pos, const XYZ_32 vel)
{
    if (!Sparks_IsPosInRange(pos, M_SPARK_RANGE)) {
        return;
    }

    SPARK *const spark = Sparks_InitialiseSpark(SPARK_CONTEXT_PARTICLE);
    if (spark == nullptr) {
        return;
    }

    spark->src_color = (RGB_888) {};
    spark->dst_color.r = (Random_GetControl() & 0x7F) + 64;
    spark->dst_color.g = spark->dst_color.r;
    spark->dst_color.b = 0;
    spark->life = 16;
    spark->s_life = 16;
    spark->col_fade_speed = 4;
    spark->fade_to_black = 4;
    spark->draw_type = DRAW_BLEND_ADD;
    spark->extras = 0;
    spark->dynamic = -1;
    spark->pos = pos;
    spark->vel.x = (int16_t)vel.x;
    spark->vel.y = (int16_t)vel.y;
    spark->vel.z = (int16_t)vel.z;
    spark->friction = 34;
    spark->scalar = 1;
    spark->size.width = (Random_GetControl() & 3) + 4;
    spark->src_size.width = spark->size.width;
    spark->size.height = spark->size.width;
    spark->src_size.height = spark->size.width;
    spark->dst_size.width = (Random_GetControl() & 1) + 1;
    spark->dst_size.height = spark->dst_size.width;
    spark->max_y_vel = 0;
    spark->gravity = 0;
    spark->flags = SPARK_F_NONE;
    Sparks_FinishSetup(spark);
}

static void M_TriggerFlame(
    const int16_t item_num, const int32_t node, const int32_t size)
{
    const ITEM *const item = Item_Get(item_num);
    if (!Sparks_IsPosInRange(item->pos, M_SPARK_RANGE)) {
        return;
    }

    SPARK *const spark =
        Sparks_InitialiseSpriteSpark(SPARK_TYPE_EXPLOSION, SPARK_CONTEXT_FIRE);
    if (spark == nullptr) {
        return;
    }

    spark->src_color = (RGB_888) {};
    spark->dst_color.r = (Random_GetControl() & 0x7F) + 32;
    spark->dst_color.g = spark->dst_color.r;
    spark->dst_color.b = 0;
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
    spark->node_num = node;
    spark->scalar = 2;

    const uint8_t spark_size = size + (Random_GetControl() & 0xF);
    spark->size.width = spark_size;
    spark->src_size.width = spark_size;
    spark->size.height = spark_size;
    spark->src_size.height = spark_size;
    spark->dst_size.width = spark_size >> 4;
    spark->dst_size.height = spark_size >> 4;
    Sparks_FinishSetup(spark);
}

static void M_LaunchMissile(
    const ITEM *const item, const XYZ_32 hand, const BITE *const bite)
{
    XYZ_32 target = bite->pos;
    target.y <<= 1;
    Collide_GetJointAbsPosition(item, &target, bite->mesh_num);

    int16_t angles[2];
    Math_GetVectorAngles(
        target.x - hand.x, target.y - hand.y, target.z - hand.z, angles);
    EnemyMissile_Trigger(
        O_HARPY_MISSILE, hand, angles[0], angles[1], item->room_num,
        ENEMY_MISSILE_AIMED);
}

static void M_Cast(ITEM *const item, const int16_t item_num)
{
    CREATURE *const harpy = item->creature_data;
    harpy->flags++;

    XYZ_32 right = m_RightHand.pos;
    Collide_GetJointAbsPosition(item, &right, m_RightHand.mesh_num);
    XYZ_32 left = m_LeftHand.pos;
    Collide_GetJointAbsPosition(item, &left, m_LeftHand.mesh_num);

    const int32_t timer = harpy->flags;
    if (timer >= M_FIRE_SPARKS_START && timer <= M_FIRE_SPARKS_END
        && (Random_GetControl() & 0x1F) < timer) {
        for (int32_t i = 0; i < 2; i++) {
            const XYZ_32 hands[2] = { right, left };
            for (int32_t j = 0; j < 2; j++) {
                const XYZ_32 pos = {
                    .x = (Random_GetControl() & 0x7FF) + hands[j].x - 1024,
                    .y = (Random_GetControl() & 0x7FF) + hands[j].y - 1024,
                    .z = (Random_GetControl() & 0x7FF) + hands[j].z - 1024,
                };
                M_TriggerSparks(
                    pos,
                    (XYZ_32) {
                        .x = (int16_t)((hands[j].x - pos.x) << 3),
                        .y = (int16_t)((hands[j].y - pos.y) << 3),
                        .z = (int16_t)((hands[j].z - pos.z) << 3),
                    });
            }
        }
    }

    const int32_t size = MIN(timer * 2, M_FIRE_FLAME_MAX_SIZE);
    if (timer < M_FIRE_FLAME_END) {
        const int32_t wibble = (int32_t)(Output_GetTimeInGame() * 4) & 0xF;
        if (wibble == 8) {
            M_TriggerFlame(item_num, 4, size);
        } else if (wibble == 0) {
            M_TriggerFlame(item_num, 5, size);
        }
    }

    if (timer >= M_FIRE_MISSILES_START && timer <= M_FIRE_MISSILES_END) {
        if (((int32_t)Output_GetTimeInGame() & 1) != 0) {
            M_LaunchMissile(item, right, &m_RightHand);
        } else {
            M_LaunchMissile(item, left, &m_LeftHand);
        }
    }
}

static void M_TargetDecoy(CREATURE *const harpy, const ITEM *const item)
{
    int32_t best_distance = INT32_MAX;
    for (int32_t i = 0; i < LOT_SLOT_COUNT; i++) {
        const CREATURE *const creature = LOT_GetBaddieSlot(i);
        if (creature->item_num == NO_ITEM) {
            continue;
        }

        ITEM *const candidate = Item_Get(creature->item_num);
        if (candidate->object_id != O_LARA_DOUBLE) {
            continue;
        }

        const int32_t dx = candidate->pos.x - item->pos.x;
        const int32_t dz = candidate->pos.z - item->pos.z;
        const int32_t distance = SQUARE(dx) + SQUARE(dz);
        if (distance < best_distance) {
            harpy->enemy = candidate;
            best_distance = distance;
        }
    }
}

// Returns how far the lowest point of the dead harpy is below its origin,
// because the death animations pose it partly below it.
static int32_t M_GetDepthBelowOrigin(const ITEM *const item)
{
    return MAX(0, Item_GetBoundsAccurate(item)->max.y);
}

static void M_RestOnFloor(ITEM *const item)
{
    item->pos.y = item->floor - M_GetDepthBelowOrigin(item);
}

static void M_ControlDead(ITEM *const item)
{
    item->hit_points = 0;
    switch (item->current_anim_state) {
    case M_STATE_DEATH_START:
        item->goal_anim_state = M_STATE_DEATH_FALL;
        [[fallthrough]];

    case M_STATE_DEATH_FALL:
        if (item->pos.y + M_GetDepthBelowOrigin(item) >= item->floor) {
            M_RestOnFloor(item);
            item->fall_speed = 0;
            item->gravity = false;
            item->goal_anim_state = M_STATE_DEATH;
        }
        item->rot.x = 0;
        break;

    case M_STATE_DEATH:
        item->rot.x = 0;
        break;

    default:
        Item_SwitchToAnim(item, M_ANIM_DEATH, 0);
        item->current_anim_state = M_STATE_DEATH_START;
        item->goal_anim_state = M_STATE_DEATH_START;
        item->gravity = true;
        item->speed = 0;
        item->rot.x = 0;
        break;
    }
}

static int16_t M_ControlAlive(
    ITEM *const item, const int16_t item_num, int16_t joints[3])
{
    CREATURE *const harpy = item->creature_data;
    const M_PRIV *const p = item->priv;
    ITEM *const lara_item = Lara_GetItem();

    if (item->ai_bits != 0) {
        Creature_GetAITarget(harpy);
    }
    harpy->enemy = nullptr;
    M_TargetDecoy(harpy, item);

    AI_INFO info;
    Creature_AIInfo(item, &info);
    const ITEM *const enemy = harpy->enemy;

    Creature_Mood(item, &info, true);
    const int16_t angle = Creature_Turn(item, harpy->maximum_turn);

    if (info.ahead) {
        joints[0] = info.angle >> 1;
        joints[1] = info.x_angle;
        joints[2] = info.angle >> 1;
    }

    const int32_t enemy_dy = ABS(enemy->pos.y - item->pos.y);

    switch (item->current_anim_state) {
    case M_STATE_HOVER:
        harpy->flags = 0;
        harpy->maximum_turn = M_TURN_FAST;
        if (enemy->pos.y > item->pos.y + M_DIVE_HEIGHT
            && item->floor > item->pos.y + M_DIVE_HEIGHT) {
            item->goal_anim_state = M_STATE_DIVE;
            break;
        }
        if (info.ahead) {
            if (enemy_dy <= M_REACH_HEIGHT && info.distance < M_TAIL_RANGE) {
                item->goal_anim_state = M_STATE_TAIL;
                break;
            }
            if (enemy_dy <= M_REACH_HEIGHT && info.distance < M_CLAW_RANGE) {
                item->goal_anim_state = M_STATE_CLAW_START;
                break;
            }
        }
        if (enemy == lara_item && Creature_CanSeeEnemy(item, &info)
            && info.distance > M_CAST_RANGE && (Random_GetControl() & 1) != 0) {
            item->goal_anim_state = M_STATE_CAST;
            harpy->flags = 0;
        } else {
            item->goal_anim_state = M_STATE_FLY;
        }
        break;

    case M_STATE_FLY:
        harpy->maximum_turn = M_TURN_FAST;
        harpy->flags = 0;
        if (item->required_anim_state != 0) {
            item->goal_anim_state = item->required_anim_state;
            if (item->goal_anim_state == M_STATE_CAST) {
                harpy->flags = 0;
            }
        } else if (
            item->hit_status
            || (!info.ahead && (Random_GetControl() & 1) != 0)) {
            item->goal_anim_state = M_STATE_EVADE;
        } else if (info.ahead && info.distance < M_TAIL_RANGE) {
            item->goal_anim_state = M_STATE_TAIL;
        } else if (
            !info.ahead || info.distance < M_CLAW_RANGE
            || info.distance <= M_CAST_RANGE
            || (Random_GetControl() & 1) == 0) {
            item->goal_anim_state = M_STATE_CLAW_START;
        } else {
            item->goal_anim_state = M_STATE_CAST;
            harpy->flags = 0;
        }
        break;

    case M_STATE_CLAW_START:
        harpy->maximum_turn = M_TURN_SLOW;
        if (info.ahead && info.distance < M_CLAW_RANGE) {
            item->goal_anim_state = M_STATE_CLAW;
        } else {
            item->goal_anim_state = M_STATE_CLAW_END;
        }
        break;

    case M_STATE_CLAW:
        harpy->maximum_turn = M_TURN_SLOW;
        item->goal_anim_state = M_STATE_FLY;
        if ((item->touch_bits & M_CLAW_TOUCH) != 0
            || (enemy != lara_item && enemy_dy <= M_REACH_HEIGHT
                && info.distance < M_DECOY_RANGE)) {
            Lara_TakeDamage(p->claw_damage, true);
            if (Item_ShouldSpawnBlood(enemy)) {
                Creature_EffectEx(
                    item,
                    (item->touch_bits & M_LEFT_CLAW_TOUCH) != 0 ? &m_LeftClaw
                                                                : &m_RightClaw,
                    5, -1, Spawn_Blood);
            }
        }
        break;

    case M_STATE_TAIL:
        harpy->maximum_turn = M_TURN_SLOW;
        if (harpy->flags == 0
            && ((item->touch_bits & M_TAIL_TOUCH) != 0
                || (enemy != lara_item && enemy_dy <= M_REACH_HEIGHT
                    && info.distance < M_DECOY_RANGE))) {
            Lara_TakeDamage(p->tail_damage, true);
            if (Item_ShouldSpawnBlood(enemy)) {
                Creature_EffectEx(item, &m_Tail, 10, -1, Spawn_Blood);
            }
            if (p->is_venomous && enemy == lara_item) {
                Lara_GetLaraInfo()->poison.target += M_POISON_AMOUNT;
            }
            harpy->flags = 1;
        }
        break;

    case M_STATE_CAST_END:
        if (info.ahead && info.distance > M_CAST_RANGE) {
            item->goal_anim_state = M_STATE_FLY;
            item->required_anim_state = M_STATE_CAST;
        } else if ((Random_GetControl() & 1) != 0) {
            item->goal_anim_state = M_STATE_HOVER;
        }
        break;

    case M_STATE_CLAW_END:
        item->goal_anim_state = M_STATE_FLY;
        break;

    case M_STATE_DIVE:
        if (enemy->pos.y < item->pos.y + M_DIVE_HEIGHT
            || item->floor < item->pos.y + M_DIVE_HEIGHT) {
            item->goal_anim_state = M_STATE_HOVER;
        }
        break;

    case M_STATE_CAST:
        M_Cast(item, item_num);
        break;
    }

    return angle;
}

static void M_Control(const int16_t item_num)
{
    if (!Creature_Activate(item_num)) {
        return;
    }

    ITEM *const item = Item_Get(item_num);
    int16_t angle = 0;
    int16_t joints[3] = {};
    if (item->hit_points <= 0) {
        M_ControlDead(item);
    } else {
        angle = M_ControlAlive(item, item_num, joints);
    }

    Creature_Tilt(item, 0);
    for (int32_t i = 0; i < 3; i++) {
        Creature_Joint(item, i, joints[i]);
    }
    Creature_Animate(item_num, angle, 0);
    // Rests the body again with the bounds of the frame that the animation
    // has just moved to, which are the ones that get drawn.
    if (item->hit_points <= 0 && item->current_anim_state == M_STATE_DEATH) {
        M_RestOnFloor(item);
    }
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
    obj->lot_setup = LOT_Setup(LOT_SETUP_FLYER);
    obj->lot_setup.fly = STEP_L / 8;

    obj->priv_size = sizeof(M_PRIV);
    obj->intelligent = true;
    obj->save_flags = true;
    obj->save_anim = true;
    obj->save_hitpoints = true;
    obj->save_position = true;

    OBJECT_PROPERTIES(
        obj, ITEM_PROPERTY_MAX_HIT_POINTS(M_HIT_POINTS),
        OBJECT_PROPERTY(
            M_PRIV, claw_damage, M_CLAW_DAMAGE,
            "Damage dealt by each claw swipe."),
        OBJECT_PROPERTY(
            M_PRIV, tail_damage, M_TAIL_DAMAGE, "Damage dealt by the tail."),
        OBJECT_PROPERTY(
            M_PRIV, is_venomous, true,
            "Whether or not the tail poisons Lara."));
}

REGISTER_OBJECT(O_HARPY, M_Setup)
