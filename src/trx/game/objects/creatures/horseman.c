#include <trx/core/json/util/read_io.h>
#include <trx/core/json/util/write_io.h>
#include <trx/core/math/func.h>
#include <trx/core/math/geom.h>
#include <trx/core/utils.h>
#include <trx/game/collision.h>
#include <trx/game/creature.h>
#include <trx/game/fx/debris.h>
#include <trx/game/items.h>
#include <trx/game/lara.h>
#include <trx/game/objects.h>
#include <trx/game/objects/property.h>
#include <trx/game/pathing.h>
#include <trx/game/random.h>
#include <trx/game/rooms.h>
#include <trx/game/sound.h>
#include <trx/game/sparks.h>
#include <trx/game/spawn.h>
#include <trx/game/stats.h>

// clang-format off
#define M_HIT_POINTS          25
#define M_REMOUNT_HIT_POINTS  100
#define M_MOUNTED_MIN_HIT_POINTS 1
#define M_FOLLOW_UNSET           (-1)
#define M_RADIUS_ON_FOOT      170
#define M_RADIUS_MOUNTED      409
#define M_PIVOT               50
#define M_AXE_DAMAGE          250
#define M_SHIELD_DAMAGE       150
#define M_KICK_DAMAGE         100
#define M_HORSE_DAMAGE        150
#define M_SHOTGUN_DAMAGE      10
#define M_REVOLVER_DAMAGE     20
#define M_SLOPE_SPAN          341
#define M_SLOPE_BASE          682
#define M_SLOPE_STEP          256
#define M_AXE_TOUCH           0x60
#define M_SHIELD_TOUCH        0x400
#define M_FOOT_TOUCH          0x4000
#define M_HORSE_STRIKE_TOUCH  0x22000
#define M_HORSE_CHARGE_TOUCH  0xA2000
#define M_HORSE_LEFT_FOOT     0x2000
#define M_HORSE_RIGHT_FOOT    0x20000
#define M_HORSE_HEAD          0x80000
#define M_CHARGE_TOUCH        0x460
#define M_SHIELD_MESH         (1 << 10)
#define M_SHIELD_FRONT        0x3000
#define M_FAR_RANGE           SQUARE(WALL_L)
#define M_NEAR_RANGE          0x1C6E39
#define M_SIGHT_RANGE         SQUARE(WALL_L * 6)
#define M_CHASE_RANGE         SQUARE(WALL_L * 5)
#define M_CHARGE_RANGE        SQUARE(WALL_L * 4)
#define M_STRIKE_RANGE        SQUARE(WALL_L * 2)
#define M_ATTACK_RANGE        0x718E4
#define M_TURN_ON_FOOT        (DEG_1 * 3)
#define M_TURN_SLOW           (DEG_1 * 3 / 2)
#define M_AIM_CONE            (DEG_1 * 10)
#define M_AIM_CONE_WIDE       (DEG_1 * 20)
#define M_SHATTER_FACES       (-24)
#define M_SHATTER_MESH        10
// clang-format on

typedef enum {
    // clang-format off
    M_STATE_HORSE_IDLE   = 1,
    M_STATE_HORSE_TROT   = 2,
    M_STATE_HORSE_REAR   = 4,
    M_STATE_HORSE_CHARGE = 5,
    // clang-format on
} M_HORSE_STATE;

typedef enum {
    // clang-format off
    M_STATE_RIDING_IDLE   = 1,
    M_STATE_RIDING_TROT   = 2,
    M_STATE_RIDING_REAR   = 3,
    M_STATE_RIDING_KICK   = 4,
    M_STATE_MOUNTING      = 5,
    M_STATE_SWING_LEFT    = 6,
    M_STATE_KICK_RIGHT    = 7,
    M_STATE_DISMOUNTING   = 8,
    M_STATE_STAND         = 9,
    M_STATE_WALK          = 10,
    M_STATE_RUN           = 11,
    M_STATE_ATTACK_1      = 12,
    M_STATE_ATTACK_2      = 13,
    M_STATE_ATTACK_3      = 14,
    M_STATE_SHIELD        = 15,
    M_STATE_DEATH         = 16,
    M_STATE_RIDING_CHARGE = 17,
    // clang-format on
} M_STATE;

