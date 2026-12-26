#include <trx/game/objects/vehicles/motorbike.h>

#include <trx/config.h>
#include <trx/core/json/util/read_io.h>
#include <trx/core/json/util/write_io.h>
#include <trx/game/camera.h>
#include <trx/game/gun.h>
#include <trx/game/input.h>
#include <trx/game/interpolation.h>
#include <trx/game/lara.h>
#include <trx/game/objects/vehicles/common.h>
#include <trx/game/output.h>
#include <trx/game/random.h>
#include <trx/game/rooms.h>
#include <trx/game/sound.h>
#include <trx/game/sparks.h>
#include <trx/game/spawn.h>

// clang-format off
#define M_BRAKE_ON_BITS   0x5F7
#define M_BRAKE_OFF_BITS  0x3F7
#define M_BEAM_BITS       ITEM_MESH(3)
#define M_BRAKE_GLOW      ((RGB_888) { 64, 0, 0 })
#define M_COLL_ROOMS      22
#define M_COLL_DISTANCE   (WALL_L * 2) // = 2048
#define M_MOUNT_DIST_SQ   170000
#define M_LENGTH          500
#define M_LEFT            (-350)
#define M_RIGHT           128
#define M_HIT_SPEED       10922
#define M_SKID_SPEED      21844
#define M_BOOST_SPEED     0x8000
#define M_MAX_SPEED       0xC000
#define M_MIN_SPEED       (-0x3000)
#define M_MIN_PITCH       (-0x8000)
#define M_MAX_PITCH       0xA000
#define M_MAX_TURN        (DEG_1 * 5) // = 910
#define M_LOW_TURN_RATE   (DEG_1 / 2) // = 91
#define M_HIGH_TURN_RATE  (DEG_1 * 3 / 2) // = 273
#define M_TURN_STEP       DEG_1 // = 182
#define M_MAX_LIGHT       127
#define M_CAM_ELEVATION   (DEG_1 * -30) // = -5460
// clang-format on

typedef struct {
    XYZ_32 fl_pos;
    XYZ_32 fr_pos;
    XYZ_32 bm_pos;
    int32_t fl_height;
    int32_t fr_height;
    int32_t bm_height;
} M_TILT_ARGS;

typedef enum {
    // clang-format off
    M_ANIM_FALL_BACK      = 6,
    M_ANIM_MOUNT          = 9,
    M_ANIM_HIT_BACK       = 11,
    M_ANIM_HIT_FRONT      = 12,
    M_ANIM_HIT_RIGHT      = 13,
    M_ANIM_HIT_LEFT       = 14,
    M_ANIM_STOP           = 18,
    M_ANIM_FALL           = 22,
    M_ANIM_MOUNT_BOOSTER  = 28,
    // clang-format on
} M_ANIM;

typedef enum {
    // clang-format off
    M_STATE_DRIVE         = 1,
    M_STATE_TURN_LEFT     = 2,
    M_STATE_REVERSE_START = 3,
    M_STATE_REVERSE       = 4,
    M_STATE_BRAKE         = 5,
    M_STATE_SKID          = 6,
    M_STATE_DEATH         = 7,
    M_STATE_FALL          = 8,
    M_STATE_MOUNT         = 9,
    M_STATE_DISMOUNT      = 10,
    M_STATE_HIT_BACK      = 11,
    M_STATE_HIT_FRONT     = 12,
    M_STATE_HIT_LEFT      = 13,
    M_STATE_HIT_RIGHT     = 14,
    M_STATE_STOP          = 15,
    M_STATE_LAND          = 17,
    M_STATE_SLIDE         = 18,
    M_STATE_DEATH_FLY     = 19,
    M_STATE_DEATH_WATER   = 20,
    M_STATE_TURN_RIGHT    = 22,
    // clang-format on
} M_STATE;

typedef struct {
    int16_t wheel_rots[3];
    int32_t velocity;
    int32_t pitch_1;
    int32_t pitch_2;
    int32_t turn_rate;
    int16_t move_angle;
    int16_t extra_rotation;
    int16_t rot_shift;
    int16_t light_intensity;
    int16_t flags;
    bool is_boosting;
} M_PRIV;

static const BITE m_Exhaust = {
    .pos = { .x = 56, .y = -144, .z = -M_LENGTH },
    .mesh_num = 0,
};

static const BITE m_BrakeLight = {
    .pos = { .x = 0, .y = -144, .z = -WALL_L },
    .mesh_num = 0,
};

static const BITE m_BeamStart = {
    .pos = { .x = 0, .y = -470, .z = 1836 },
    .mesh_num = 0,
};

static const BITE m_BeamEnd = {
    .pos = { .x = 0, .y = -470, .z = 20780 },
    .mesh_num = 0,
};

static bool m_DontExit = false;
static uint8_t m_ExhaustSmokeVel = 0;
static int16_t m_FallSpeed = 0;

static RESULT M_LoadPriv(ITEM *const item, JSON_READ_IO *const io)
{
    M_PRIV *const p = item->priv;
    MUST(JSON_READ_OPT(io, "velocity", &p->velocity));
    MUST(JSON_READ_OPT(io, "pitch_1", &p->pitch_1));
    MUST(JSON_READ_OPT(io, "pitch_2", &p->pitch_2));
    MUST(JSON_READ_OPT(io, "turn_rate", &p->turn_rate));
    MUST(JSON_READ_OPT(io, "move_angle", &p->move_angle));
    MUST(JSON_READ_OPT(io, "extra_rotation", &p->extra_rotation));
    MUST(JSON_READ_OPT(io, "rot_shift", &p->rot_shift));
    MUST(JSON_READ_OPT(io, "light_intensity", &p->light_intensity));
    MUST(JSON_READ_OPT(io, "flags", &p->flags));
    MUST(JSON_READ_OPT(io, "is_boosting", &p->is_boosting));
    return OK;
}

