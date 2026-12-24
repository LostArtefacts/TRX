#include <trx/game/objects/projectiles/enemy_missile.h>

#include <trx/core/math/func.h>
#include <trx/core/math/geom.h>
#include <trx/core/utils.h>
#include <trx/debug.h>
#include <trx/game/effects.h>
#include <trx/game/fx/debris.h>
#include <trx/game/fx/shockwave.h>
#include <trx/game/lara.h>
#include <trx/game/objects.h>
#include <trx/game/output.h>
#include <trx/game/random.h>
#include <trx/game/rooms.h>
#include <trx/game/sparks.h>

// clang-format off
#define M_HIT_RANGE      200
#define M_AIM_HEIGHT     256
#define M_SHATTER_FACES  (-32)
#define M_RANGE_SECTORS  16
#define M_SPRAY_SPREAD   1024
// clang-format on

typedef struct M_PROFILE {
    // Object that holds the missile model, and the mesh to draw from it.
    OBJECT_ID mesh_object_id;
    int32_t mesh;
    int16_t max_speed;
    int16_t max_turn;
    int16_t acceleration;
    // Ticks of straight flight before yaw homing starts, as a base plus a step
    // for each unit of delay passed to EnemyMissile_TriggerDelayed.
    int16_t straight_ticks;
    int16_t straight_ticks_step;
    // Shift applied to the speed to get the roll added each tick.
    int32_t roll_shift;
    // Leaves a flame on every other tick instead of on every tick.
    bool is_flame_throttled;
    void (*trigger_flame)(
        const struct M_PROFILE *profile, int16_t effect_num, XYZ_32 vel);
    void (*set_flame_colors)(SPARK *spark);
    // Bursts into explosion sparks and two more rings above and below the
    // first one, instead of shattering the mesh.
    bool is_explosive;
    FX_SHOCKWAVE_SETUP side_shockwave;
    // Sets Lara on fire where the missile hits her.
    bool burns_lara;
    // Shockwave where the missile hits a wall or a ceiling. Its position is
    // ignored.
    FX_SHOCKWAVE_SETUP wall_shockwave;
    // Shockwave where the missile hits Lara. Its position is ignored.
    FX_SHOCKWAVE_SETUP hit_shockwave;
} M_PROFILE;

typedef struct {
    OBJECT_ID object_id;
    M_PROFILE profile;
} M_ENTRY;

static void M_SetHarpyFlameColors(SPARK *const spark)
{
    spark->src_color.r = 0;
    spark->src_color.g = (Random_GetControl() & 0x7F) + 32;
    spark->src_color.b = spark->src_color.g + 64;
    spark->dst_color.r = (Random_GetControl() & 0x7F) + 32;
    spark->dst_color.g = spark->dst_color.r;
    spark->dst_color.b = 0;
}

static void M_SetDemigodFlameColors(SPARK *const spark)
{
    spark->src_color.r = 0;
    spark->src_color.b = (Random_GetControl() & 0x7F) + 32;
    spark->src_color.g = spark->src_color.b + 64;
    spark->dst_color.r = 0;
    spark->dst_color.g = (Random_GetControl() & 0x7F) + 32;
    spark->dst_color.b = spark->dst_color.g + 64;
}

static void M_TriggerFlame(
    const M_PROFILE *profile, int16_t effect_num, XYZ_32 vel);
static void M_TriggerDragonFlame(
    const M_PROFILE *profile, int16_t effect_num, XYZ_32 vel);