typedef enum {
    M_ANIM_INITIAL = 8,
    M_ANIM_DEATH = 21,
    M_ANIM_DISMOUNT = 3,
    M_ANIM_MOUNT = 14,
    M_ANIM_CHARGE_END = 29,
    M_ANIM_HORSE_KICK = 1,
    M_ANIM_HORSE_CHARGE = 10,
} M_ANIM;

typedef struct {
    int32_t axe_damage;
    int32_t shield_damage;
    int32_t kick_damage;
    int32_t horse_damage;
    int16_t horse_num;
    bool is_horse_resolved;
    bool is_mounted;
    bool horse_has_hit;
    bool is_excluded_from_kills;
    int8_t follow_count;
} M_PRIV;

static const BITE m_Axe = { .pos = {}, .mesh_num = 6 };
static const BITE m_LeftFoot = { .pos = {}, .mesh_num = 14 };
static const BITE m_Shield = { .pos = {}, .mesh_num = 10 };
static const BITE m_HorseLeftFoot = { .pos = {}, .mesh_num = 13 };
static const BITE m_HorseRightFoot = { .pos = {}, .mesh_num = 17 };
static const BITE m_HorseHead = { .pos = {}, .mesh_num = 19 };

static int32_t M_GetOCB(const ITEM *const item)
{
    TRX_VALUE value;
    if (!ObjectProperty_GetItemValue(item, "ocb", &value)) {
        return 0;
    }
    return value.as_int;
}

// A mounted horseman gets up again when its health runs out. The fall counts
// as a kill (see M_Dismount), so the death flag only covers his death on foot.
static void M_SetMounted(ITEM *const item, M_PRIV *const p, const bool mounted)
{
    p->is_mounted = mounted;
    item->include_in_kill_stats = !mounted && !p->is_excluded_from_kills;
}

static RESULT M_LoadPriv(ITEM *const item, JSON_READ_IO *const io)
{
    M_PRIV *const p = item->priv;
    MUST(JSON_READ_OPT(io, "horse_num", &p->horse_num));
    MUST(JSON_READ_OPT(io, "is_horse_resolved", &p->is_horse_resolved));
    MUST(JSON_READ_OPT(io, "is_mounted", &p->is_mounted));
    MUST(JSON_READ_OPT(io, "horse_has_hit", &p->horse_has_hit));
    MUST(JSON_READ_OPT(io, "follow_count", &p->follow_count));
    M_SetMounted(item, p, p->is_mounted);
    return OK;
}

static void M_SavePriv(const ITEM *const item, JSON_WRITE_IO *const io)
{
    const M_PRIV *const p = item->priv;
    JSONW_WRITE(io, "horse_num", p->horse_num);
    JSONW_WRITE(io, "is_horse_resolved", p->is_horse_resolved);
    JSONW_WRITE(io, "is_mounted", p->is_mounted);
    JSONW_WRITE(io, "horse_has_hit", p->horse_has_hit);
    JSONW_WRITE(io, "follow_count", p->follow_count);
}

static void M_Initialise(const int16_t item_num)
{
    Creature_Initialise(item_num);
    ITEM *const item = Item_Get(item_num);
    M_PRIV *const p = item->priv;
    p->horse_num = NO_ITEM;
    p->is_horse_resolved = false;
    p->follow_count = M_FOLLOW_UNSET;
    p->is_excluded_from_kills = !item->include_in_kill_stats;
    Item_SwitchToAnim(item, M_ANIM_INITIAL, 0);
    item->current_anim_state = M_STATE_STAND;
    item->goal_anim_state = M_STATE_STAND;
}