static void M_SavePriv(const ITEM *const item, JSON_WRITE_IO *const io)
{
    const M_PRIV *const p = item->priv;
    JSONW_WRITE(io, "velocity", p->velocity);
    JSONW_WRITE(io, "pitch_1", p->pitch_1);
    JSONW_WRITE(io, "pitch_2", p->pitch_2);
    JSONW_WRITE(io, "turn_rate", p->turn_rate);
    JSONW_WRITE(io, "move_angle", p->move_angle);
    JSONW_WRITE(io, "extra_rotation", p->extra_rotation);
    JSONW_WRITE(io, "rot_shift", p->rot_shift);
    JSONW_WRITE(io, "light_intensity", p->light_intensity);
    JSONW_WRITE(io, "flags", p->flags);
    JSONW_WRITE(io, "is_boosting", p->is_boosting);
}

static void M_UpdateMeshBits(ITEM *const item, const bool braking)
{
    const M_PRIV *const p = item->priv;
    item->mesh_bits = braking ? M_BRAKE_ON_BITS : M_BRAKE_OFF_BITS;
    if (p->light_intensity > 0) {
        item->mesh_bits |= M_BEAM_BITS;
    }
}

static void M_Initialise(const int16_t item_num)
{
    ITEM *const item = Item_Get(item_num);
    M_PRIV *const p = item->priv;
    p->move_angle = item->rot.y;
    item->mesh_bits = M_BRAKE_OFF_BITS;
    item->extra_rotations = p->wheel_rots;
}

static void M_TriggerBeam(const ITEM *const item)
{
    if (!Output_HasBeamLights()) {
        return;
    }

    const M_PRIV *const p = item->priv;
    XYZ_32 start = m_BeamStart.pos;
    XYZ_32 end = m_BeamEnd.pos;
    Collide_GetJointAbsPosition(item, &start, m_BeamStart.mesh_num);
    Collide_GetJointAbsPosition(item, &end, m_BeamEnd.mesh_num);

    const int32_t intensity =
        (p->light_intensity << 1) - (Random_GetControl() & 0xF);
    if (intensity > 0) {
        Output_AddBeamLight(start, end, intensity);
    }
}

static XZ_16 M_GetTilt(
    const ITEM *const item, const int32_t old_y, const M_TILT_ARGS *const args)
{
    XZ_16 tilt = {};
    const int32_t front_y = (args->fr_pos.y + args->fl_pos.y) >> 1;
    const int32_t front_height = (args->fl_height + args->fr_height) >> 1;

    if (args->bm_pos.y < args->bm_height) {
        if (front_y < front_height) {
            tilt.x = Math_Atan(125, old_y - item->pos.y);
        } else {
            tilt.x = Math_Atan(M_LENGTH, item->pos.y - front_y);
        }
    } else if (front_y >= front_height) {
        tilt.x = Math_Atan(M_LENGTH * 2, args->bm_height - front_y);
    } else {
        tilt.x = Math_Atan(M_LENGTH, args->bm_height - item->pos.y);
    }

    tilt.z = Math_Atan(-M_LEFT, front_y - args->fl_pos.y);
    return tilt;
}

static bool M_IsMountSide(const ITEM *const item, const ITEM *const lara_item)
{
    const XYZ_32 delta = XYZ_32_Subtract(item->pos, lara_item->pos);
    const int16_t angle = Math_Atan(delta.z, delta.x) - item->rot.y;
    if (angle > -8190 && angle < 24570) {
        return false;
    }

    const uint16_t lara_angle = lara_item->rot.y - item->rot.y;
    return lara_angle > 40950 && lara_angle < 57330;
}

static bool M_CanMount(const ITEM *const item, const ITEM *const lara_item)
{
    const XYZ_32 delta = XYZ_32_Subtract(item->pos, lara_item->pos);
    if (ABS(delta.y) > STEP_L
        || SQUARE(delta.x) + SQUARE(delta.z) > M_MOUNT_DIST_SQ) {
        return false;
    }

    int16_t room_num = item->room_num;
    const SECTOR *const sector = Room_GetSector(item->pos, &room_num);
    if (Room_GetHeight(sector, item->pos) < -MAX_HEIGHT) {
        return false;
    }

    return M_IsMountSide(item, lara_item);
}

static bool M_IsUsable(const int16_t item_num)
{
    return M_CanMount(Item_Get(item_num), Lara_GetItem());
}

static bool M_IsMountStart(const int16_t item_num)
{
    const ITEM *const lara_item = Lara_GetItem();
    const ITEM *const item = Item_Get(item_num);
    return lara_item->fall_speed == 0 && lara_item->room_num == item->room_num
        && ABS(lara_item->rot.y - item->rot.y) < DEG_1
        && XYZ_32_GetDistance(item->pos, lara_item->pos) < STEP_L / 2;
}

static void M_StartMounted(ITEM *const item, ITEM *const lara_item)
{
    item->floor = Item_GetHeight(item);

    XYZ_32 fl_pos = {};
    XYZ_32 fr_pos = {};
    XYZ_32 bm_pos = {};
    const int32_t fl_height =
        Vehicle_TestHeight(item, M_LENGTH, M_LEFT, &fl_pos);
    const int32_t fr_height =
        Vehicle_TestHeight(item, M_LENGTH, M_RIGHT, &fr_pos);
    const int32_t bm_height = Vehicle_TestHeight(item, -M_LENGTH, 0, &bm_pos);

    const XZ_16 tilt = M_GetTilt(
        item, item->pos.y,
        &(M_TILT_ARGS) {
            .fl_pos = fl_pos,
            .fr_pos = fr_pos,
            .bm_pos = bm_pos,
            .fl_height = fl_height,
            .fr_height = fr_height,
            .bm_height = bm_height,
        });
    item->rot.x = tilt.x;
    item->rot.z = tilt.z;
    lara_item->rot = item->rot;

    Lara_Hair_Initialise();
    Interpolation_RememberItem(item);
    Interpolation_RememberItem(lara_item);
    Camera_ResetPosition();
}