static const M_ENTRY m_Entries[] = {
    {
        .object_id = O_HARPY_MISSILE,
        .profile = {
            .mesh_object_id = O_BUBBLE_EMITTER,
            .mesh = 2,
            .max_speed = 192,
            .max_turn = 768,
            .acceleration = 3,
            .straight_ticks = 0,
            .straight_ticks_step = 0,
            .roll_shift = 4,
            .is_flame_throttled = false,
            .trigger_flame = M_TriggerFlame,
            .set_flame_colors = M_SetHarpyFlameColors,
            .is_explosive = false,
            .burns_lara = false,
            .wall_shockwave = {
                .inner_radius = 0x20,
                .outer_radius = 0xA0,
                .speed = 64,
                .color = { .r = 0x00, .g = 0x80, .b = 0x80 },
                .life = 0x10,
                .flags = FX_SHOCKWAVE_F_NONE,
            },
            .hit_shockwave = {
                .inner_radius = 0x20,
                .outer_radius = 0xA0,
                .speed = 64,
                .color = { .r = 0x00, .g = 0x80, .b = 0x80 },
                .life = 0x10,
                .flags = FX_SHOCKWAVE_F_HURT_LESS,
            },
        },
    },
    {
        .object_id = O_DEMIGOD_MISSILE,
        .profile = {
            .mesh_object_id = O_BUBBLE_EMITTER,
            .mesh = 3,
            .max_speed = 192,
            .max_turn = 768,
            .acceleration = 3,
            .straight_ticks = 0,
            .straight_ticks_step = 0,
            .roll_shift = 4,
            .is_flame_throttled = true,
            .trigger_flame = M_TriggerFlame,
            .set_flame_colors = M_SetDemigodFlameColors,
            .is_explosive = false,
            .burns_lara = false,
            .wall_shockwave = {
                .inner_radius = 0x20,
                .outer_radius = 0xA0,
                .speed = 64,
                .color = { .r = 0x80, .g = 0x40, .b = 0x00 },
                .life = 0x10,
                .flags = FX_SHOCKWAVE_F_NONE,
            },
            .hit_shockwave = {
                .inner_radius = 0x20,
                .outer_radius = 0xA0,
                .speed = 64,
                .color = { .r = 0x80, .g = 0x40, .b = 0x00 },
                .life = 0x10,
                .flags = FX_SHOCKWAVE_F_HURT,
            },
        },
    },
    {
        .object_id = O_CAIRO_DRAGON_MISSILE,
        .profile = {
            .mesh_object_id = O_BUBBLE_EMITTER,
            .mesh = 5,
            .max_speed = 192,
            .max_turn = 256,
            .acceleration = 1,
            .straight_ticks = 15,
            .straight_ticks_step = 16,
            .roll_shift = 5,
            .is_flame_throttled = true,
            .trigger_flame = M_TriggerDragonFlame,
            .is_explosive = true,
            .side_shockwave = {
                .inner_radius = 0x30,
                .outer_radius = 0xF0,
                .speed = 48,
                .color = { .r = 0x00, .g = 0x70, .b = 0x80 },
                .life = 0x10,
            },
            .burns_lara = true,
            .wall_shockwave = {
                .inner_radius = 0x30,
                .outer_radius = 0xF0,
                .speed = 64,
                .color = { .r = 0x00, .g = 0x60, .b = 0x80 },
                .life = 0x18,
                .flags = FX_SHOCKWAVE_F_HURT_LESS,
            },
            .hit_shockwave = {
                .inner_radius = 0x30,
                .outer_radius = 0xF0,
                .speed = 64,
                .color = { .r = 0x00, .g = 0x60, .b = 0x80 },
                .life = 0x18,
                .flags = FX_SHOCKWAVE_F_NONE,
            },
        },
    },
};

static const M_PROFILE *M_GetProfile(const OBJECT_ID object_id)
{
    for (size_t i = 0; i < ARRAY_SIZE(m_Entries); i++) {
        if (m_Entries[i].object_id == object_id) {
            return &m_Entries[i].profile;
        }
    }
    ASSERT_FAIL();
    return nullptr;
}

static void M_TriggerFlame(
    const M_PROFILE *const profile, const int16_t effect_num, const XYZ_32 vel)
{
    const EFFECT *const effect = Effect_Get(effect_num);
    if (!Sparks_IsPosInRange(effect->pos, M_RANGE_SECTORS)) {
        return;
    }

    SPARK *const spark =
        Sparks_InitialiseSpriteSpark(SPARK_TYPE_EXPLOSION, SPARK_CONTEXT_FIRE);
    if (spark == nullptr) {
        return;
    }

    profile->set_flame_colors(spark);
    spark->col_fade_speed = (Random_GetControl() & 3) + 4;
    spark->fade_to_black = 8;
    spark->life = (Random_GetControl() & 3) + 16;
    spark->s_life = spark->life;
    spark->draw_type = DRAW_BLEND_ADD;
    spark->extras = 0;
    spark->dynamic = -1;
    spark->pos.x = (Random_GetControl() & 0xF) - 8;
    spark->pos.y = 0;
    spark->pos.z = (Random_GetControl() & 0xF) - 8;
    spark->vel.x = (int16_t)vel.x;
    spark->vel.y = (int16_t)vel.y;
    spark->vel.z = (int16_t)vel.z;
    spark->friction = 68;
    spark->flags = SPARK_F_ALT_SPRITE | SPARK_F_FX | SPARK_F_ROTATE
        | SPARK_F_SPRITE | SPARK_F_SCALE;
    spark->rot_angle = Random_GetControl() & 0xFFF;
    if ((Random_GetControl() & 1) != 0) {
        spark->rot_add = -32 - (Random_GetControl() & 0x1F);
    } else {
        spark->rot_add = (Random_GetControl() & 0x1F) + 32;
    }
    spark->gravity = 0;
    spark->max_y_vel = 0;
    spark->effect_num = effect_num;
    spark->scalar = 2;

    const uint8_t size = (Random_GetControl() & 7) + 64;
    spark->size.width = size;
    spark->src_size.width = size;
    spark->size.height = size;
    spark->src_size.height = size;
    spark->dst_size.width = size >> 5;
    spark->dst_size.height = size >> 5;
    Sparks_FinishSetup(spark);
}