static bool M_GunHit(
    ITEM *const item, const GAME_VECTOR *const start,
    const GAME_VECTOR *const hit_pos, int32_t *const damage)
{
    *damage = 0;
    // Bullets provoke him; explosions only set the hit flag, as in the
    // original, and pass no start position.
    CREATURE *const horseman = item->creature_data;
    if (start != nullptr && horseman != nullptr) {
        horseman->hurt_by_lara = true;
    }
    return true;
}

static bool M_CanBeExploded(const ITEM *const item)
{
    return false;
}

static ITEM_HIT_EFFECT M_GetHitEffect(const ITEM *const item)
{
    return ITEM_HIT_RICOCHET;
}

static void M_TriggerRicochets(
    const XYZ_32 pos, const int16_t yaw, const int32_t count)
{
    for (int32_t pass = 0; pass < 2; pass++) {
        for (int32_t i = 0; i < count; i++) {
            const int32_t random = Random_GetControl();
            SPARK *const spark = pass == 0
                ? Sparks_InitialiseSpark(SPARK_CONTEXT_RICOCHET)
                : Sparks_InitialiseSpriteSpark(
                      SPARK_TYPE_RICOCHET, SPARK_CONTEXT_RICOCHET);
            if (spark == nullptr) {
                continue;
            }

            spark->src_color =
                (RGB_888) { .r = 0, .g = 128, .b = (random & 0xF) + 16 };
            spark->dst_color =
                (RGB_888) { .r = 0, .g = 96, .b = ((random >> 4) & 0x1F) + 48 };
            spark->col_fade_speed = 2;
            spark->fade_to_black = 4;
            spark->life = 9;
            spark->s_life = 9;
            spark->draw_type = DRAW_BLEND_ADD;
            spark->extras = 0;
            spark->dynamic = -1;
            spark->pos = pos;
            spark->vel.y = (random & 0xFFF) - 2048;
            spark->gravity = (random >> 7) & 0x1F;

            const int16_t angle = yaw + 16 * (((random >> 3) & 0x7FF) - 1024);
            spark->vel.z = Math_Cos(angle) >> 2;
            spark->vel.x = -Math_Sin(angle) >> 2;
            spark->friction = 34;
            spark->max_y_vel = 0;

            if (pass == 0) {
                spark->flags = SPARK_F_NONE;
            } else {
                spark->flags = SPARK_F_SCALE | SPARK_F_SPRITE | SPARK_F_ROTATE;
                spark->rot_angle = (int16_t)(random >> 3) & 0xFFF;
                if ((random & 1) != 0) {
                    spark->rot_add = 240 - (random & 0xF);
                } else {
                    spark->rot_add = (random & 0xF) + 16;
                }
                spark->scalar = 3;
                spark->src_size.width = ((random >> 5) & 0x7) + 4;
                spark->src_size.height = spark->src_size.width;
                spark->size = spark->src_size;
                spark->dst_size.width = spark->src_size.width >> 1;
                spark->dst_size.height = spark->dst_size.width;
            }
            Sparks_FinishSetup(spark);
        }
    }
}

static int16_t M_FindHorse(const ITEM *const item)
{
    const int32_t ocb = M_GetOCB(item);
    int16_t result = NO_ITEM;
    for (int32_t i = 0; i < Item_GetTotalCount(); i++) {
        const ITEM *const other = Item_Get(i);
        if (other->object_id == O_HORSE && M_GetOCB(other) == ocb) {
            result = i;
        }
    }
    return result;
}

static int16_t M_GetSlope(const ITEM *const horse)
{
    int16_t room_num = horse->room_num;
    const XYZ_32 front =
        XYZ_32_OffsetYaw(horse->pos, horse->rot.y, M_SLOPE_SPAN);
    const int32_t h1 = Room_GetHeight(Room_GetSector(front, &room_num), front);
    const XYZ_32 back =
        XYZ_32_OffsetYaw(horse->pos, horse->rot.y, -M_SLOPE_SPAN);
    const int32_t h2 = Room_GetHeight(Room_GetSector(back, &room_num), back);
    return (int16_t)Math_Atan(M_SLOPE_BASE, h2 - h1);
}