static void M_Collision(
    const int16_t item_num, ITEM *const lara_item, COLL_INFO *const coll)
{
    if (lara_item->hit_points <= 0 || Lara_Vehicle_IsMounted()) {
        return;
    }

    ITEM *const item = Item_Get(item_num);
    M_PRIV *const p = item->priv;
    if (p->light_intensity > 0) {
        p->light_intensity -= (p->light_intensity >> 3) + 1;
        M_UpdateMeshBits(item, false);
        M_TriggerBeam(item);
    }

    const bool is_start = M_IsMountStart(item_num);
    if (!is_start
        && (!Lara_Interact_CanControl(LARA_INTERACT_VEHICLE, item_num)
            || !M_CanMount(item, lara_item))) {
        Object_Collision(item_num, lara_item, coll);
        return;
    }

    LARA_INFO *const lara = Lara_GetLaraInfo();
    const bool is_booster_used = Lara_Interact_HasActiveTarget(item_num);

    Lara_Vehicle_SetIndex(item_num);
    item->hit_points = 1;

    if (Gun_IsFlareType(lara->gun_type)) {
        if (is_start) {
            Gun_Flare_Clear();
        } else {
            Gun_Flare_Dispose(false);
        }
        lara->gun_type = LGT_UNARMED;
        lara->request_gun_type = LGT_UNARMED;
    }
    lara->gun_status = LGS_HANDS_BUSY;

    if (is_start) {
        Lara_Vehicle_SwitchToAnim(M_ANIM_STOP, 0);
        lara_item->current_anim_state = M_STATE_STOP;
        lara_item->goal_anim_state = M_STATE_STOP;
        lara_item->gravity = false;
        M_StartMounted(item, lara_item);
    } else {
        if (is_booster_used) {
            lara->has_bike_booster = true;
            Lara_Vehicle_SwitchToAnim(M_ANIM_MOUNT_BOOSTER, 0);
        } else {
            Lara_Vehicle_SwitchToAnim(M_ANIM_MOUNT, 0);
        }
        lara_item->current_anim_state = M_STATE_MOUNT;
        lara_item->goal_anim_state = M_STATE_MOUNT;
        lara_item->pos = item->pos;
        lara_item->rot.y = item->rot.y;
    }

    lara->head_rot.y = 0;
    lara->head_rot.x = 0;
    lara->torso_rot.y = 0;
    lara->torso_rot.x = 0;
    lara->hit_direction = DIR_UNKNOWN;
    lara->interact_target.item_num = NO_ITEM;
    lara->interact_target.is_moving = false;
    Item_Animate(lara_item);
}

static bool M_CanDismount(const ITEM *const item)
{
    static const int32_t distances[] = { STEP_L * 2, STEP_L / 2 };
    static const int32_t max_shifts[] = { STEP_L + 16, STEP_L / 4 + 16 };
    for (int32_t i = 0; i < 2; i++) {
        const XYZ_32 pos =
            XYZ_32_OffsetYaw(item->pos, item->rot.y + DEG_90, distances[i]);
        int16_t room_num = item->room_num;
        const SECTOR *const sector = Room_GetSector(pos, &room_num);
        const int32_t height = Room_GetHeight(sector, pos);
        const HEIGHT_TYPE height_type = Room_GetHeightType();

        if (height_type == HT_BIG_SLOPE || height_type == HT_DIAGONAL
            || height == NO_HEIGHT
            || ABS(height - item->pos.y) > max_shifts[i]) {
            return false;
        }

        const int32_t ceiling = Room_GetCeiling(sector, pos);
        if (ceiling - item->pos.y > -LARA_HEIGHT
            || height - ceiling < LARA_HEIGHT) {
            return false;
        }
    }
    return true;
}

static int32_t M_DoDynamics(
    const int32_t height, int32_t fall_speed, int32_t *const y_pos)
{
    if (height > *y_pos) {
        *y_pos += fall_speed;
        if (*y_pos > height - 32) {
            *y_pos = height;
            fall_speed = 0;
        } else {
            fall_speed += 6;
        }
    } else {
        int32_t kick = height - *y_pos;
        CLAMPL(kick, -80);
        fall_speed += (kick - fall_speed) >> 4;
        CLAMPG(*y_pos, height);
    }
    return fall_speed;
}

static void M_TriggerExhaustSmoke(
    const XYZ_32 pos, const int16_t angle, const int32_t speed,
    const bool moving)
{
    SPARK *const spark =
        Sparks_InitialiseSpriteSpark(SPARK_TYPE_EXPLOSION, SPARK_CONTEXT_SMOKE);
    if (spark == nullptr) {
        return;
    }

    spark->src_color.r = 0;
    spark->src_color.g = 0;
    spark->src_color.b = 0;

    if (moving) {
        spark->dst_color.r = (96 * speed) >> 5;
        spark->dst_color.g = (96 * speed) >> 5;
        spark->dst_color.b = (128 * speed) >> 5;
    } else {
        spark->dst_color.r = 96;
        spark->dst_color.g = 96;
        spark->dst_color.b = 128;
    }

    spark->col_fade_speed = 4;
    spark->fade_to_black = 4;
    spark->life = (Random_GetControl() & 3) - (speed >> 12) + 20;
    CLAMPL(spark->life, 9);
    spark->s_life = spark->life;

    spark->draw_type = DRAW_BLEND_ADD;
    spark->pos = (XYZ_32) {
        .x = pos.x + (Random_GetControl() & 0xF) - 8,
        .y = pos.y + (Random_GetControl() & 0xF) - 8,
        .z = pos.z + (Random_GetControl() & 0xF) - 8,
    };
    const XYZ_32 dir = XYZ_32_RotateYaw((XYZ_32) { .z = speed }, angle);
    spark->vel = (XYZ_32) {
        .x = dir.x >> 2,
        .y = -8 - (Random_GetControl() & 7),
        .z = dir.z >> 2,
    };
    spark->friction = 4;

    if ((Random_GetControl() & 1) != 0) {
        spark->flags = SPARK_F_ALT_SPRITE | SPARK_F_ROTATE | SPARK_F_SPRITE
            | SPARK_F_SCALE;
        spark->rot_angle = Random_GetControl() & 0xFFF;

        if ((Random_GetControl() & 1) != 0) {
            spark->rot_add = -24 - (Random_GetControl() & 7);
        } else {
            spark->rot_add = 24 + (Random_GetControl() & 7);
        }
    } else {
        spark->flags = SPARK_F_ALT_SPRITE | SPARK_F_SPRITE | SPARK_F_SCALE;
    }

    spark->scalar = 1;
    spark->gravity = -4 - (Random_GetControl() & 3);
    spark->max_y_vel = -8 - (Random_GetControl() & 7);
    spark->dst_size.width = (Random_GetControl() & 7) + (speed >> 7) + 32;
    spark->src_size.width = spark->dst_size.width >> 1;
    spark->size.width = spark->dst_size.width >> 1;
    spark->dst_size.height = spark->dst_size.width;
    spark->src_size.height = spark->dst_size.height >> 1;
    spark->size.height = spark->dst_size.height >> 1;
    Sparks_FinishSetup(spark);
}

