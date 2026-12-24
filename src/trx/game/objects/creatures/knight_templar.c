#include <trx/core/utils.h>
#include <trx/game/creature.h>
#include <trx/game/lara.h>
#include <trx/game/objects.h>
#include <trx/game/objects/property.h>
#include <trx/game/random.h>
#include <trx/game/sparks.h>
#include <trx/game/spawn.h>

// clang-format off
#define M_HIT_POINTS        15
#define M_RADIUS            (WALL_L / 8) // = 128
#define M_PIVOT             50
#define M_DAMAGE            120
#define M_TOUCH_BITS        0xC00
#define M_NEAR_DIST         SQUARE(WALL_L * 2 / 3) // = 465124
#define M_WALK_TURN         (DEG_1 * 7) // = 1274
#define M_STOP_TURN         (DEG_1 * 2) // = 364
#define M_FACE_TURN         DEG_1
#define M_SWING_START       43
#define M_SWING_END         50
#define M_SWORD_MESH        10
#define M_SWORD_TIP_MESH    11
// clang-format on

typedef enum {
    M_STATE_STOP = 1,
    M_STATE_WALK = 2,
    M_STATE_ATTACK_1 = 3,
    M_STATE_ATTACK_2 = 4,
    M_STATE_ATTACK_3 = 5,
    M_STATE_BLOCK = 6,
    M_STATE_BLOCK_HIT_1 = 7,
    M_STATE_BLOCK_HIT_2 = 8,
} M_STATE;

typedef enum {
    // clang-format off
    M_ANIM_STOP_1 = 0,
    M_ANIM_STOP_2 = 1,
    M_ANIM_START  = 2,
    M_ANIM_STOP_3 = 11,
    M_ANIM_STOP_4 = 12,
    // clang-format on
} M_ANIM;

static const BITE m_Bite = {
    .pos = {},
    .mesh_num = M_SWORD_TIP_MESH,
};

static void M_Initialise(const int16_t item_num)
{
    Creature_Initialise(item_num);
    ITEM *const item = Item_Get(item_num);
    item->include_in_kill_stats = false;
    Item_SwitchToAnim(item, M_ANIM_START, 0);
    item->current_anim_state = M_STATE_STOP;
    item->goal_anim_state = M_STATE_STOP;
    Item_SetMeshVisible(item, M_SWORD_TIP_MESH, false);
}

static ITEM_HIT_EFFECT M_GetHitEffect(const ITEM *const item)
{
    return ITEM_HIT_SMOKE;
}

static void M_TriggerSparks(const ITEM *const item)
{
    const int16_t anim = Item_GetRelativeAnim(item);
    if (anim != M_ANIM_STOP_1 && anim != M_ANIM_STOP_2 && anim != M_ANIM_STOP_3
        && anim != M_ANIM_STOP_4) {
        return;
    }
    if ((Random_GetControl() & 1) == 0) {
        return;
    }

    XYZ_32 pos = { .x = 0, .y = 48, .z = 448 };
    Collide_GetJointAbsPosition(item, &pos, M_SWORD_MESH);
    const XYZ_32 vel = {
        .x = (Random_GetControl() & 0x1FF) - 256,
        .y = -128 - (Random_GetControl() & 0x7F),
        .z = (Random_GetControl() & 0x1FF) - 256,
    };
    Sparks_TriggerFlareSparks(pos, vel, false);
}

static void M_FaceEnemy(ITEM *const item, const AI_INFO *const info)
{
    if (ABS(info->angle) < M_FACE_TURN) {
        item->rot.y += info->angle;
    } else if (info->angle < 0) {
        item->rot.y -= M_FACE_TURN;
    } else {
        item->rot.y += M_FACE_TURN;
    }
}