static void M_HitLara(const int32_t damage)
{
    Lara_TakeDamage(damage, true);
}

static void M_Dismount(ITEM *const item, M_PRIV *const p, ITEM *const horse)
{
    CREATURE *const horseman = item->creature_data;
    item->hit_points = M_REMOUNT_HIT_POINTS;
    TRX_VALUE max_hit_points = {};
    if (ObjectProperty_GetItemValue(item, "max_hit_points", &max_hit_points)) {
        max_hit_points.as_int = M_REMOUNT_HIT_POINTS;
        ObjectProperty_SetItemValueRaw(item, "max_hit_points", max_hit_points);
    }
    if (!p->is_excluded_from_kills) {
        Stats_AddKill();
    }
    item->ai_bits = 0;
    M_SetMounted(item, p, false);
    item->rot.x = 0;
    horseman->enemy = nullptr;
    Item_SwitchToAnim(item, M_ANIM_DISMOUNT, 0);
    item->current_anim_state = M_STATE_DISMOUNTING;
    horse->goal_anim_state = M_STATE_HORSE_IDLE;
}

static void M_TakeHit(
    ITEM *const item, M_PRIV *const p, const AI_INFO *const larainfo)
{
    const LARA_INFO *const lara = Lara_GetLaraInfo();
    item->hit_status = false;
    if (larainfo->angle >= M_SHIELD_FRONT || larainfo->angle <= -M_SHIELD_FRONT
        || larainfo->distance >= M_STRIKE_RANGE) {
        return;
    }

    const bool has_shield = (item->mesh_bits & M_SHIELD_MESH) != 0;
    if (item->current_anim_state != M_STATE_SHIELD
        && (larainfo->angle > 0 || (!p->is_mounted && !has_shield))) {
        int32_t damage = 1;
        bool report = false;
        if (lara->gun_type == LGT_SHOTGUN) {
            damage = M_SHOTGUN_DAMAGE;
            report = true;
        } else if (lara->gun_type == LGT_REVOLVER) {
            damage = M_REVOLVER_DAMAGE;
            report = true;
        }

        if (p->is_mounted) {
            damage = MIN(damage, item->hit_points - M_MOUNTED_MIN_HIT_POINTS);
        }
        Item_TakeDamage(
            item, damage, report ? IDF_NONE : IDF_NO_HIT_STATUS,
            Lara_GetItem());

        Sound_Effect(SFX_HORSEMAN_TAKE_HIT, &item->pos, SPM_NORMAL);
        Sound_Effect(SFX_HORSE_RICOCHETS, &item->pos, SPM_NORMAL);
        XYZ_32 pos = { .x = 0, .y = -128, .z = 80 };
        Collide_GetJointAbsPosition(item, &pos, 1);
        M_TriggerRicochets(pos, item->rot.y, 7);
    } else if (
        (item->current_anim_state == M_STATE_SHIELD || larainfo->angle > 0
         || !p->is_mounted)
        && (Random_GetControl() & 7) == 0) {
        if (item->current_anim_state == M_STATE_SHIELD) {
            item->goal_anim_state = M_STATE_STAND;
        }
        FX_Debris_ShatterItemMesh(
            item, M_SHATTER_MESH, M_SHATTER_FACES, 1, false);
    }

    if (!p->is_mounted && (item->mesh_bits & M_SHIELD_MESH) != 0) {
        item->required_anim_state = M_STATE_SHIELD;
    }
}

static void M_ToggleFollow(ITEM *const item, M_PRIV *const p)
{
    item->ai_bits = AI_FOLLOW;
    p->follow_count = p->follow_count == 1 ? 2 : 1;
}

static void M_TurnTo(ITEM *const item, const AI_INFO *const info)
{
    CREATURE *const horseman = item->creature_data;
    horseman->maximum_turn = 0;
    if (ABS(info->angle) < M_TURN_ON_FOOT) {
        item->rot.y += info->angle;
    } else if (info->angle < 0) {
        item->rot.y -= M_TURN_ON_FOOT;
    } else {
        item->rot.y += M_TURN_ON_FOOT;
    }
}

