#include <trx/config.h>
#include <trx/core/json/util/read_io.h>
#include <trx/core/json/util/write_io.h>
#include <trx/core/math.h>
#include <trx/core/utils.h>
#include <trx/game/collision.h>
#include <trx/game/creature.h>
#include <trx/game/interpolation.h>
#include <trx/game/items.h>
#include <trx/game/lara.h>
#include <trx/game/objects.h>
#include <trx/game/objects/general/scales.h>
#include <trx/game/objects/property.h>
#include <trx/game/output.h>
#include <trx/game/output/flash.h>
#include <trx/game/output/lights.h>
#include <trx/game/random.h>
#include <trx/game/rooms.h>
#include <trx/game/rooms/utils.h>
#include <trx/game/sound.h>
#include <trx/game/sparks.h>
#include <trx/game/spawn.h>

// clang-format off
#define M_HIT_POINTS     80
#define M_RADIUS         (WALL_L / 3) // = 341
#define M_PIVOT          300
#define M_DAMAGE         80
#define M_BITE_DAMAGE    120
#define M_TURN_WALK      (DEG_1 * 5) // = 910
#define M_TURN_RUN       (DEG_1 * 8) // = 1456
#define M_ATTACK_TURN    (DEG_1 * 5) // = 910
#define M_ALERT_RANGE    SQUARE(WALL_L) // = 1048576
#define M_BITE_RANGE     SQUARE(WALL_L * 2 / 3) // = 465124
#define M_SWIPE_RANGE    SQUARE(WALL_L * 5 / 4) // = 1638400
#define M_WALK_RANGE     SQUARE(WALL_L * 5 / 2) // = 6553600
#define M_LEFT_TOUCH     0x3C000
#define M_RIGHT_TOUCH    0xF00000
#define M_BITE_TOUCH     0xC00
#define M_FLAME_TYPE     1
#define M_LIGHT_FALLOFF  13
#define M_FLASH_COLOR    ((RGB_888) { .r = 255, .g = 64, .b = 0 })
// clang-format on

typedef enum {
    // clang-format off
    M_ANIM_STAND      = 0,
    M_ANIM_BITE_AIM   = 3,
    M_ANIM_BITE       = 4,
    M_ANIM_SWIPE_AIM  = 7,
    M_ANIM_DEATH      = 10,
    // clang-format on
} M_ANIM;

typedef enum {
    // clang-format off
    M_STATE_EMPTY      = 0,
    M_STATE_STOP       = 1,
    M_STATE_WALK       = 2,
    M_STATE_RUN        = 3,
    M_STATE_CLAW_LEFT  = 4,
    M_STATE_BITE       = 5,
    M_STATE_CLAW_RIGHT = 6,
    M_STATE_DEATH      = 7,
    // clang-format on
} M_STATE;

typedef enum {
    // clang-format off
    M_HIT_LEFT  = 1 << 0,
    M_HIT_RIGHT = 1 << 1,
    // clang-format on
} M_HIT;

typedef struct {
    int32_t damage;
    int32_t bite_damage;
    XYZ_32 spawn_pos;
} M_PRIV;

static const BITE m_Bite = {
    .pos = { .x = 0, .y = 0, .z = 0 },
    .mesh_num = 11,
};

static const BITE m_LeftClaw = {
    .pos = { .x = 0, .y = 0, .z = 0 },
    .mesh_num = 16,
};

static const BITE m_RightClaw = {
    .pos = { .x = 0, .y = 0, .z = 0 },
    .mesh_num = 22,
};

static RESULT M_LoadPriv(ITEM *const item, JSON_READ_IO *const io)
{
    M_PRIV *const p = item->priv;
    MUST(JSON_READ_OPT(io, "spawn_pos", &p->spawn_pos));
    return OK;
}

static void M_SavePriv(const ITEM *const item, JSON_WRITE_IO *const io)
{
    const M_PRIV *const p = item->priv;
    JSONW_WRITE(io, "spawn_pos", p->spawn_pos);
}

static void M_Initialise(const int16_t item_num)
{
    Creature_Initialise(item_num);

    ITEM *const item = Item_Get(item_num);
    M_PRIV *const p = item->priv;
    item->include_in_kill_stats = false;
    Item_SwitchToAnim(item, M_ANIM_STAND, 0);
    item->current_anim_state = M_STATE_STOP;
    item->goal_anim_state = M_STATE_STOP;
    p->spawn_pos = (XYZ_32) {
        .x = ROUND_TO_SECTOR_MID(item->pos.x),
        .y = ROUND_TO_CLICK(item->pos.y),
        .z = ROUND_TO_SECTOR_MID(item->pos.z),
    };
}

