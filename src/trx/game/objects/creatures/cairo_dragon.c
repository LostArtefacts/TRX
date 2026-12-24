#include <trx/core/json/util/read_io.h>
#include <trx/core/json/util/write_io.h>
#include <trx/core/math.h>
#include <trx/core/utils.h>
#include <trx/game/collision.h>
#include <trx/game/creature.h>
#include <trx/game/items.h>
#include <trx/game/lara.h>
#include <trx/game/objects.h>
#include <trx/game/objects/general/locust_emitter.h>
#include <trx/game/objects/projectiles/enemy_missile.h>
#include <trx/game/pathing.h>

// clang-format off
#define M_RADIUS          (WALL_L / 8) // = 128
#define M_HIT_POINTS      15
#define M_PIVOT           50
#define M_AIM_HEIGHT      768
#define M_IDLE_TICKS      600
#define M_ACTIVE          999
#define M_NEAR_RANGE      SQUARE(WALL_L * 5) // = 26214400
#define M_MID_RANGE       SQUARE(WALL_L * 15 / 2) // = 58982400
#define M_FAR_RANGE       SQUARE(WALL_L * 11) // = 126877696
#define M_MUZZLE_MESH     9
#define M_SPREAD          (DEG_45 / 4) // = 2048
#define M_LOCUST_FIRST    60
#define M_LOCUST_LAST     120
// clang-format on

typedef enum {
    // clang-format off
    M_ANIM_STOP = 0,
    // clang-format on
} M_ANIM;

typedef enum {
    // clang-format off
    M_STATE_EMPTY  = 0,
    M_STATE_STOP   = 1,
    M_STATE_IDLE   = 2,
    M_STATE_SPIT   = 3,
    M_STATE_LOCUST = 4,
    M_STATE_VOLLEY = 5,
    // clang-format on
} M_STATE;

typedef struct {
    int16_t phase;
} M_PRIV;

static const XYZ_32 m_MuzzleBack = { .x = 0, .y = -96, .z = 144 };
static const XYZ_32 m_MuzzleFront = { .x = 0, .y = -128, .z = 288 };

static void M_GetMuzzle(
    const ITEM *const item, XYZ_32 *const out_pos, XYZ_16 *const out_rot)
{
    XYZ_32 back = m_MuzzleBack;
    XYZ_32 front = m_MuzzleFront;
    Collide_GetJointAbsPosition(item, &back, M_MUZZLE_MESH);
    Collide_GetJointAbsPosition(item, &front, M_MUZZLE_MESH);
    int16_t angles[2];
    Math_GetVectorAngles(
        front.x - back.x, front.y - back.y, front.z - back.z, angles);
    *out_pos = front;
    *out_rot = (XYZ_16) { .x = angles[1], .y = angles[0] };
}

static void M_Initialise(const int16_t item_num)
{
    Creature_Initialise(item_num);
    ITEM *const item = Item_Get(item_num);
    Item_SwitchToAnim(item, M_ANIM_STOP, 0);
    item->current_anim_state = M_STATE_STOP;
    item->goal_anim_state = M_STATE_STOP;
}

static RESULT M_LoadPriv(ITEM *const item, JSON_READ_IO *const io)
{
    M_PRIV *const p = item->priv;
    MUST(JSON_READ_OPT(io, "phase", &p->phase));
    return OK;
}

static void M_SavePriv(const ITEM *const item, JSON_WRITE_IO *const io)
{
    const M_PRIV *const p = item->priv;
    JSONW_WRITE(io, "phase", p->phase);
}

static bool M_GunHit(
    ITEM *const item, const GAME_VECTOR *const start,
    const GAME_VECTOR *const hit_pos, int32_t *const damage)
{
    if (Lara_GetLaraInfo()->gun_type != LGT_GRENADE) {
        *damage = 0;
    }
    if (item->creature_data != nullptr) {
        item->creature_data->hurt_by_lara = true;
    }
    return true;
}

static ITEM_HIT_EFFECT M_GetHitEffect(const ITEM *const item)
{
    return ITEM_HIT_RICOCHET;
}