static void M_ControlAxe(ITEM *const item, M_PRIV *const p)
{
    CREATURE *const horseman = item->creature_data;
    if (horseman->flags == 0 && (item->touch_bits & M_AXE_TOUCH) != 0) {
        M_HitLara(p->axe_damage);
        Creature_EffectEx(item, &m_Axe, 10, item->rot.y, Spawn_Blood);
        horseman->flags = 1;
    }
    if (item->hit_status) {
        item->goal_anim_state = M_STATE_STAND;
    }
}

static void M_ControlKick(ITEM *const item, const M_PRIV *const p)
{
    CREATURE *const horseman = item->creature_data;
    if (horseman->flags == 0 && (item->touch_bits & M_FOOT_TOUCH) != 0) {
        M_HitLara(p->kick_damage);
        Creature_EffectEx(item, &m_LeftFoot, 3, item->rot.y, Spawn_Blood);
        horseman->flags = 1;
    }
}

static void M_ControlMounted(
    ITEM *const item, ITEM *const horse, M_PRIV *const p, const AI_INFO *info,
    const AI_INFO *larainfo)
{
    CREATURE *const horseman = item->creature_data;
    ITEM *const lara_item = Lara_GetItem();

    switch (item->current_anim_state) {
    case M_STATE_RIDING_REAR:
        horseman->maximum_turn = 0;
        horse->goal_anim_state = M_STATE_HORSE_IDLE;
        if (horseman->flags != 0) {
            M_ToggleFollow(item, p);
        }
        if (item->required_anim_state != 0) {
            item->goal_anim_state = M_STATE_RIDING_IDLE;
            horse->goal_anim_state = M_STATE_HORSE_TROT;
            p->horse_has_hit = false;
        } else if (
            !horseman->reached_goal
            && (p->horse_has_hit || info->distance >= M_FAR_RANGE || !info->bite
                || info->angle >= M_AIM_CONE || info->angle <= -M_AIM_CONE)) {
            item->goal_anim_state = M_STATE_RIDING_IDLE;
            horse->goal_anim_state = M_STATE_HORSE_TROT;
            p->horse_has_hit = false;
        } else {
            item->goal_anim_state = M_STATE_RIDING_KICK;
            if (horseman->reached_goal) {
                item->required_anim_state = M_STATE_RIDING_CHARGE;
            }
            p->horse_has_hit = false;
        }
        break;

    case M_STATE_RIDING_IDLE:
        horseman->maximum_turn = M_TURN_ON_FOOT;
        horse->goal_anim_state = M_STATE_HORSE_TROT;
        if (item->required_anim_state != 0) {
            item->goal_anim_state = M_STATE_RIDING_CHARGE;
            horse->goal_anim_state = M_STATE_HORSE_CHARGE;
        } else if (horseman->flags != 0 || horseman->reached_goal) {
            if (larainfo->distance <= M_CHARGE_RANGE
                && !horseman->reached_goal) {
                M_ToggleFollow(item, p);
            } else {
                horseman->flags = 0;
                horseman->enemy = lara_item;
                if (larainfo->angle > -0x2000 && larainfo->angle < 0x2000) {
                    item->goal_anim_state = M_STATE_RIDING_REAR;
                    horse->goal_anim_state = M_STATE_HORSE_IDLE;
                }
            }
        }
        if (info->distance < M_FAR_RANGE && info->bite
            && info->angle < M_AIM_CONE && info->angle > -M_AIM_CONE) {
            item->goal_anim_state = M_STATE_RIDING_REAR;
            if (item->required_anim_state == 0) {
                horse->goal_anim_state = M_STATE_HORSE_IDLE;
            }
        } else if (
            info->bite && info->angle < -M_AIM_CONE
            && (info->distance < M_FAR_RANGE
                || (info->distance < M_NEAR_RANGE
                    && info->angle > -M_AIM_CONE_WIDE))) {
            horseman->maximum_turn = 0;
            item->goal_anim_state = M_STATE_KICK_RIGHT;
        } else if (
            info->bite && info->angle > M_AIM_CONE
            && (info->distance < M_FAR_RANGE
                || (info->distance < M_NEAR_RANGE
                    && info->angle < M_AIM_CONE_WIDE))) {
            horseman->maximum_turn = 0;
            item->goal_anim_state = M_STATE_SWING_LEFT;
        }
        break;

    case M_STATE_RIDING_TROT:
        horseman->maximum_turn = M_TURN_SLOW;
        if (larainfo->distance > M_CHARGE_RANGE || horseman->reached_goal
            || horseman->enemy == lara_item) {
            horseman->reached_goal = false;
            horseman->flags = 0;
            item->goal_anim_state = M_STATE_RIDING_IDLE;
            horse->goal_anim_state = M_STATE_HORSE_TROT;
            horseman->enemy = lara_item;
        }
        break;

    case M_STATE_RIDING_KICK:
        horseman->maximum_turn = 0;
        if (Item_TestFrameEqual(item, 0)) {
            Item_SwitchToAnim(horse, M_ANIM_HORSE_KICK, 0);
            horse->current_anim_state = M_STATE_HORSE_REAR;
        }
        if (!p->horse_has_hit
            && (horse->touch_bits & M_HORSE_STRIKE_TOUCH) != 0) {
            M_HitLara(p->horse_damage);
            if ((horse->touch_bits & M_HORSE_LEFT_FOOT) != 0) {
                Creature_EffectEx(horse, &m_HorseLeftFoot, 10, -1, Spawn_Blood);
            } else {
                Creature_EffectEx(
                    horse, &m_HorseRightFoot, 10, -1, Spawn_Blood);
            }
            p->horse_has_hit = true;
        }
        break;

    case M_STATE_RIDING_CHARGE:
        horseman->reached_goal = false;
        horseman->maximum_turn = M_TURN_ON_FOOT;
        if (!p->horse_has_hit
            && (horse->touch_bits & M_HORSE_CHARGE_TOUCH) != 0) {
            M_HitLara(p->horse_damage);
            if ((horse->touch_bits & M_HORSE_LEFT_FOOT) != 0) {
                Creature_EffectEx(horse, &m_HorseLeftFoot, 10, -1, Spawn_Blood);
            }
            if ((horse->touch_bits & M_HORSE_RIGHT_FOOT) != 0) {
                Creature_EffectEx(
                    horse, &m_HorseRightFoot, 10, -1, Spawn_Blood);
            }
            if ((horse->touch_bits & M_HORSE_HEAD) != 0) {
                Creature_EffectEx(horse, &m_HorseHead, 10, -1, Spawn_Blood);
            }
            p->horse_has_hit = true;
        }
        if (horseman->flags == 0 && (item->touch_bits & M_CHARGE_TOUCH) != 0) {
            if ((item->touch_bits & M_AXE_TOUCH) != 0) {
                Creature_EffectEx(horse, &m_Axe, 20, -1, Spawn_Blood);
                M_HitLara(p->axe_damage);
            } else if ((item->touch_bits & M_SHIELD_TOUCH) != 0) {
                Creature_EffectEx(horse, &m_Shield, 10, -1, Spawn_Blood);
                M_HitLara(p->shield_damage);
            }
            horseman->flags = 1;
        }
        if (Item_TestAnimEqual(item, M_ANIM_CHARGE_END)
            && Item_TestFrameEqual(item, 0)) {
            Item_SwitchToAnim(horse, M_ANIM_HORSE_CHARGE, 0);
        }
        if (larainfo->distance <= M_CHARGE_RANGE && !horseman->reached_goal) {
            if (!info->ahead) {
                item->goal_anim_state = M_STATE_RIDING_REAR;
                horse->goal_anim_state = M_STATE_HORSE_IDLE;
            }
        } else {
            horseman->reached_goal = false;
            horseman->flags = 0;
            horseman->enemy = lara_item;
        }
        break;

    case M_STATE_SWING_LEFT:
        M_ControlAxe(item, p);
        break;

    case M_STATE_KICK_RIGHT:
        M_ControlKick(item, p);
        break;
    }
}