static void M_CheckDismount(const ITEM *const item)
{
    ITEM *const lara_item = Lara_GetItem();
    if (!Item_TestFrameEqual(lara_item, -1)) {
        return;
    }

    M_PRIV *const p = item->priv;
    switch (lara_item->current_anim_state) {
    case M_STATE_DISMOUNT: {
        Lara_Vehicle_Dismount();
        LARA_INFO *const lara = Lara_GetLaraInfo();
        lara->gun_status = LGS_ARMLESS;
        lara->sprint_timer = LARA_MAX_SPRINT;
        lara_item->rot.y -= DEG_90;
        lara_item->pos =
            XYZ_32_OffsetYaw(lara_item->pos, lara_item->rot.y, -STEP_L * 2);
        break;
    }

    case M_STATE_DEATH_FLY:
        lara_item->goal_anim_state = LS(LS_DEATH);
        lara_item->fall_speed = 240;
        lara_item->speed = 0;
        p->flags |= 0x80;
        break;

    default:
        break;
    }
}

static void M_CheckObjectCollision(ITEM *const item, ITEM *const bike)
{
    if (!item->is_collidable || !item->is_visible || item == Lara_GetItem()
        || item == bike) {
        return;
    }

    const OBJECT *const obj = Object_Get(item->object_id);
    if (obj->collision_func == nullptr || !obj->intelligent) {
        return;
    }

    if (!Item_IsNearby(bike, item, M_COLL_DISTANCE)
        || !Item_TestBoundsCollide(item, bike, M_LENGTH)) {
        return;
    }

    if (item->hit_points != 0) {
        Sound_Effect(SFX_BIKE_HIT_ENEMIES, &item->pos, SPM_NORMAL);
    }
    if (Item_ShouldSpawnBlood(item)) {
        Spawn_BloodBath(
            item->pos.x, bike->pos.y - STEP_L, item->pos.z,
            (Random_GetControl() & 3) + 8, bike->rot.y, item->room_num, 3);
    }
    Item_TakeFatalDamage(item, bike);
}

static void M_ObjectCollision(ITEM *const bike)
{
    int16_t coll_rooms[M_COLL_ROOMS];
    const int32_t room_count =
        Room_GetAdjoiningRooms(bike->room_num, coll_rooms, M_COLL_ROOMS);

    for (int32_t i = 0; i < room_count; i++) {
        const ROOM *const room = Room_Get(coll_rooms[i]);
        int16_t item_num = room->item_num;
        while (item_num != NO_ITEM) {
            ITEM *const item = Item_Get(item_num);
            const int16_t next_item_num = item->next_item;
            M_CheckObjectCollision(item, bike);
            item_num = next_item_num;
        }
    }
}