static void M_Control(const int16_t item_num)
{
    if (!Creature_Activate(item_num)) {
        return;
    }

    ITEM *const item = Item_Get(item_num);
    M_TriggerSparks(item);

    CREATURE *const creature = item->creature_data;
    const LARA_INFO *const lara = Lara_GetLaraInfo();
    ITEM *const lara_item = Lara_GetItem();

    if (item->hit_points < item->max_hit_points) {
        item->hit_points = item->max_hit_points;
    }

    if (item->ai_bits != 0) {
        Creature_GetAITarget(creature);
    } else if (creature->hurt_by_lara) {
        creature->enemy = lara_item;
    }

    AI_INFO info = {};
    Creature_AIInfo(item, &info);
    Creature_Mood(item, &info, true);
    const int16_t angle = Creature_Turn(item, creature->maximum_turn);

    int16_t head = 0;
    int16_t torso_x = 0;
    int16_t torso_y = 0;
    if (info.ahead) {
        torso_y = info.angle / 2;
        head = info.angle / 2;
        torso_x = info.x_angle;
    }

    switch (item->current_anim_state) {
    case M_STATE_STOP:
        creature->flags = 0;
        creature->maximum_turn = M_STOP_TURN;

        if (info.distance > M_NEAR_DIST) {
            item->goal_anim_state = M_STATE_WALK;
        } else if ((Random_GetControl() & 1) != 0) {
            item->goal_anim_state = M_STATE_ATTACK_2;
        } else if ((Random_GetControl() & 1) != 0) {
            item->goal_anim_state = M_STATE_ATTACK_1;
        } else {
            item->goal_anim_state = M_STATE_ATTACK_3;
        }

        if (info.distance > M_NEAR_DIST && lara->target == item) {
            item->goal_anim_state = M_STATE_BLOCK;
        }
        break;

    case M_STATE_WALK:
        creature->maximum_turn = M_WALK_TURN;

        if (lara->target == item || info.distance <= M_NEAR_DIST) {
            item->goal_anim_state = M_STATE_STOP;
        }
        break;

    case M_STATE_BLOCK:
        creature->maximum_turn = 0;
        M_FaceEnemy(item, &info);

        if (item->hit_status) {
            item->goal_anim_state = (Random_GetControl() & 1) != 0
                ? M_STATE_BLOCK_HIT_1
                : M_STATE_BLOCK_HIT_2;
        } else if (info.distance <= M_NEAR_DIST || lara->target != item) {
            item->goal_anim_state = M_STATE_STOP;
        } else {
            item->goal_anim_state = M_STATE_BLOCK;
        }
        break;

    case M_STATE_ATTACK_1:
    case M_STATE_ATTACK_2:
    case M_STATE_ATTACK_3:
        creature->maximum_turn = 0;
        M_FaceEnemy(item, &info);

        if (Item_TestFrameRange(item, M_SWING_START, M_SWING_END)) {
            XYZ_32 pos = {};
            Collide_GetJointAbsPosition(item, &pos, M_SWORD_TIP_MESH);
            Creature_ShatterStatics(item, pos);

            if (creature->flags == 0
                && (item->touch_bits & M_TOUCH_BITS) != 0) {
                Lara_TakeDamage(M_DAMAGE, true);
                Creature_EffectEx(item, &m_Bite, 20, -1, Spawn_Blood);
                creature->flags = 1;
            }
        }
        break;
    }

    Creature_Tilt(item, 0);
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
    obj->get_hit_effect_func = M_GetHitEffect;
    obj->control_func = M_Control;

    obj->shadow_size = UNIT_SHADOW / 2;
    obj->pivot_length = M_PIVOT;
    obj->radius = M_RADIUS;

    obj->intelligent = true;
    obj->save_anim = true;
    obj->save_flags = true;
    obj->save_hitpoints = true;
    obj->save_position = true;

    Object_GetBone(obj, 6)->rot.y = true;
    Object_GetBone(obj, 6)->rot.x = true;
    Object_GetBone(obj, 14)->rot.y = true;
    OBJECT_PROPERTIES(obj, ITEM_PROPERTY_MAX_HIT_POINTS(M_HIT_POINTS));
}

REGISTER_OBJECT(O_KNIGHT_TEMPLAR, M_Setup)