static void M_ControlOnFoot(
    ITEM *const item, ITEM *const horse, M_PRIV *const p, const AI_INFO *info,
    const AI_INFO *larainfo)
{
    CREATURE *const horseman = item->creature_data;

    switch (item->current_anim_state) {
    case M_STATE_STAND:
        horseman->maximum_turn = 0;
        horseman->flags = 0;
        if (item->ai_bits != 0 && p->follow_count == 0) {
            item->goal_anim_state = M_STATE_WALK;
        } else if (item->required_anim_state != 0) {
            item->goal_anim_state = item->required_anim_state;
        } else if (info->bite && info->distance < M_ATTACK_RANGE) {
            item->goal_anim_state = M_STATE_ATTACK_3;
        } else if (
            info->distance < M_SIGHT_RANGE && info->distance > M_ATTACK_RANGE) {
            item->goal_anim_state = M_STATE_WALK;
        }
        break;

    case M_STATE_WALK:
        horseman->maximum_turn = M_TURN_ON_FOOT;
        horseman->flags = 0;
        if (horseman->reached_goal && horse != nullptr) {
            M_SetMounted(item, p, true);
            item->ai_bits = 0;
            item->pos = horse->pos;
            item->rot = horse->rot;
            horseman->reached_goal = false;
            horseman->enemy = nullptr;
            Item_SwitchToAnim(item, M_ANIM_MOUNT, 0);
            item->current_anim_state = M_STATE_MOUNTING;
            horseman->maximum_turn = 0;
        } else if (item->hit_status) {
            item->goal_anim_state = M_STATE_STAND;
        } else if (info->bite && info->distance < M_ATTACK_RANGE) {
            if ((Random_GetControl() & 1) != 0) {
                item->goal_anim_state = M_STATE_ATTACK_1;
            } else if ((Random_GetControl() & 1) != 0) {
                item->goal_anim_state = M_STATE_ATTACK_2;
            } else {
                item->goal_anim_state = M_STATE_STAND;
            }
        } else if (
            info->distance < M_CHASE_RANGE && info->distance > M_NEAR_RANGE) {
            item->goal_anim_state = M_STATE_RUN;
        }
        break;

    case M_STATE_RUN:
        if (info->distance < M_NEAR_RANGE) {
            item->goal_anim_state = M_STATE_WALK;
        }
        break;

    case M_STATE_SHIELD:
        if (Lara_GetLaraInfo()->target != item
            || (info->bite && info->distance < M_ATTACK_RANGE)) {
            item->goal_anim_state = M_STATE_STAND;
        }
        break;

    case M_STATE_ATTACK_1:
    case M_STATE_ATTACK_2:
    case M_STATE_ATTACK_3:
        M_TurnTo(item, info);
        M_ControlAxe(item, p);
        break;

    case M_STATE_SWING_LEFT:
        M_ControlAxe(item, p);
        break;

    case M_STATE_KICK_RIGHT:
        M_ControlKick(item, p);
        break;
    }
}

