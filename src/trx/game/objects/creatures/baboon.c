#include <trx/core/json/util/read_io.h>
#include <trx/core/json/util/write_io.h>
#include <trx/core/math/geom.h>
#include <trx/core/utils.h>
#include <trx/game/creature.h>
#include <trx/game/fx/shockwave.h>
#include <trx/game/interpolation.h>
#include <trx/game/items/anim.h>
#include <trx/game/lara.h>
#include <trx/game/objects/common.h>
#include <trx/game/objects/general/switch.h>
#include <trx/game/objects/property.h>
#include <trx/game/output/flash.h>
#include <trx/game/pathing.h>
#include <trx/game/random.h>
#include <trx/game/rooms.h>
#include <trx/game/rooms/utils.h>
#include <trx/game/spawn.h>

// clang-format off
#define M_HIT_POINTS       30
#define M_DAMAGE           70
#define M_RADIUS           (WALL_L / 4) // = 256
#define M_PIVOT            200
#define M_WALK_TURN        (7 * DEG_1) // = 1274
#define M_RUN_TURN         (11 * DEG_1) // = 2002
#define M_BITE_TOUCH       0x1800
#define M_NEAR_RANGE       SQUARE(WALL_L * 2 / 3) // = 465124
#define M_ATTACK_RANGE     SQUARE(WALL_L / 3) // = 116281
#define M_ROLL_RANGE       SQUARE(WALL_L) // = 1048576
#define M_FOLLOW_RANGE     SQUARE(WALL_L) // = 1048576
#define M_FAR_RANGE        SQUARE(WALL_L * 2) // = 4194304
#define M_WAIT_CHANCE      256
#define M_F_SCENE_TRIGGER  212
#define M_SHOCKWAVE_RISE   128
#define M_SHOCKWAVE_LIFE   40
// clang-format on

typedef enum {
    // clang-format off
    M_STATE_EMPTY       = 0,
    M_STATE_WALK        = 2,
    M_STATE_STAND       = 3,
    M_STATE_RUN         = 4,
    M_STATE_PICKUP      = 5,
    M_STATE_SIT         = 6,
    M_STATE_EAT         = 7,
    M_STATE_SCRATCH     = 8,
    M_STATE_ROLL        = 9,
    M_STATE_ANGRY       = 10,
    M_STATE_DEATH       = 11,
    M_STATE_ATTACK_LOW  = 12,
    M_STATE_ATTACK_HIGH = 13,
    M_STATE_ATTACK_JUMP = 14,
    M_STATE_SCENE       = 21,
    // clang-format on
} M_STATE;

typedef enum {
    // clang-format off
    M_ANIM_SIT   = 2,
    M_ANIM_DEATH = 14,
    M_ANIM_SCENE = 31,
    // clang-format on
} M_ANIM;

typedef struct {
    int32_t damage;
    XYZ_32 spawn_pos;
    bool is_scene_done;
    bool are_switches_locked;
} M_PRIV;

static const BITE m_Bite = {
    .pos = { .x = 10, .y = 10, .z = 11 },
    .mesh_num = 4,
};

static int32_t M_GetOCB(const ITEM *const item)
{
    TRX_VALUE ocb = {};
    if (!ObjectProperty_GetItemValue(item, "ocb", &ocb)
        || ocb.type != TVT_S32) {
        return 0;
    }
    return ocb.as_int;
}

static RESULT M_LoadPriv(ITEM *const item, JSON_READ_IO *const io)
{
    M_PRIV *const p = item->priv;
    MUST(JSON_READ_OPT(io, "spawn_pos", &p->spawn_pos));
    MUST(JSON_READ_OPT(io, "is_scene_done", &p->is_scene_done));
    MUST(JSON_READ_OPT(io, "are_switches_locked", &p->are_switches_locked));
    return OK;
}

static void M_SavePriv(const ITEM *const item, JSON_WRITE_IO *const io)
{
    const M_PRIV *const p = item->priv;
    JSONW_WRITE(io, "spawn_pos", p->spawn_pos);
    JSONW_WRITE(io, "is_scene_done", p->is_scene_done);
    JSONW_WRITE(io, "are_switches_locked", p->are_switches_locked);
}