static int32_t M_Dynamics(ITEM *const item)
{
    m_DontExit = false;

    XYZ_32 fl_pos_1 = {};
    XYZ_32 fr_pos_1 = {};
    XYZ_32 bl_pos_1 = {};
    XYZ_32 br_pos_1 = {};
    XYZ_32 bm_pos_1 = {};
    const int32_t fl_height_1 =
        Vehicle_TestHeight(item, M_LENGTH, M_LEFT, &fl_pos_1);
    const int32_t fr_height_1 =
        Vehicle_TestHeight(item, M_LENGTH, M_RIGHT, &fr_pos_1);
    const int32_t bl_height_1 =
        Vehicle_TestHeight(item, -M_LENGTH, M_LEFT, &bl_pos_1);
    const int32_t br_height_1 =
        Vehicle_TestHeight(item, -M_LENGTH, M_RIGHT, &br_pos_1);
    const int32_t bm_height_1 =
        Vehicle_TestHeight(item, -M_LENGTH, 0, &bm_pos_1);

    const XYZ_32 old_pos = item->pos;
    CLAMPG(bl_pos_1.y, bl_height_1);
    CLAMPG(br_pos_1.y, br_height_1);
    CLAMPG(fl_pos_1.y, fl_height_1);
    CLAMPG(fr_pos_1.y, fr_height_1);
    CLAMPG(bm_pos_1.y, bm_height_1);

    M_PRIV *const p = item->priv;
    if (item->pos.y > item->floor - 8) {
        if (p->turn_rate < -M_TURN_STEP) {
            p->turn_rate += M_TURN_STEP;
        } else if (p->turn_rate > M_TURN_STEP) {
            p->turn_rate -= M_TURN_STEP;
        } else {
            p->turn_rate = 0;
        }

        item->rot.y += p->extra_rotation + p->turn_rate;
        const int16_t angle = item->rot.y - p->move_angle;
        int16_t vel = 728 - ((2 * p->velocity) >> 10);
        if (!g_Input.action && p->velocity > 0) {
            vel += vel >> 1;
        }

        if (angle < -M_HIGH_TURN_RATE) {
            if (angle < -8190) {
                p->move_angle = item->rot.y + 8190;
            } else {
                p->move_angle -= vel;
            }
        } else if (angle > M_HIGH_TURN_RATE) {
            if (angle > 8190) {
                p->move_angle = item->rot.y - 8190;
            } else {
                p->move_angle += vel;
            }
        } else {
            p->move_angle = item->rot.y;
        }
    } else {
        if (p->turn_rate < -M_LOW_TURN_RATE) {
            p->turn_rate += M_LOW_TURN_RATE;
        } else if (p->turn_rate > M_LOW_TURN_RATE) {
            p->turn_rate -= M_LOW_TURN_RATE;
        } else {
            p->turn_rate = 0;
        }

        item->rot.y += p->extra_rotation + p->turn_rate;
        p->move_angle += (int16_t)(item->rot.y - p->move_angle) >> 5;
    }

    int16_t room_num = item->room_num;
    const SECTOR *sector = Room_GetSector(item->pos, &room_num);
    int32_t height = Room_GetHeight(sector, item->pos);

    int32_t speed;
    if (item->pos.y >= height) {
        speed = (item->speed * Math_Cos(item->rot.x)) >> W2V_SHIFT;
    } else {
        speed = item->speed;
    }
    item->pos = XYZ_32_OffsetYaw(item->pos, p->move_angle, speed);

    if (item->pos.y >= height) {
        int32_t slope = (100 * Math_Sin(item->rot.x)) >> W2V_SHIFT;
        if (ABS(slope) > 16) {
            if (ABS(slope) > 24) {
                m_DontExit = true;
            }
            p->velocity -= slope * 16;
        }

        slope = (128 * Math_Sin(item->rot.z)) >> W2V_SHIFT;
        if (ABS(slope) > 32) {
            m_DontExit = true;
            const int16_t angle_90 =
                item->rot.y + (slope < 0 ? -DEG_90 : DEG_90);
            item->pos = XYZ_32_OffsetYaw(item->pos, angle_90, ABS(slope) - 24);
        }
    }

    if (p->velocity > M_BOOST_SPEED && !p->is_boosting) {
        p->velocity -= 0x440;
    } else if (p->velocity > M_MAX_SPEED) {
        p->velocity = M_MAX_SPEED;
    } else if (p->velocity < M_MIN_SPEED) {
        p->velocity = M_MIN_SPEED;
    }

    XYZ_32 new_pos = item->pos;
    if (!item->trigger.spent) {
        M_ObjectCollision(item);
        Vehicle_CollideStatics(item, STEP_L * 2);
    }

    int32_t shift_1 = 0;
    int32_t shift_2 = 0;
    XYZ_32 fl_pos_2 = {};
    XYZ_32 bl_pos_2 = {};
    XYZ_32 fr_pos_2 = {};
    XYZ_32 bm_pos_2 = {};
    XYZ_32 br_pos_2 = {};

    const int32_t fl_height_2 =
        Vehicle_TestHeight(item, M_LENGTH, M_LEFT, &fl_pos_2);
    if (fl_height_2 < fl_pos_1.y - STEP_L) {
        shift_1 = ABS(Vehicle_DoShift(item, &fl_pos_2, &fl_pos_1) << 2);
    }

    const int32_t bl_height_2 =
        Vehicle_TestHeight(item, -M_LENGTH, M_LEFT, &bl_pos_2);
    if (bl_height_2 < bl_pos_1.y - STEP_L) {
        if (shift_1 != 0) {
            shift_1 += ABS(Vehicle_DoShift(item, &bl_pos_2, &bl_pos_1) << 2);
        } else {
            shift_1 = -ABS(Vehicle_DoShift(item, &bl_pos_2, &bl_pos_1) << 2);
        }
    }

    const int32_t fr_height_2 =
        Vehicle_TestHeight(item, M_LENGTH, M_RIGHT, &fr_pos_2);
    if (fr_height_2 < fr_pos_1.y - STEP_L) {
        shift_2 = -ABS(Vehicle_DoShift(item, &fr_pos_2, &fr_pos_1) << 2);
    }

    const int32_t bm_height_2 =
        Vehicle_TestHeight(item, -M_LENGTH, 0, &bm_pos_2);
    if (bm_height_2 < bm_pos_1.y - STEP_L) {
        Vehicle_DoShift(item, &bm_pos_2, &bm_pos_1);
    }

    const int32_t br_height_2 =
        Vehicle_TestHeight(item, -M_LENGTH, M_RIGHT, &br_pos_2);
    if (br_height_2 < br_pos_1.y - STEP_L) {
        if (shift_2 != 0) {
            shift_2 -= ABS(Vehicle_DoShift(item, &br_pos_2, &br_pos_1) << 2);
        } else {
            shift_2 = ABS(Vehicle_DoShift(item, &br_pos_2, &br_pos_1) << 2);
        }
    }

    if (shift_1 != 0) {
        shift_2 = shift_1;
    }

    room_num = item->room_num;
    sector = Room_GetSector(item->pos, &room_num);
    height = Room_GetHeight(sector, item->pos);
    if (height < item->pos.y - STEP_L) {
        Vehicle_DoShift(item, &item->pos, &old_pos);
    }

    if (p->velocity == 0) {
        shift_2 = 0;
    }

    p->rot_shift = (p->rot_shift + shift_2) >> 1;
    if (ABS(p->rot_shift) < 2) {
        p->rot_shift = 0;
    }
    if (ABS(p->rot_shift - p->extra_rotation) < 4) {
        p->extra_rotation = p->rot_shift;
    } else {
        p->extra_rotation += (p->rot_shift - p->extra_rotation) >> 2;
    }

    const int32_t anim = Vehicle_GetCollisionAnim(item, &new_pos);
    if (anim != 0) {
        const XYZ_32 delta = XYZ_32_Subtract(item->pos, old_pos);
        speed = XYZ_32_UnrotateYaw(delta, p->move_angle).z;
        speed <<= 8;

        if (item == Lara_Vehicle_GetItem() && p->velocity >= M_BOOST_SPEED
            && speed < p->velocity - 10) {
            Lara_TakeDamage((p->velocity - speed) >> 7, true);
        }

        if (p->velocity > 0 && speed < p->velocity) {
            p->velocity = MAX(speed, 0);
        } else if (p->velocity < 0 && speed > p->velocity) {
            p->velocity = MIN(speed, 0);
        }

        CLAMPL(p->velocity, M_MIN_SPEED);
    }

    return anim;
}