static void M_Control(const int16_t item_num)
{
    if (!Creature_Activate(item_num)) {
        return;
    }

    ITEM *const item = Item_Get(item_num);
    ITEM *const lara_item = Lara_GetItem();
    M_PRIV *const p = item->priv;
    CREATURE *const horseman = item->creature_data;

    if (!p->is_horse_resolved) {
        p->horse_num = M_FindHorse(item);
        p->is_horse_resolved = true;
    }
    ITEM *const horse =
        p->horse_num != NO_ITEM ? Item_Get(p->horse_num) : nullptr;

    int16_t slope = 0;
    if (horse != nullptr) {
        slope = M_GetSlope(horse);
    }

    int16_t angle = 0;
    if (item->hit_points <= (p->is_mounted ? M_MOUNTED_MIN_HIT_POINTS : 0)) {
        if (!p->is_mounted) {
            item->hit_points = 0;
            if (item->current_anim_state != M_STATE_DEATH) {
                Item_SwitchToAnim(item, M_ANIM_DEATH, 0);
                item->current_anim_state = M_STATE_DEATH;
                item->goal_anim_state = M_STATE_DEATH;
                if (horse != nullptr) {
                    Item_StartFade(horse);
                }
            }
        } else if (horse != nullptr) {
            M_Dismount(item, p, horse);
        }
    } else {
        // The marker he is placed on names the follow marker he goes to first.
        if (p->follow_count == M_FOLLOW_UNSET) {
            p->follow_count = (int8_t)item->ai_ocb;
        }
        item->ai_ocb = p->follow_count;
        if (item->ai_bits != 0) {
            Creature_GetAITarget(horseman);
        } else if (horseman->hurt_by_lara) {
            horseman->enemy = lara_item;
        }

        AI_INFO info;
        Creature_AIInfo(item, &info);

        AI_INFO larainfo = info;
        if (horseman->enemy != lara_item) {
            const int32_t dz = horseman->enemy->pos.z - item->pos.z;
            const int32_t dx = horseman->enemy->pos.x - item->pos.x;
            larainfo.angle = (int16_t)(Math_Atan(dz, dx) - item->rot.y);
            larainfo.distance = SQUARE(dx) + SQUARE(dz);
        }

        if (item->hit_status) {
            M_TakeHit(item, p, &larainfo);
        }
        horseman->hurt_by_lara = false;

        Creature_Mood(item, &info, true);
        angle = Creature_Turn(item, horseman->maximum_turn);

        if (p->is_mounted && horse != nullptr) {
            M_ControlMounted(item, horse, p, &info, &larainfo);
        } else if (!p->is_mounted) {
            M_ControlOnFoot(item, horse, p, &info, &larainfo);
        }
    }

    if (horse != nullptr && p->is_mounted) {
        if (ABS(slope - item->rot.x) < M_SLOPE_STEP) {
            item->rot.x = slope;
        } else if (slope > item->rot.x) {
            item->rot.x += M_SLOPE_STEP;
        } else {
            item->rot.x -= M_SLOPE_STEP;
        }
        horse->pos = item->pos;
        horse->rot = item->rot;
        if (horse->room_num != item->room_num) {
            Item_UpdateRoom(p->horse_num, item->room_num);
        }
        Item_Animate(horse);
    }

    Object_Get(O_HORSEMAN)->radius =
        p->is_mounted ? M_RADIUS_MOUNTED : M_RADIUS_ON_FOOT;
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
    obj->get_hit_effect_func = M_GetHitEffect;
    obj->can_be_exploded_func = M_CanBeExploded;

    obj->shadow_size = UNIT_SHADOW / 2;
    obj->radius = M_RADIUS_ON_FOOT;
    obj->pivot_length = M_PIVOT;
    obj->lot_setup = (LOT_SETUP) {
        .step = STEP_L,
        .drop = -STEP_L * 2,
        .block_mask = BOX_BLOCKED,
        .zone = LOT_ZONE_BASIC,
    };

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
            M_PRIV, axe_damage, M_AXE_DAMAGE, "Damage dealt by the axe."),
        OBJECT_PROPERTY(
            M_PRIV, shield_damage, M_SHIELD_DAMAGE,
            "Damage dealt by the shield bash."),
        OBJECT_PROPERTY(
            M_PRIV, kick_damage, M_KICK_DAMAGE,
            "Damage dealt by the kick on foot."),
        OBJECT_PROPERTY(
            M_PRIV, horse_damage, M_HORSE_DAMAGE,
            "Damage dealt by the horse."));
}

REGISTER_OBJECT(O_HORSEMAN, M_Setup)