static void M_Initialise(const int16_t item_num)
{
    Creature_Initialise(item_num);

    ITEM *const item = Item_Get(item_num);
    item->include_in_kill_stats = false;
    M_PRIV *const p = item->priv;
    Item_SwitchToAnim(item, M_ANIM_SIT, 0);
    item->current_anim_state = M_STATE_SIT;
    item->goal_anim_state = M_STATE_SIT;

    p->spawn_pos = (XYZ_32) {
        .x = ROUND_TO_SECTOR_MID(item->pos.x),
        .y = ROUND_TO_CLICK(item->pos.y),
        .z = ROUND_TO_SECTOR_MID(item->pos.z),
    };
    p->is_scene_done = M_GetOCB(item) != 0;
    if (item->object_id == O_BABOON_NORMAL) {
        item->ai_bits = AI_FOLLOW;
    }
}

static void M_SetSwitchesLocked(ITEM *const item, const bool is_locked)
{
    M_PRIV *const p = item->priv;
    const ROOM *const room = Room_Get(item->room_num);
    for (int16_t item_num = room->item_num; item_num != NO_ITEM;) {
        ITEM *const other = Item_Get(item_num);
        if (other->object_id == O_SWITCH_TYPE_CROWBAR) {
            Switch_SetLocked(other, is_locked);
        }
        item_num = other->next_item;
    }
    p->are_switches_locked = is_locked;
}

static void M_Explode(ITEM *const item)
{
    for (int32_t i = 0; i < 4; i++) {
        FX_Shockwave_Create(&(FX_SHOCKWAVE_SETUP) {
            .pos = {
                .x = item->pos.x,
                .y = item->pos.y - M_SHOCKWAVE_RISE,
                .z = item->pos.z,
            },
            .inner_radius = 640,
            .outer_radius = 512,
            .speed = -48,
            .x_rot = i * DEG_45,
            .color = { .r = 0, .g = 32, .b = 128 },
            .life = M_SHOCKWAVE_LIFE,
        });
    }
    Output_Flash_Trigger((RGB_888) { .r = 255, .g = 64, .b = 0 });
}

static void M_Respawn(const int16_t item_num)
{
    ITEM *const item = Item_Get(item_num);
    const M_PRIV *const p = item->priv;

    M_Explode(item);
    item->pos = p->spawn_pos;
    int16_t room_num = NO_ROOM;
    Room_GetOutsideStatus(item->pos, nullptr, &room_num);
    if (room_num != NO_ROOM && room_num != item->room_num) {
        Item_UpdateRoom(item_num, room_num);
    }
    Interpolation_RememberItem(item);

    Item_SwitchToAnim(item, M_ANIM_SIT, 0);
    item->current_anim_state = M_STATE_SIT;
    item->goal_anim_state = M_STATE_SIT;
    item->hit_points = item->max_hit_points;
    item->after_death = 0;
    item->trigger.mask = 0;
    Item_Deactivate(item_num);
    Item_SetVisible(item, false);

    if (item->object_id != O_BABOON_NORMAL || !p->is_scene_done) {
        if (item->object_id == O_BABOON_NORMAL || !p->is_scene_done) {
            item->ai_bits = AI_FOLLOW;
        }
        M_SetSwitchesLocked(item, false);
    }
}

static void M_TestTriggers(const XYZ_32 pos, const int16_t room_num)
{
    const ITEM trigger_item = {
        .object_id = NO_OBJECT,
        .pos = pos,
        .room_num = room_num,
    };
    Room_TestTriggersEx(&trigger_item, true);
}

static void M_Turn(ITEM *const item, const int16_t angle)
{
    if (ABS(angle) < M_WALK_TURN) {
        item->rot.y += angle;
    } else if (angle < 0) {
        item->rot.y -= M_WALK_TURN;
    } else {
        item->rot.y += M_WALK_TURN;
    }
}

static bool M_IsInScene(const ITEM *const item)
{
    return item->current_anim_state == M_STATE_SCENE;
}