static void M_Burn(const ITEM *const item)
{
    const int32_t time4 = (int32_t)Output_GetTimeInGame() * 4;
    if ((time4 & 7) == 0) {
        SPHERE spheres[34] = {};
        const int32_t count = Collide_GetSpheres(item, spheres, true);
        for (int32_t i = (time4 >> 3) & 1; i < count; i += 2) {
            Sparks_TriggerFireFlame(spheres[i].pos, -1, M_FLAME_TYPE);
        }
    }

    if (g_Config.visuals.enable_fire_lighting) {
        const uint8_t r = (Random_GetControl() & 0x3F) + 192;
        const uint8_t g = (Random_GetControl() & 0x1F) + 96;
        Output_AddDynamicLightRGB(
            item->pos, M_LIGHT_FALLOFF, (RGB_888) { r, g, 0 });
    }
    Sound_Effect(SFX_LOOP_FOR_SMALL_FIRES, &item->pos, SPM_NORMAL);
}

static void M_Revive(const int16_t item_num, ITEM *const item)
{
    const M_PRIV *const p = item->priv;

    Output_Flash_Trigger(M_FLASH_COLOR);
    item->pos = p->spawn_pos;
    int16_t room_num = NO_ROOM;
    Room_GetOutsideStatus(item->pos, nullptr, &room_num);
    if (room_num != NO_ROOM && room_num != item->room_num) {
        Item_UpdateRoom(item_num, room_num);
    }
    Interpolation_RememberItem(item);

    Item_SwitchToAnim(item, M_ANIM_STAND, 0);
    item->current_anim_state = M_STATE_STOP;
    item->goal_anim_state = M_STATE_STOP;
    item->hit_points = item->max_hit_points;
    item->after_death = 0;
    item->is_collidable = true;
    Item_SetVisible(item, true);
    Item_SetFinished(item, false);
}

static bool M_ControlDead(const int16_t item_num, ITEM *const item)
{
    if (item->current_anim_state != M_STATE_DEATH) {
        Item_SwitchToAnim(item, M_ANIM_DEATH, 0);
        item->current_anim_state = M_STATE_DEATH;
    } else if (Item_TestFrameEqual(item, -1)) {
        if (Scales_ResetTipped()) {
            M_Revive(item_num, item);
        } else {
            item->frame_num = Item_GetAnim(item)->frame_end - 1;
        }
        return false;
    }
    M_Burn(item);
    return true;
}

static void M_Turn(ITEM *const item, const int16_t angle)
{
    if (ABS(angle) < M_ATTACK_TURN) {
        item->rot.y += angle;
    } else if (angle < 0) {
        item->rot.y -= M_ATTACK_TURN;
    } else {
        item->rot.y += M_ATTACK_TURN;
    }
}

static bool M_CanStrike(
    const ITEM *const item, const CREATURE *const ammit,
    const int16_t min_frame, const uint32_t touch, const M_HIT hit)
{
    return Item_GetRelativeFrame(item) > min_frame && (ammit->flags & hit) == 0
        && (item->touch_bits & touch) != 0;
}

static void M_Strike(
    ITEM *const item, CREATURE *const ammit, const M_PRIV *const p,
    const M_HIT hit)
{
    Lara_TakeDamage(p->damage, true);
    Creature_EffectEx(
        item, hit == M_HIT_LEFT ? &m_LeftClaw : &m_RightClaw, 10, -1,
        Spawn_Blood);
    ammit->flags |= hit;
}