static void M_UserControl(
    ITEM *const item, const int32_t height, int32_t *const pitch)
{
    ITEM *const lara_item = Lara_GetItem();
    LARA_INFO *const lara = Lara_GetLaraInfo();
    M_PRIV *const p = item->priv;

    if (p->light_intensity < M_MAX_LIGHT) {
        p->light_intensity += (Random_GetControl() & 7) + 3;
        CLAMPG(p->light_intensity, M_MAX_LIGHT);
    }

    if (g_Input.sprint && g_Input.action && lara->sprint_timer != 0
        && lara->has_bike_booster) {
        p->is_boosting = true;
        lara->sprint_timer -= 2;
        if (lara->sprint_timer < 0) {
            p->is_boosting = false;
            lara->sprint_timer = 0;
        }
    } else {
        p->is_boosting = false;
    }

    bool is_braking = false;
    if (item->pos.y >= height - STEP_L) {
        int32_t max_turn;
        if (p->velocity > WALL_L * 16) {
            max_turn = M_MAX_TURN;
        } else {
            max_turn = (M_MAX_TURN * p->velocity) >> W2V_SHIFT;
        }

        if (p->velocity == 0 && g_Input.look) {
            Lara_Look_UpDown();
        }

        if (p->velocity > 0) {
            const int32_t turn = p->velocity > WALL_L * 16
                ? M_HIGH_TURN_RATE
                : M_TURN_STEP + ((M_LOW_TURN_RATE * p->velocity) >> W2V_SHIFT);
            if (g_Input.left) {
                p->turn_rate -= turn;
                CLAMPL(p->turn_rate, -max_turn);
            } else if (g_Input.right) {
                p->turn_rate += turn;
                CLAMPG(p->turn_rate, max_turn);
            }
        } else if (p->velocity < 0) {
            if (g_Input.right) {
                p->turn_rate -= M_LOW_TURN_RATE;
                CLAMPL(p->turn_rate, -M_MAX_TURN);
            } else if (g_Input.left) {
                p->turn_rate += M_LOW_TURN_RATE;
                CLAMPG(p->turn_rate, M_MAX_TURN);
            }
        }

        if (g_Input.jump) {
            is_braking = true;
            XYZ_32 pos = m_BrakeLight.pos;
            Collide_GetJointAbsPosition(item, &pos, m_BrakeLight.mesh_num);
            Output_AddDynamicLightRGB(pos, 10, M_BRAKE_GLOW);
        }
        M_UpdateMeshBits(item, is_braking);

        if (g_Input.jump) {
            if (p->velocity > 0) {
                p->velocity -= 0x300;
                CLAMPL(p->velocity, 0);
            } else if (p->velocity < 0) {
                p->velocity += 0x300;
                CLAMPG(p->velocity, 0);
            }
        } else if (g_Input.action) {
            if (p->velocity < M_MAX_SPEED) {
                if (p->velocity < 0x4000) {
                    p->velocity += ((0x4800 - p->velocity) >> 3) + 8;
                } else if (p->velocity < 0x7000) {
                    p->velocity += ((0x7800 - p->velocity) >> 4) + 4;
                } else {
                    p->velocity += ((M_MAX_SPEED - p->velocity) >> 4) + 2;
                }
                if (p->is_boosting) {
                    p->velocity += 0x100;
                }
            } else {
                p->velocity = M_MAX_SPEED;
            }

            p->velocity -= ABS(item->rot.y - p->move_angle) >> 6;
        }

        if (lara_item->current_anim_state == M_STATE_REVERSE_START) {
            const int16_t frame = Item_GetRelativeFrame(lara_item);
            if (frame >= 24 && frame <= 29 && p->velocity > M_MIN_SPEED) {
                p->velocity -= 0x600;
            }
        }

        if (!g_Input.action) {
            if (p->velocity > 384) {
                p->velocity -= 384;
            } else if (p->velocity < -384) {
                p->velocity += 384;
            } else {
                p->velocity = 0;
            }
        }

        item->speed = p->velocity >> 8;
        if (p->pitch_1 > 0xC000) {
            p->pitch_1 = (Random_GetControl() & 0x1FF) + 0xBF00;
        }
        int32_t vel = p->velocity;
        if (vel < 0) {
            vel >>= 1;
        }
        p->pitch_1 += (ABS(vel) - 0x2000 - p->pitch_1) >> 3;
    } else if (p->pitch_1 < 0xFFFF) {
        p->pitch_1 += (0xFFFF - p->pitch_1) >> 3;
    }

    *pitch = p->pitch_1;
}