static void M_TriggerDragonFlame(
    const M_PROFILE *const profile, const int16_t effect_num, const XYZ_32 vel)
{
    const EFFECT *const effect = Effect_Get(effect_num);
    if (!Sparks_IsPosInRange(effect->pos, M_RANGE_SECTORS)) {
        return;
    }

    SPARK *const spark =
        Sparks_InitialiseSpriteSpark(SPARK_TYPE_EXPLOSION, SPARK_CONTEXT_FIRE);
    if (spark == nullptr) {
        return;
    }

    spark->src_color.r = (Random_GetControl() & 0x3F) + 128;
    spark->src_color.g = spark->src_color.r >> 1;
    spark->src_color.b = 0;
    spark->dst_color.r = (Random_GetControl() & 0x3F) + 128;
    spark->dst_color.g = spark->dst_color.r >> 1;
    spark->dst_color.b = 0;
    spark->col_fade_speed = (Random_GetControl() & 3) + 8;
    spark->fade_to_black = 8;
    spark->life = (Random_GetControl() & 7) + 32;
    spark->s_life = spark->life;
    spark->draw_type = DRAW_BLEND_ADD;
    spark->extras = 0;
    spark->dynamic = -1;
    spark->pos.x = (Random_GetControl() & 0xF) - 8 + effect->pos.x;
    spark->pos.y = effect->pos.y;
    spark->pos.z = (Random_GetControl() & 0xF) - 8 + effect->pos.z;
    spark->vel.x = (int16_t)vel.x;
    spark->vel.y = (int16_t)vel.y;
    spark->vel.z = (int16_t)vel.z;
    spark->friction = 34;
    spark->flags =
        SPARK_F_ALT_SPRITE | SPARK_F_ROTATE | SPARK_F_SPRITE | SPARK_F_SCALE;
    spark->rot_angle = Random_GetControl() & 0xFFF;
    if ((Random_GetControl() & 1) != 0) {
        spark->rot_add = -32 - (Random_GetControl() & 0x1F);
    } else {
        spark->rot_add = (Random_GetControl() & 0x1F) + 32;
    }
    spark->gravity = 0;
    spark->max_y_vel = 0;
    spark->effect_num = effect_num;
    spark->scalar = 2;

    const uint8_t size = (Random_GetControl() & 0xF) + 128;
    spark->size.width = size;
    spark->src_size.width = size;
    spark->size.height = size;
    spark->src_size.height = size;
    spark->dst_size.width = size >> 2;
    spark->dst_size.height = size >> 2;
    Sparks_FinishSetup(spark);
}

static void M_Shatter(const EFFECT *const effect)
{
    const SHATTER_ITEM shatter_item = {
        .mesh = Object_GetMesh(effect->frame_num),
        .pos = effect->pos,
        .yaw = effect->rot.y,
    };
    FX_Debris_ShatterItem(&shatter_item, M_SHATTER_FACES, effect->room_num, 0);
}

static void M_Burst(
    const EFFECT *const effect, const FX_SHOCKWAVE_SETUP *const shockwave)
{
    FX_SHOCKWAVE_SETUP setup = *shockwave;
    setup.pos = effect->pos;
    FX_Shockwave_Create(&setup);
}

static void M_Detonate(
    const M_PROFILE *const profile, const EFFECT *const effect,
    const XYZ_32 old_pos, const FX_SHOCKWAVE_SETUP *const shockwave)
{
    if (!profile->is_explosive) {
        M_Shatter(effect);
        M_Burst(effect, shockwave);
        return;
    }

    Sparks_TriggerExplosionSparks(old_pos, 3, -2, 0, effect->room_num);
    M_Burst(effect, shockwave);

    FX_SHOCKWAVE_SETUP setup = profile->side_shockwave;
    setup.flags = shockwave->flags;
    setup.pos = effect->pos;
    setup.pos.y -= STEP_L / 2;
    FX_Shockwave_Create(&setup);
    setup.pos.y += STEP_L;
    FX_Shockwave_Create(&setup);
}

static int32_t M_GetTurn(
    const int16_t target, const int16_t current, const int16_t wrap_target,
    const int32_t max_turn)
{
    int32_t turn = (uint16_t)target - (uint16_t)current;
    if (ABS(turn) > 0x8000) {
        turn = (uint16_t)current - (uint16_t)wrap_target;
    }
    turn >>= 3;
    CLAMP(turn, -max_turn, max_turn);
    return turn;
}