static void M_ControlAlive(
    const int16_t item_num, ITEM *const item, int16_t *const angle,
    int16_t *const head)
{
    CREATURE *const ammit = item->creature_data;
    const M_PRIV *const p = item->priv;
    ITEM *const lara_item = Lara_GetItem();
    const LARA_INFO *const lara = Lara_GetLaraInfo();

    if (item->ai_bits != 0) {
        Creature_GetAITarget(ammit);
    }

    AI_INFO info = {};
    Creature_AIInfo(item, &info);
    AI_INFO lara_info = {};
    if (ammit->enemy == lara_item) {
        lara_info.angle = info.angle;
        lara_info.distance = info.distance;
    } else {
        const int32_t dx = lara_item->pos.x - item->pos.x;
        const int32_t dz = lara_item->pos.z - item->pos.z;
        lara_info.angle = (int16_t)(Math_Atan(dz, dx) - item->rot.y);
        lara_info.distance = SQUARE(dx) + SQUARE(dz);
    }

    Creature_Mood(item, &info, true);
    *angle = Creature_Turn(item, ammit->maximum_turn);

    ITEM *const enemy = ammit->enemy;
    ammit->enemy = lara_item;
    if (lara_info.distance < M_ALERT_RANGE || item->hit_status
        || Creature_CanSeeEnemy(item, &lara_info)) {
        Creature_AlertAllGuards(item_num);
    }
    ammit->enemy = enemy;

    if (info.ahead) {
        *head = info.angle;
    }

    switch (item->current_anim_state) {
    case M_STATE_STOP:
        ammit->maximum_turn = 0;
        ammit->flags = 0;
        if ((item->ai_bits & AI_GUARD) != 0) {
            *head = Creature_AIGuard(ammit);
            item->goal_anim_state = M_STATE_STOP;
        } else if ((item->ai_bits & AI_PATROL_1) != 0) {
            item->goal_anim_state = M_STATE_WALK;
            *head = 0;
        } else if (ammit->mood == MOOD_BORED || ammit->mood == MOOD_ESCAPE) {
            if (lara->target != item && info.ahead) {
                item->goal_anim_state = M_STATE_STOP;
            } else {
                item->goal_anim_state = M_STATE_RUN;
            }
        } else if (info.bite && info.distance < M_BITE_RANGE) {
            item->goal_anim_state = M_STATE_CLAW_LEFT;
        } else if (ABS(info.angle) < DEG_45 && info.distance < M_SWIPE_RANGE) {
            item->goal_anim_state = (Random_GetControl() & 1) != 0
                ? M_STATE_BITE
                : M_STATE_CLAW_RIGHT;
        } else if (item->required_anim_state != M_STATE_EMPTY) {
            item->goal_anim_state = item->required_anim_state;
        } else if (info.ahead && info.distance < M_WALK_RANGE) {
            item->goal_anim_state = M_STATE_WALK;
        } else {
            item->goal_anim_state = M_STATE_RUN;
        }
        break;

    case M_STATE_WALK:
        ammit->maximum_turn = M_TURN_WALK;
        if ((item->ai_bits & AI_PATROL_1) != 0) {
            item->goal_anim_state = M_STATE_WALK;
            *head = 0;
        } else if (info.bite && info.distance < M_SWIPE_RANGE) {
            item->goal_anim_state = M_STATE_STOP;
        } else {
            item->goal_anim_state = M_STATE_RUN;
        }
        break;

    case M_STATE_RUN:
        ammit->maximum_turn = M_TURN_RUN;
        if ((item->ai_bits & AI_GUARD) != 0 || ammit->mood == MOOD_BORED
            || (ammit->mood == MOOD_ESCAPE && lara->target != item
                && info.ahead)
            || (info.bite && info.distance < M_SWIPE_RANGE)) {
            item->goal_anim_state = M_STATE_STOP;
        } else if (
            info.distance < M_WALK_RANGE && info.ahead
            && ABS(info.enemy_facing) > DEG_90) {
            item->goal_anim_state = M_STATE_WALK;
        }
        ammit->flags = 0;
        break;

    case M_STATE_CLAW_LEFT:
        ammit->maximum_turn = 0;
        M_Turn(item, info.angle);
        if (M_CanStrike(item, ammit, 7, M_LEFT_TOUCH, M_HIT_LEFT)) {
            M_Strike(item, ammit, p, M_HIT_LEFT);
        } else if (M_CanStrike(item, ammit, 32, M_RIGHT_TOUCH, M_HIT_RIGHT)) {
            M_Strike(item, ammit, p, M_HIT_RIGHT);
        }
        break;

    case M_STATE_CLAW_RIGHT:
        ammit->maximum_turn = 0;
        if (Item_GetRelativeAnim(item) == M_ANIM_SWIPE_AIM) {
            M_Turn(item, info.angle);
        } else if (M_CanStrike(item, ammit, 21, M_LEFT_TOUCH, M_HIT_LEFT)) {
            M_Strike(item, ammit, p, M_HIT_LEFT);
        } else if (M_CanStrike(item, ammit, 14, M_RIGHT_TOUCH, M_HIT_RIGHT)) {
            M_Strike(item, ammit, p, M_HIT_RIGHT);
        }
        break;

    case M_STATE_BITE:
        ammit->maximum_turn = 0;
        if (Item_GetRelativeAnim(item) == M_ANIM_BITE_AIM) {
            M_Turn(item, info.angle);
        } else if (
            ammit->flags == 0 && Item_GetRelativeAnim(item) == M_ANIM_BITE
            && Item_GetRelativeFrame(item) > 11
            && (item->touch_bits & M_BITE_TOUCH) != 0) {
            Lara_TakeDamage(p->bite_damage, true);
            Creature_EffectEx(item, &m_Bite, 20, -1, Spawn_Blood);
            ammit->flags = 1;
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
    int16_t angle = 0;
    int16_t head = 0;
    if (item->hit_points <= 0) {
        if (!M_ControlDead(item_num, item)) {
            return;
        }
    } else {
        M_ControlAlive(item_num, item, &angle, &head);
    }

    Creature_Tilt(item, 0);
    Creature_Joint(item, 0, head);
    Room_TestTriggersEx(item, true);
    Creature_Animate(item_num, angle, 0);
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
    obj->collision_func = Creature_Collision;
    obj->control_func = M_Control;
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

    Object_GetBone(obj, 9)->rot.y = true;

    OBJECT_PROPERTIES(
        obj, ITEM_PROPERTY_MAX_HIT_POINTS(M_HIT_POINTS),
        OBJECT_PROPERTY(M_PRIV, damage, M_DAMAGE, "Damage dealt by a claw."),
        OBJECT_PROPERTY(
            M_PRIV, bite_damage, M_BITE_DAMAGE, "Damage dealt by the bite."));
}

REGISTER_OBJECT(O_AMMIT, M_Setup)