static void M_Animate(
    ITEM *const item, const int32_t hit_wall, const bool killed)
{
    ITEM *const lara_item = Lara_GetItem();
    M_PRIV *const p = item->priv;

    const int16_t state = lara_item->current_anim_state;
    if (item->pos.y != item->floor && state != M_STATE_FALL
        && state != M_STATE_LAND && state != M_STATE_DEATH_WATER && !killed) {
        if (p->velocity < 0) {
            Lara_Vehicle_SwitchToAnim(M_ANIM_FALL_BACK, 0);
        } else {
            Lara_Vehicle_SwitchToAnim(M_ANIM_FALL, 0);
        }
        lara_item->current_anim_state = M_STATE_FALL;
        lara_item->goal_anim_state = M_STATE_FALL;
    } else if (
        hit_wall && p->velocity > M_HIT_SPEED && !killed
        && state != M_STATE_HIT_FRONT && state != M_STATE_HIT_BACK
        && state != M_STATE_HIT_LEFT && state != M_STATE_HIT_RIGHT
        && state != M_STATE_DEATH_WATER) {
        switch (hit_wall) {
        case 13:
            Lara_Vehicle_SwitchToAnim(M_ANIM_HIT_FRONT, 0);
            lara_item->current_anim_state = M_STATE_HIT_FRONT;
            lara_item->goal_anim_state = M_STATE_HIT_FRONT;
            break;

        case 14:
            Lara_Vehicle_SwitchToAnim(M_ANIM_HIT_BACK, 0);
            lara_item->current_anim_state = M_STATE_HIT_BACK;
            lara_item->goal_anim_state = M_STATE_HIT_BACK;
            break;

        case 11:
            Lara_Vehicle_SwitchToAnim(M_ANIM_HIT_LEFT, 0);
            lara_item->current_anim_state = M_STATE_HIT_LEFT;
            lara_item->goal_anim_state = M_STATE_HIT_LEFT;
            break;

        default:
            Lara_Vehicle_SwitchToAnim(M_ANIM_HIT_RIGHT, 0);
            lara_item->current_anim_state = M_STATE_HIT_RIGHT;
            lara_item->goal_anim_state = M_STATE_HIT_RIGHT;
            break;
        }
    } else {
        switch (state) {
        case M_STATE_STOP:
            if (killed) {
                lara_item->goal_anim_state = M_STATE_DEATH;
            } else if (
                g_Input.jump && g_Input.right && p->velocity == 0
                && !m_DontExit) {
                if (M_CanDismount(item)) {
                    lara_item->goal_anim_state = M_STATE_DISMOUNT;
                }
            } else if (g_Input.action && !g_Input.jump) {
                lara_item->goal_anim_state = M_STATE_DRIVE;
            } else if (g_Input.back) {
                lara_item->goal_anim_state = M_STATE_REVERSE_START;
            }
            break;

        case M_STATE_DRIVE:
            if (killed) {
                if (p->velocity > 0x4000) {
                    lara_item->goal_anim_state = M_STATE_DEATH_FLY;
                } else {
                    lara_item->goal_anim_state = M_STATE_DEATH;
                }
            } else if (
                (p->velocity & 0xFFFFFF00) == 0 && !g_Input.action
                && !g_Input.jump) {
                lara_item->goal_anim_state = M_STATE_STOP;
            } else if (g_Input.left) {
                lara_item->goal_anim_state = M_STATE_TURN_LEFT;
            } else if (g_Input.right) {
                lara_item->goal_anim_state = M_STATE_TURN_RIGHT;
            } else if (g_Input.jump) {
                if (p->velocity > M_SKID_SPEED) {
                    lara_item->goal_anim_state = M_STATE_SKID;
                } else {
                    lara_item->goal_anim_state = M_STATE_BRAKE;
                }
            } else if (g_Input.back && p->velocity <= STEP_L * 8) {
                lara_item->goal_anim_state = M_STATE_REVERSE_START;
            }
            break;

        case M_STATE_REVERSE_START:
            if (g_Input.back) {
                lara_item->goal_anim_state = M_STATE_REVERSE;
            } else {
                lara_item->goal_anim_state = M_STATE_STOP;
            }
            break;

        case M_STATE_BRAKE:
        case M_STATE_SKID:
        case M_STATE_SLIDE:
            if ((p->velocity & 0xFFFFFF00) == 0) {
                lara_item->goal_anim_state = M_STATE_STOP;
            } else if (g_Input.left) {
                lara_item->goal_anim_state = M_STATE_TURN_LEFT;
            } else if (g_Input.right) {
                lara_item->goal_anim_state = M_STATE_TURN_RIGHT;
            }
            break;

        case M_STATE_TURN_LEFT:
            if ((p->velocity & 0xFFFFFF00) == 0) {
                lara_item->goal_anim_state = M_STATE_STOP;
            } else if (g_Input.right || !g_Input.left) {
                lara_item->goal_anim_state = M_STATE_DRIVE;
            }
            break;

        case M_STATE_TURN_RIGHT:
            if ((p->velocity & 0xFFFFFF00) == 0) {
                lara_item->goal_anim_state = M_STATE_STOP;
            } else if (g_Input.left || !g_Input.right) {
                lara_item->goal_anim_state = M_STATE_DRIVE;
            }
            break;

        case M_STATE_FALL:
            if (item->pos.y == item->floor) {
                lara_item->goal_anim_state = M_STATE_LAND;
                const int16_t damage = m_FallSpeed - 140;
                if (damage > 100) {
                    Lara_Kill();
                } else if (damage > 0) {
                    Lara_TakeDamage(1000 * damage * damage / 10000, false);
                }
            } else if (item->fall_speed > 220) {
                p->flags |= 0x40;
            }
            break;

        case M_STATE_HIT_BACK:
        case M_STATE_HIT_FRONT:
        case M_STATE_HIT_LEFT:
        case M_STATE_HIT_RIGHT:
            if (g_Input.action || g_Input.jump) {
                lara_item->goal_anim_state = M_STATE_DRIVE;
            }
            break;
        }
    }

    const ROOM *const room = Room_Get(item->room_num);
    if (room->flags.underwater) {
        lara_item->goal_anim_state = M_STATE_DEATH_WATER;
        Lara_Kill();
        Vehicle_Explode(item);
    }
}

static void M_GetDashboard(const ITEM *const item, VEHICLE_DASHBOARD *const out)
{
    const M_PRIV *const p = item->priv;
    *out = (VEHICLE_DASHBOARD) {
        .speed = p->velocity,
        .top_speed = M_BOOST_SPEED,
        .turbo_speed = M_MAX_SPEED,
        .reverse = false,
    };
}