static void M_ControlDead(const int16_t item_num, ITEM *const item)
{
    if (item->current_anim_state != M_STATE_DEATH) {
        Item_SwitchToAnim(item, M_ANIM_DEATH, 0);
        item->current_anim_state = M_STATE_DEATH;
    } else if (
        item->current_anim_state == M_STATE_DEATH
        && Item_TestFrameEqual(item, -1)) {
        M_Respawn(item_num);
    }
}

static void M_ControlAlive(
    const int16_t item_num, ITEM *const item, int16_t *const angle,
    int16_t *const tilt, int16_t *const head)
{
    CREATURE *const creature = item->creature_data;
    M_PRIV *const p = item->priv;
    ITEM *const lara_item = Lara_GetItem();
    const LARA_INFO *const lara = Lara_GetLaraInfo();

    Creature_GetAITarget(creature);
    if (item->object_id != O_BABOON_NORMAL || creature->hurt_by_lara) {
        creature->enemy = lara_item;
    }

    AI_INFO info;
    Creature_AIInfo(item, &info);
    if (!creature->hurt_by_lara && item->object_id == O_BABOON_NORMAL
        && creature->enemy == lara_item) {
        creature->enemy = nullptr;
    }

    int32_t dist;
    if (creature->enemy == lara_item) {
        dist = info.distance;
    } else {
        const int32_t dx = lara_item->pos.x - item->pos.x;
        const int32_t dz = lara_item->pos.z - item->pos.z;
        dist = XYZ_32_GetLength2((XYZ_32) { dx, 0, dz });
    }

    Creature_UpdateMood(item, &info, true);
    if ((item->ai_bits & AI_FOLLOW) != 0 && dist > M_FOLLOW_RANGE) {
        creature->maximum_turn >>= 2;
        creature->mood = MOOD_BORED;
    }
    Creature_ApplyMood(item, &info, true);
    *angle = Creature_Turn(item, creature->maximum_turn);

    switch (item->current_anim_state) {
    case M_STATE_SIT:
        creature->flags = 0;
        creature->maximum_turn = 0;
        if ((item->ai_bits & AI_GUARD) != 0) {
            Creature_AIGuard(creature);
            if ((Random_GetControl() & 0xF) == 0) {
                item->goal_anim_state = (Random_GetControl() & 1) != 0
                    ? M_STATE_SCRATCH
                    : M_STATE_EAT;
            }
        } else if ((item->ai_bits & AI_PATROL_1) != 0) {
            item->goal_anim_state = M_STATE_WALK;
        } else if (creature->mood == MOOD_ESCAPE) {
            item->goal_anim_state = M_STATE_STAND;
        } else if (creature->mood == MOOD_BORED) {
            if (item->required_anim_state != M_STATE_EMPTY) {
                item->goal_anim_state = item->required_anim_state;
            } else if ((Random_GetControl() & 3) == 0) {
                item->goal_anim_state = M_STATE_WALK;
            } else if ((Random_GetControl() & 3) != 0) {
                item->goal_anim_state = (Random_GetControl() & 1) != 0
                    ? M_STATE_SCRATCH
                    : M_STATE_EAT;
            }
        } else if (
            (item->ai_bits & AI_FOLLOW) != 0
            && (creature->reached_goal || dist > M_FOLLOW_RANGE)) {
            if (item->required_anim_state != M_STATE_EMPTY) {
                item->goal_anim_state = item->required_anim_state;
            } else if ((Random_GetControl() & 1) != 0) {
                item->goal_anim_state = M_STATE_STAND;
            } else {
                item->goal_anim_state = (Random_GetControl() & 1) != 0
                    ? M_STATE_SCRATCH
                    : M_STATE_EAT;
            }
        } else {
            item->goal_anim_state = M_STATE_STAND;
        }
        break;

    case M_STATE_STAND: {
        creature->flags = 0;
        creature->maximum_turn = 0;
        ITEM *const target = creature->enemy;
        if ((item->ai_bits & AI_GUARD) != 0) {
            Creature_AIGuard(creature);
            if ((Random_GetControl() & 0xF) == 0) {
                item->goal_anim_state = (Random_GetControl() & 1) != 0
                    ? M_STATE_ANGRY
                    : M_STATE_SIT;
            }
        } else if ((item->ai_bits & AI_PATROL_1) != 0) {
            item->goal_anim_state = M_STATE_WALK;
        } else if (creature->mood == MOOD_ESCAPE) {
            item->goal_anim_state = lara->target != item && info.ahead
                ? M_STATE_STAND
                : M_STATE_RUN;
        } else if (creature->mood == MOOD_BORED) {
            if (item->required_anim_state != M_STATE_EMPTY) {
                item->goal_anim_state = item->required_anim_state;
            } else if ((Random_GetControl() & 3) == 0) {
                item->goal_anim_state = M_STATE_WALK;
            } else if ((Random_GetControl() & 1) != 0) {
                item->goal_anim_state = (Random_GetControl() & 1) != 0
                    ? M_STATE_ANGRY
                    : M_STATE_ROLL;
            }
        } else if (
            (item->ai_bits & AI_FOLLOW) != 0
            && (creature->reached_goal || dist > M_FOLLOW_RANGE)) {
            if (item->required_anim_state != M_STATE_EMPTY) {
                item->goal_anim_state = item->required_anim_state;
            } else if ((Random_GetControl() & 1) != 0) {
                item->goal_anim_state = M_STATE_SIT;
            } else if ((Random_GetControl() & 1) != 0) {
                item->goal_anim_state = M_STATE_ANGRY;
            } else {
                item->goal_anim_state = M_STATE_ROLL;
            }
        } else if (info.bite && info.distance < M_ATTACK_RANGE) {
            item->goal_anim_state = lara_item->pos.y < item->pos.y
                ? M_STATE_ATTACK_HIGH
                : M_STATE_ATTACK_LOW;
        } else if (info.bite && info.distance < M_NEAR_RANGE) {
            item->goal_anim_state = M_STATE_ATTACK_JUMP;
        } else if (
            info.distance < M_NEAR_RANGE && target != lara_item
            && target != nullptr && target->object_id != O_AI_PATROL_1
            && target->object_id != O_AI_PATROL_2
            && ABS(item->pos.y - target->pos.y) < STEP_L) {
            item->pos = target->pos;
            Item_SwitchToAnim(item, M_ANIM_SCENE, 0);
            item->current_anim_state = M_STATE_SCENE;
            item->goal_anim_state = M_STATE_SCENE;
            M_TestTriggers(item->pos, item->room_num);
        } else if (info.bite && info.distance < M_ROLL_RANGE) {
            item->goal_anim_state = M_STATE_ROLL;
        } else {
            item->goal_anim_state = M_STATE_RUN;
        }
        break;
    }

    case M_STATE_WALK:
        creature->maximum_turn = M_WALK_TURN;
        if ((item->ai_bits & AI_PATROL_1) != 0) {
            item->goal_anim_state = M_STATE_WALK;
        } else if (creature->mood == MOOD_ESCAPE) {
            item->goal_anim_state = M_STATE_RUN;
        } else if (creature->mood == MOOD_BORED) {
            if (Random_GetControl() < M_WAIT_CHANCE) {
                item->goal_anim_state = M_STATE_SIT;
            }
        } else {
            item->goal_anim_state = M_STATE_STAND;
        }
        break;

    case M_STATE_RUN:
        creature->maximum_turn = M_RUN_TURN;
        *tilt = *angle / 2;
        if ((item->ai_bits & AI_GUARD) != 0) {
            item->goal_anim_state = M_STATE_STAND;
        } else if (creature->mood == MOOD_ESCAPE) {
            if (lara->target != item && info.ahead) {
                item->goal_anim_state = M_STATE_STAND;
            }
        } else if (
            (item->ai_bits & AI_FOLLOW) != 0
            && (creature->reached_goal || dist > M_FAR_RANGE)) {
            item->goal_anim_state = M_STATE_STAND;
        } else if (creature->mood == MOOD_BORED) {
            item->goal_anim_state = M_STATE_ROLL;
        } else if (info.distance < M_NEAR_RANGE) {
            item->goal_anim_state = M_STATE_STAND;
        } else if (info.bite && info.distance < M_ROLL_RANGE) {
            item->goal_anim_state = M_STATE_ROLL;
        }
        break;

    case M_STATE_ATTACK_LOW:
    case M_STATE_ATTACK_HIGH:
    case M_STATE_ATTACK_JUMP:
        if (info.ahead) {
            *head = info.angle;
        }
        creature->maximum_turn = 0;
        M_Turn(item, info.angle);
        if (creature->flags == 0 && (item->touch_bits & M_BITE_TOUCH) != 0) {
            Lara_TakeDamage(p->damage, true);
            Creature_EffectEx(item, &m_Bite, 10, -1, Spawn_Blood);
            creature->flags = 1;
        }
        break;

    case M_STATE_SCENE:
        if (Item_TestFrameEqual(item, M_F_SCENE_TRIGGER)) {
            M_TestTriggers(
                (XYZ_32) {
                    .x = item->pos.x,
                    .y = item->pos.y,
                    .z = item->pos.z + WALL_L,
                },
                item->room_num);
            p->is_scene_done = true;
        }
        break;
    }
}

