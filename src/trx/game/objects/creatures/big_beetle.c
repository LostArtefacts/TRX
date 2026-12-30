#include <trx/core/utils.h>
#include <trx/game/creature.h>
#include <trx/game/lara.h>
#include <trx/game/objects.h>
#include <trx/game/objects/property.h>
#include <trx/game/pathing.h>
#include <trx/game/random.h>
#include <trx/game/spawn.h>

// clang-format off
#define M_HIT_POINTS     30
#define M_RADIUS         (WALL_L / 5) // = 204
#define M_PIVOT          50
#define M_DAMAGE         50
#define M_BITE_TOUCH     0x60
#define M_TURN_SLOW      DEG_1 // = 182
#define M_TURN_FAST      (DEG_1 * 7) // = 1274
#define M_WAKE_RANGE     SQUARE(WALL_L * 3) // = 9437184
#define M_BITE_RANGE     SQUARE(STEP_L) // = 65536
#define M_LAND_SPEED     51
// clang-format on

typedef enum {
    // clang-format off
    M_ANIM_INITIAL = 3,
    M_ANIM_DEATH   = 5,
    // clang-format on
} M_ANIM;

typedef enum {
    // clang-format off
    M_STATE_IDLE        = 1,
    M_STATE_TAKE_OFF    = 2,
    M_STATE_FLY         = 3,
    M_STATE_ATTACK      = 4,
    M_STATE_LAND        = 5,
    M_STATE_DEATH_START = 6,
    M_STATE_DEATH_FALL  = 7,
    M_STATE_DEATH       = 8,
    M_STATE_HOVER       = 9,
    // clang-format on
} M_STATE;

typedef struct {
    int32_t damage;
} M_PRIV;

static const BITE m_Bite = {
    .pos = { .x = 0, .y = 0, .z = 0 },
    .mesh_num = 12,
};

static void M_Initialise(const int16_t item_num)
{
    Creature_Initialise(item_num);
    ITEM *const item = Item_Get(item_num);
    Item_SwitchToAnim(item, M_ANIM_INITIAL, 0);
    item->current_anim_state = M_STATE_IDLE;
    item->goal_anim_state = M_STATE_IDLE;
}

static void M_ControlDead(ITEM *const item)
{
    switch (item->current_anim_state) {
    case M_STATE_DEATH_START:
        break;

    case M_STATE_DEATH_FALL:
        if (item->pos.y >= item->floor) {
            item->pos.y = item->floor;
            item->gravity = false;
            item->fall_speed = 0;
            item->goal_anim_state = M_STATE_DEATH;
        }
        break;

    case M_STATE_DEATH:
        item->pos.y = item->floor;
        break;

    default:
        Item_SwitchToAnim(item, M_ANIM_DEATH, 0);
        item->current_anim_state = M_STATE_DEATH_START;
        item->gravity = true;
        item->speed = 0;
        break;
    }
    item->rot.x = 0;
}

static int16_t M_ControlAlive(ITEM *const item)
{
    CREATURE *const beetle = item->creature_data;
    const M_PRIV *const p = item->priv;

    AI_INFO info;
    Creature_AIInfo(item, &info);
    Creature_UpdateMood(item, &info, true);
    if (beetle->flags != 0) {
        beetle->mood = MOOD_ESCAPE;
    }
    Creature_ApplyMood(item, &info, true);
    const int16_t angle = Creature_Turn(item, beetle->maximum_turn);

    if (info.distance > M_WAKE_RANGE || (Random_GetControl() & 0x7F) == 0
        || item->hit_status) {
        beetle->flags = 0;
    }

    const bool is_provoked =
        item->hit_status || beetle->hurt_by_lara || item->ai_bits == AI_MODIFY;

    switch (item->current_anim_state) {
    case M_STATE_IDLE:
        item->pos.y = item->floor;
        beetle->maximum_turn = M_TURN_SLOW;
        if (is_provoked || info.distance < M_WAKE_RANGE) {
            item->goal_anim_state = M_STATE_TAKE_OFF;
        }
        break;

    case M_STATE_LAND:
        beetle->flags = 0;
        item->pos.y = MIN(item->pos.y + M_LAND_SPEED, item->floor);
        break;

    case M_STATE_HOVER:
        beetle->maximum_turn = M_TURN_FAST;
        if (item->required_anim_state != 0) {
            item->goal_anim_state = item->required_anim_state;
        } else if (
            item->hit_status || Random_GetControl() < 384
            || item->ai_bits == AI_MODIFY) {
            item->goal_anim_state = M_STATE_FLY;
        } else if (
            (beetle->mood == MOOD_BORED || Random_GetControl() < 128)
            && !beetle->hurt_by_lara && item->ai_bits != AI_MODIFY) {
            item->goal_anim_state = M_STATE_FLY;
        } else if (
            info.ahead && info.distance < M_BITE_RANGE && beetle->flags == 0) {
            item->goal_anim_state = M_STATE_ATTACK;
        }
        break;

    case M_STATE_FLY:
        beetle->maximum_turn = M_TURN_FAST;
        if (item->required_anim_state != 0) {
            item->goal_anim_state = item->required_anim_state;
        } else if (info.ahead && info.distance < M_BITE_RANGE) {
            item->goal_anim_state = M_STATE_HOVER;
        }
        break;

    case M_STATE_ATTACK:
        beetle->maximum_turn = M_TURN_FAST;
        if (info.ahead && info.distance < M_BITE_RANGE) {
            item->goal_anim_state = M_STATE_ATTACK;
        } else if (!info.ahead && info.distance < M_BITE_RANGE) {
            item->goal_anim_state = M_STATE_HOVER;
        } else {
            item->goal_anim_state = M_STATE_HOVER;
            item->required_anim_state = M_STATE_FLY;
        }
        if (beetle->flags == 0 && (item->touch_bits & M_BITE_TOUCH) != 0) {
            Lara_TakeDamage(p->damage, true);
            Creature_EffectEx(item, &m_Bite, 5, -1, Spawn_Blood);
            beetle->flags = 1;
        }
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
    if (item->hit_points <= 0) {
        M_ControlDead(item);
    } else {
        angle = M_ControlAlive(item);
    }

    Creature_Tilt(item, angle * 2);
    Creature_Animate(item_num, angle, angle);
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
        OBJECT_PROPERTY(M_PRIV, damage, M_DAMAGE, "Damage dealt by the bite."));
}

REGISTER_OBJECT(O_BIG_BEETLE, M_Setup)