static void M_FireMissile(
    const ITEM *const item, const int16_t yaw_offset, const int32_t delay)
{
    XYZ_32 pos;
    XYZ_16 rot;
    M_GetMuzzle(item, &pos, &rot);
    rot.y += yaw_offset;
    EnemyMissile_TriggerDelayed(
        O_CAIRO_DRAGON_MISSILE, pos, rot.y, rot.x, item->room_num,
        ENEMY_MISSILE_AIMED, delay);
}

static void M_Think(
    ITEM *const item, int16_t *const angle, int16_t *const torso,
    int16_t *const neck)
{
    CREATURE *const dragon = item->creature_data;
    M_PRIV *const p = item->priv;

    if (item->ai_bits != 0) {
        Creature_GetAITarget(dragon);
    } else if (dragon->hurt_by_lara) {
        dragon->enemy = Lara_GetItem();
    }

    AI_INFO info = {};
    item->pos.y -= M_AIM_HEIGHT;
    Creature_AIInfo(item, &info);
    item->pos.y += M_AIM_HEIGHT;

    Creature_Mood(item, &info, true);
    dragon->maximum_turn = 0;
    *angle = Creature_Turn(item, 0);

    if (p->phase == M_ACTIVE) {
        *torso = info.angle;
        *neck = info.x_angle;
    }

    switch (item->current_anim_state) {
    case M_STATE_IDLE:
        if (p->phase < M_IDLE_TICKS) {
            item->goal_anim_state = M_STATE_LOCUST;
            p->phase++;
        } else {
            p->phase = M_ACTIVE;
            if (info.distance < M_NEAR_RANGE) {
                item->goal_anim_state = M_STATE_VOLLEY;
            } else if (info.distance < M_MID_RANGE) {
                item->goal_anim_state = M_STATE_SPIT;
            } else if (info.distance < M_FAR_RANGE) {
                item->goal_anim_state = M_STATE_LOCUST;
            }
        }
        break;

    case M_STATE_SPIT:
        if (Item_TestFrameEqual(item, 94)) {
            M_FireMissile(item, 0, 0);
        } else if (Item_TestFrameEqual(item, 95)) {
            M_FireMissile(item, -M_SPREAD, 1);
        } else if (Item_TestFrameEqual(item, 96)) {
            M_FireMissile(item, M_SPREAD, 1);
        }
        break;

    case M_STATE_VOLLEY:
        if (Item_TestFrameEqual(item, 60)) {
            M_FireMissile(item, 0, 0);
        } else if (
            Item_TestFrameEqual(item, 45) || Item_TestFrameEqual(item, 75)) {
            M_FireMissile(item, 0, 1);
        }
        break;

    case M_STATE_LOCUST:
        if (p->phase < M_IDLE_TICKS) {
            p->phase++;
        }
        if (p->phase == M_ACTIVE) {
            if (Item_TestFrameRange(item, M_LOCUST_FIRST, M_LOCUST_LAST)) {
                XYZ_32 pos;
                XYZ_16 rot;
                M_GetMuzzle(item, &pos, &rot);
                LocustEmitter_Spawn(pos, item->room_num, rot.y, rot.x);
            }
        }
        break;

    default:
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
    int16_t torso = 0;
    int16_t neck = 0;

    if (item->hit_points <= 0) {
        item->hit_points = 0;
    } else {
        M_Think(item, &angle, &torso, &neck);
    }

    Creature_Joint(item, 0, torso);
    Creature_Joint(item, 1, neck);
    Creature_Joint(item, 2, torso);
    Creature_Joint(item, 3, neck);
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

    obj->radius = M_RADIUS;
    obj->shadow_size = UNIT_SHADOW / 2;
    obj->pivot_length = M_PIVOT;

    obj->priv_size = sizeof(M_PRIV);
    obj->priv_load_func = M_LoadPriv;
    obj->priv_save_func = M_SavePriv;
    obj->intelligent = true;
    obj->save_flags = true;
    obj->save_anim = true;
    obj->save_hitpoints = true;
    obj->save_position = true;

    Object_GetBone(obj, 6)->rot.y = true;
    Object_GetBone(obj, 6)->rot.x = true;
    Object_GetBone(obj, 7)->rot.y = true;
    Object_GetBone(obj, 7)->rot.x = true;

    OBJECT_PROPERTIES(obj, ITEM_PROPERTY_MAX_HIT_POINTS(M_HIT_POINTS));
}

REGISTER_OBJECT(O_CAIRO_DRAGON, M_Setup)