static void M_Control(const int16_t item_num)
{
    if (!Creature_Activate(item_num)) {
        return;
    }

    ITEM *const item = Item_Get(item_num);
    M_PRIV *const p = item->priv;
    if (!p->are_switches_locked) {
        M_SetSwitchesLocked(item, true);
    }

    int16_t angle = 0;
    int16_t tilt = 0;
    int16_t head = 0;
    if (item->hit_points <= 0 && !M_IsInScene(item)) {
        M_ControlDead(item_num, item);
        if (!item->is_simulated) {
            return;
        }
    } else {
        M_ControlAlive(item_num, item, &angle, &tilt, &head);
    }

    Creature_Tilt(item, tilt);
    Creature_Joint(item, 0, head);
    Creature_Animate(item_num, angle, 0);
}

static ITEM_HIT_EFFECT M_GetHitEffect(const ITEM *const item)
{
    return M_IsInScene(item) ? ITEM_HIT_NONE : ITEM_HIT_BLOOD;
}

static bool M_IsTargetable(const ITEM *const item)
{
    return !M_IsInScene(item) && item->hit_points > 0 && Item_IsInPlay(item);
}

static bool M_CanTakeDamage(const ITEM *const item)
{
    return !M_IsInScene(item) && item->hit_points > 0;
}