static void M_Control(const int16_t effect_num)
{
    EFFECT *const effect = Effect_Get(effect_num);
    const M_PROFILE *const profile = M_GetProfile(effect->object_id);
    ITEM *const lara_item = Lara_GetItem();

    int16_t angles[2];
    Math_GetVectorAngles(
        lara_item->pos.x - effect->pos.x,
        lara_item->pos.y - effect->pos.y - M_AIM_HEIGHT,
        lara_item->pos.z - effect->pos.z, angles);

    if (effect->counter != 0) {
        effect->counter--;
    }

    if (effect->speed < profile->max_speed) {
        effect->speed += profile->acceleration;
        if (effect->flag1 != ENEMY_MISSILE_SPRAY && effect->counter == 0) {
            effect->rot.y += M_GetTurn(
                angles[0], effect->rot.y, angles[0], profile->max_turn);
        }
        effect->rot.x +=
            M_GetTurn(angles[1], effect->rot.x, angles[1], profile->max_turn);
    }
    effect->rot.z += effect->speed << profile->roll_shift;

    const XYZ_32 old_pos = effect->pos;
    effect->pos = XYZ_32_Add(
        effect->pos,
        XYZ_32_FromYawPitch(effect->rot.y, effect->rot.x, effect->speed));

    int16_t room_num = effect->room_num;
    const SECTOR *const sector = Room_GetSector(effect->pos, &room_num);
    const int32_t h = Room_GetHeight(sector, effect->pos);
    const int32_t c = Room_GetCeiling(sector, effect->pos);

    if (effect->pos.y >= h || effect->pos.y <= c) {
        effect->pos = old_pos;
        M_Detonate(profile, effect, old_pos, &profile->wall_shockwave);
        Effect_Destroy(effect_num);
        return;
    }

    if (Lara_IsNearItem(&effect->pos, M_HIT_RANGE)) {
        lara_item->hit_status = true;
        M_Detonate(profile, effect, old_pos, &profile->hit_shockwave);
        if (profile->burns_lara) {
            Lara_CatchFire();
        }
        Effect_Destroy(effect_num);
        return;
    }

    if (room_num != effect->room_num) {
        Effect_UpdateRoom(effect_num, room_num);
    }

    if (!profile->is_flame_throttled
        || ((int32_t)Output_GetTimeInGame() & 1) != 0) {
        profile->trigger_flame(
            profile, effect_num,
            (XYZ_32) {
                .x = (old_pos.x - effect->pos.x) << 4,
                .y = (old_pos.y - effect->pos.y) << 4,
                .z = (old_pos.z - effect->pos.z) << 4,
            });
    }
}

static void M_Setup(OBJECT *const obj)
{
    obj->effect_control_func = M_Control;
    obj->loaded = true;
    obj->mesh_count = 0;
}

void EnemyMissile_TriggerDelayed(
    const OBJECT_ID object_id, const XYZ_32 pos, const int16_t yaw,
    const int16_t pitch, const int16_t room_num, const ENEMY_MISSILE_MODE mode,
    const int32_t delay)
{
    const M_PROFILE *const profile = M_GetProfile(object_id);
    const int16_t effect_num = Effect_Create(object_id, room_num);
    if (effect_num == NO_EFFECT) {
        return;
    }

    const OBJECT *const mesh_obj = Object_Get(profile->mesh_object_id);
    EFFECT *const effect = Effect_Get(effect_num);
    effect->pos = pos;
    effect->pos.y -= (Random_GetControl() & 0x3F) + 32;
    effect->rot.x = pitch;
    effect->rot.y = yaw;
    if (mode == ENEMY_MISSILE_SPRAY) {
        effect->rot.y += (Random_GetControl() & 0x7FF) - M_SPRAY_SPREAD;
    }
    effect->rot.z = 0;
    effect->speed = (Random_GetControl() & 0x1F) + 96;
    effect->flag1 = mode;
    effect->counter =
        profile->straight_ticks + delay * profile->straight_ticks_step;
    effect->frame_num = mesh_obj->mesh_idx + profile->mesh;
}

void EnemyMissile_Trigger(
    const OBJECT_ID object_id, const XYZ_32 pos, const int16_t yaw,
    const int16_t pitch, const int16_t room_num, const ENEMY_MISSILE_MODE mode)
{
    EnemyMissile_TriggerDelayed(object_id, pos, yaw, pitch, room_num, mode, 0);
}

REGISTER_OBJECT(O_HARPY_MISSILE, M_Setup)
REGISTER_OBJECT(O_DEMIGOD_MISSILE, M_Setup)
REGISTER_OBJECT(O_CAIRO_DRAGON_MISSILE, M_Setup)