static void M_Setup(OBJECT *const obj)
{
    if (!obj->loaded) {
        return;
    }

    obj->initialise_func = M_Initialise;
    obj->collision_func = M_Collision;
    obj->is_usable_func = M_IsUsable;
    obj->event_func = Vehicle_HandleEvent;
    obj->dashboard_func = M_GetDashboard;

    obj->priv_size = sizeof(M_PRIV);
    obj->priv_load_func = M_LoadPriv;
    obj->priv_save_func = M_SavePriv;
    obj->save_hitpoints = true;
    obj->save_position = true;
    obj->save_flags = true;
    obj->save_anim = true;

    Object_GetBone(obj, 1)->rot.x = true;
    Object_GetBone(obj, 3)->rot.x = true;
    Object_GetBone(obj, 7)->rot.x = true;

    OBJECT_PROPERTIES(
        obj,
        OBJECT_PROPERTY_STORED(
            "is_heavy", true,
            "Whether or not this vehicle can activate heavy triggers."));
}

void Motorbike_Control(void)
{
    ITEM *const lara_item = Lara_GetItem();
    ITEM *const item = Lara_Vehicle_GetItem();
    M_PRIV *const p = item->priv;

    int32_t hit_wall = M_Dynamics(item);

    XYZ_32 fl_pos = {};
    XYZ_32 fr_pos = {};
    XYZ_32 bm_pos = {};
    const int32_t fl_height =
        Vehicle_TestHeight(item, M_LENGTH, M_LEFT, &fl_pos);
    const int32_t fr_height =
        Vehicle_TestHeight(item, M_LENGTH, M_RIGHT, &fr_pos);
    const int32_t bm_height = Vehicle_TestHeight(item, -M_LENGTH, 0, &bm_pos);

    int16_t room_num = item->room_num;
    const SECTOR *const sector = Room_GetSector(item->pos, &room_num);
    const int32_t height = Room_GetHeight(sector, item->pos);

    Vehicle_TestTriggers(lara_item, item);

    const bool killed = lara_item->hit_points <= 0;
    if (killed) {
        g_Input.forward = false;
        g_Input.back = false;
        g_Input.left = false;
        g_Input.right = false;
    }

    bool is_driving = false;
    int32_t pitch = 0;
    if (p->flags != 0) {
        hit_wall = 0;
    } else {
        M_TriggerBeam(item);
        if (lara_item->current_anim_state == M_STATE_MOUNT
            || lara_item->current_anim_state == M_STATE_DISMOUNT) {
            hit_wall = 0;
        } else {
            M_UserControl(item, height, &pitch);
            is_driving = true;
        }
    }

    if (p->velocity > 0) {
        p->pitch_2 = pitch;
        CLAMP(p->pitch_2, M_MIN_PITCH, M_MAX_PITCH);
        Sound_Effect(
            SFX_BIKE_MOVING, &item->pos,
            (p->pitch_2 << 8) + (SPM_PITCH | 0x1000000));
    } else {
        if (is_driving) {
            Sound_Effect(SFX_BIKE_IDLE, &item->pos, SPM_NORMAL);
            Sound_Effect(
                SFX_BIKE_MOVING, &item->pos,
                (p->pitch_2 << 8) + (SPM_PITCH | 0x1000000));
        }
        p->pitch_2 = 0;
    }

    item->floor = height;
    for (int32_t i = 0; i < 3; i++) {
        p->wheel_rots[i] -= p->velocity >> 2;
    }

    const int32_t old_y = item->pos.y;
    m_FallSpeed = item->fall_speed;
    item->fall_speed = M_DoDynamics(height, item->fall_speed, &item->pos.y);

    const XZ_16 tilt = M_GetTilt(
        item, old_y,
        &(M_TILT_ARGS) {
            .fl_pos = fl_pos,
            .fr_pos = fr_pos,
            .bm_pos = bm_pos,
            .fl_height = fl_height,
            .fr_height = fr_height,
            .bm_height = bm_height,
        });
    item->rot.x += (tilt.x - item->rot.x) >> 2;
    item->rot.z += (tilt.z - item->rot.z) >> 2;

    if ((p->flags & 0x80) == 0) {
        Item_UpdateRoom(Item_GetIndex(item), room_num);
        Item_UpdateRoom(Item_GetIndex(lara_item), room_num);

        lara_item->pos = item->pos;
        lara_item->rot = item->rot;
        M_Animate(item, hit_wall, killed);
        Item_Animate(lara_item);
        Lara_Vehicle_SyncItemAnim();

        g_Camera.target_elevation = M_CAM_ELEVATION;

        if ((p->flags & 0x40) != 0 && item->pos.y == item->floor) {
            Vehicle_Explode(item);
            if (g_Config.debug.enable_invulnerability) {
                Lara_Vehicle_Dismount();
                Lara_GetLaraInfo()->gun_status = LGS_ARMLESS;
                Item_SwitchToAnim(lara_item, LA(LA_FREEFALL_LAND), 0);
            } else {
                Lara_Kill();
                lara_item->trigger.spent = true;
            }
            return;
        }
    }

    if (lara_item->current_anim_state == M_STATE_MOUNT
        || lara_item->current_anim_state == M_STATE_DISMOUNT) {
        m_ExhaustSmokeVel = 0;
    } else {
        XYZ_32 pos = m_Exhaust.pos;
        Collide_GetJointAbsPosition(item, &pos, m_Exhaust.mesh_num);

        if (item->speed > 32) {
            if (item->speed < 64) {
                M_TriggerExhaustSmoke(
                    pos, item->rot.y + DEG_180, 64 - item->speed, true);
            }
        } else {
            int32_t smoke_vel = 0;
            if (m_ExhaustSmokeVel < 16) {
                smoke_vel =
                    ((Random_GetControl() & 0x10) + (Random_GetControl() & 7)
                     + 2 * m_ExhaustSmokeVel)
                    << 6;
                m_ExhaustSmokeVel++;
            } else if ((Random_GetControl() & 3) == 0) {
                smoke_vel =
                    ((Random_GetControl() & 0x10) + (Random_GetControl() & 0xF))
                    << 6;
            }

            M_TriggerExhaustSmoke(pos, item->rot.y + DEG_180, smoke_vel, false);
        }
    }

    M_CheckDismount(item);
}

REGISTER_OBJECT(O_MOTORBIKE, M_Setup)