static bool M_CanBeProjectileTarget(const ITEM *const item)
{
    return !M_IsInScene(item) && item->hit_points > 0 && item->is_collidable;
}

static bool M_CanBeExploded(const ITEM *const item)
{
    return false;
}

static void M_Setup(OBJECT *const obj)
{
    if (!obj->loaded) {
        return;
    }

    obj->initialise_func = M_Initialise;
    obj->control_func = M_Control;
    obj->collision_func = Creature_Collision;
    obj->get_hit_effect_func = M_GetHitEffect;
    obj->is_targetable_func = M_IsTargetable;
    obj->can_take_damage_func = M_CanTakeDamage;
    obj->can_be_projectile_target_func = M_CanBeProjectileTarget;
    obj->can_be_exploded_func = M_CanBeExploded;

    obj->shadow_size = UNIT_SHADOW / 2;
    obj->radius = M_RADIUS;
    obj->pivot_length = M_PIVOT;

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
        OBJECT_PROPERTY(M_PRIV, damage, M_DAMAGE, "Damage dealt by the bite."));
}

static void M_SetupVariant(OBJECT *const obj)
{
    if (obj->loaded) {
        obj->anim_idx = Object_Get(O_BABOON_NORMAL)->anim_idx;
    }
    M_Setup(obj);
}

REGISTER_OBJECT(O_BABOON_NORMAL, M_Setup)
REGISTER_OBJECT(O_BABOON_INVISIBLE, M_SetupVariant)
REGISTER_OBJECT(O_BABOON_SILENT, M_SetupVariant)
