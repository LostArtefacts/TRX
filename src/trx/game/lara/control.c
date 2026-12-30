#include <trx/game/lara/control.h>

#include <trx/config.h>
#include <trx/game/camera.h>
#include <trx/game/console.h>
#include <trx/game/fx/water.h>
#include <trx/game/game.h>
#include <trx/game/game_flow.h>
#include <trx/game/gun.h>
#include <trx/game/gym.h>
#include <trx/game/input.h>
#include <trx/game/lara.h>
#include <trx/game/lara/breath.h>
#include <trx/game/lara/electric.h>
#include <trx/game/lara/poison.h>
#include <trx/game/music.h>
#include <trx/game/objects/families.h>
#include <trx/game/output.h>
#include <trx/game/pathing.h>
#include <trx/game/rooms.h>
#include <trx/game/rules.h>
#include <trx/game/sound.h>
#include <trx/game/spawn.h>
#include <trx/game/stats.h>
#include <trx/game/waypoint.h>
#include <trx/version.h>

// clang-format off
#define M_MAX_COLL_ROOMS    20
#define M_ITEM_COLL_DIST    CREATURE_TARGET_DIST // = 4096
#define M_STATIC_COLL_DIST  (WALL_L * 3)         // = 3072
#define M_MOVE_TIMEOUT      90
#define M_UW_DAMAGE         5
#define M_SWAMP_DAMAGE      10
#define M_DIVE_TILT_MED     (45 * DEG_1)         // = 8190
#define M_DIVE_TILT_MAX     (85 * DEG_1)         // = 15470
#define M_DIVE_TILT_MAX_ALT (100 * DEG_1)        // = 18200
#define M_RADIUS_SURF       LARA_RADIUS          // = 100
#define M_RADIUS_UW         300
#define M_WADE_DEPTH        (g_TRVersion >= 3 ? STEP_L : (STEP_L * 3 / 2))
#define M_LEAN_UNDO_SURF    (LARA_LEAN_UNDO * 2) // = 364
#define M_LEAN_UNDO_UW      M_LEAN_UNDO_SURF     // = 364
#define M_LEAN_MAX_UW       (LARA_LEAN_MAX * 2)  // = 4004
#define M_TRAIN_CAM_Y_MID   (-384)
#define M_TRAIN_CAM_Y_SIDE  (-WALL_L)
// clang-format on

static const LARA_STATE_ID m_StartSwimStates[] = {
    // clang-format off
    LS_SWIM,
    LS_GLIDE,
    LS_TREAD,
    LS_WATER_ROLL,
    NO_CATALOG_ID,
    // clang-format on
};

static const LARA_ANIMATION_ID m_MidairGrabAnims[] = {
    // clang-format off
    LA_REACH_TO_HANG,
    LA_SWING_IN_SLOW,
    LA_SWING_IN_FAST,
    LA_JUMPSWITCH,
    LA_MONKEY_GRAB,
    LA_REACH_TO_POLE_GRAB,
    LA_JUMP_UP_TO_POLE_GRAB,
    LA_JUMP_UP_TO_ROPE_START,
    NO_CATALOG_ID,
    // clang-format on
};

static int32_t m_OpenDoorsCheatCooldown = 0;

extern bool Skidoo_Control(void);
extern bool UPV_Control(void);
extern bool QuadBike_Control(void);
extern bool Kayak_Control(void);
extern bool MountedGun_Control(void);
extern bool MineCart_Control(void);
extern void Jeep_Control(void);
extern void Motorbike_Control(void);

static SECTOR *M_GetCurrentSector(void)
{
    const ITEM *const lara_item = Lara_GetItem();
    int16_t room_num = lara_item->room_num;
    return Room_GetSector(
        (XYZ_32) { lara_item->pos.x, MAX_HEIGHT, lara_item->pos.z }, &room_num);
}

static void M_TestTriggers(
    const ITEM *const item, const SECTOR *sector, const COLL_INFO *const coll)
{
    if (g_Config.gameplay.enable_remote_triggers
        && coll->remote_trigger_sector != nullptr) {
        sector = coll->remote_trigger_sector;
    }
    Room_TestSectorTrigger(item, sector);
}

static void M_Cheat(void)
{
    if (!g_Config.gameplay.enable_cheats) {
        return;
    }

    if (g_InputDB.level_skip_cheat) {
        Console_Eval("endlevel");
    }

    if (g_InputDB.item_cheat) {
        // The cheat is the console command, so the key and the command cannot
        // drift apart.
        Console_Eval("give all");
    }

    if (g_InputDB.fly_cheat) {
        Lara_Cheat_EnterFlyMode();
    }
}

static void M_WaterCurrent_TR12(COLL_INFO *const coll)
{
    ITEM *const lara_item = Lara_GetItem();
    LARA_INFO *const lara = Lara_GetLaraInfo();

    int16_t room_num = lara_item->room_num;
    const ROOM *const room = Room_Get(lara_item->room_num);
    lara_item->box_num =
        Room_GetWorldSector(room, lara_item->pos.x, lara_item->pos.z)->box;

    XYZ_32 target;
    if (Box_CalculateTarget(&target, lara_item, &lara->lot) == TARGET_NONE) {
        return;
    }

#define L_SHIFT(_axis)                                                         \
    do {                                                                       \
        target._axis -= lara_item->pos._axis;                                  \
        if (target._axis > lara->current.active) {                             \
            lara_item->pos._axis += lara->current.active;                      \
        } else if (target._axis < -lara->current.active) {                     \
            lara_item->pos._axis -= lara->current.active;                      \
        } else {                                                               \
            lara_item->pos._axis += target._axis;                              \
        }                                                                      \
    } while (0)

    L_SHIFT(x);
    L_SHIFT(y);
    L_SHIFT(z);
#undef L_SHIFT

    lara->current.active = 0;
    coll->facing = Math_Atan(
        lara_item->pos.z - coll->old_pos.z, lara_item->pos.x - coll->old_pos.x);
    XYZ_32 coll_pos = lara_item->pos;
    coll_pos.y += LARA_HEIGHT_UW / 2;
    Collide_GetCollisionInfo(coll, coll_pos, room_num, LARA_HEIGHT_UW);

    switch (coll->coll_type) {
    case COLL_FRONT:
        if (lara_item->rot.x > 35 * DEG_1) {
            lara_item->rot.x += LARA_UW_WALL_DEFLECT;
        } else if (lara_item->rot.x < -35 * DEG_1) {
            lara_item->rot.x -= LARA_UW_WALL_DEFLECT;
        } else {
            lara_item->fall_speed = 0;
        }
        break;

    case COLL_TOP:
        lara_item->rot.x -= LARA_UW_WALL_DEFLECT;
        break;

    case COLL_TOP_FRONT:
        lara_item->fall_speed = 0;
        break;

    case COLL_LEFT:
        lara_item->rot.y += 5 * DEG_1;
        break;

    case COLL_RIGHT:
        lara_item->rot.y -= 5 * DEG_1;
        break;

    default:
        break;
    }

    if (coll->side_mid.floor < 0) {
        Lara_Col_AlignToFloor(lara_item, coll);
        lara_item->rot.x += LARA_UW_WALL_DEFLECT;
    }
    Lara_Col_Shift(coll);

    coll->old_pos = lara_item->pos;
}

static void M_WaterCurrent_TR34(COLL_INFO *const coll)
{
    ITEM *const lara_item = Lara_GetItem();
    LARA_INFO *const lara = Lara_GetLaraInfo();

    if (lara->current.active != 0) {
        const OBJECT_VECTOR *const sink =
            Camera_GetFixedObject(lara->current.active - 1);
        const int32_t speed = sink->data;
        const int32_t angle =
            -Math_Atan(lara_item->pos.x - sink->x, lara_item->pos.z - sink->z)
            - DEG_90;
        // A velocity carries ten bits more than a position does.
        const XYZ_32 vel =
            XYZ_32_RotateYaw((XYZ_32) { .z = speed << 10 }, angle);
        lara->current.vel.x += (vel.x - lara->current.vel.x) >> 4;
        lara->current.vel.z += (vel.z - lara->current.vel.z) >> 4;
        lara_item->pos.y += (sink->y - lara_item->pos.y) >> 4;
    } else {
        int32_t shifter;
        int32_t abs_vel;

        abs_vel = ABS(lara->current.vel.x);
        if (abs_vel > 16) {
            shifter = 4;
        } else if (abs_vel > 8) {
            shifter = 3;
        } else {
            shifter = 2;
        }

        lara->current.vel.x -= lara->current.vel.x >> shifter;
        if (ABS(lara->current.vel.x) < 4) {
            lara->current.vel.x = 0;
        }

        abs_vel = ABS(lara->current.vel.z);
        if (abs_vel > 16) {
            shifter = 4;
        } else if (abs_vel > 8) {
            shifter = 3;
        } else {
            shifter = 2;
        }

        lara->current.vel.z -= lara->current.vel.z >> shifter;
        if (ABS(lara->current.vel.z) < 4) {
            lara->current.vel.z = 0;
        }

        if (!lara->current.vel.x && !lara->current.vel.z) {
            return;
        }
    }

    lara_item->pos.x += lara->current.vel.x >> 8;
    lara_item->pos.z += lara->current.vel.z >> 8;
    lara->current.active = 0;
    coll->facing = Math_Atan(
        lara_item->pos.z - coll->old_pos.z, lara_item->pos.x - coll->old_pos.x);
    XYZ_32 coll_pos = lara_item->pos;
    coll_pos.y += LARA_HEIGHT_UW / 2;
    Collide_GetCollisionInfo(
        coll, coll_pos, lara_item->room_num, LARA_HEIGHT_UW);

    switch (coll->coll_type) {
    case COLL_FRONT:
        if (lara_item->rot.x > 35 * DEG_1) {
            lara_item->rot.x += 2 * DEG_1;
        } else if (lara_item->rot.x < -35 * DEG_1) {
            lara_item->rot.x -= 2 * DEG_1;
        } else {
            lara_item->fall_speed = 0;
        }
        break;

    case COLL_TOP:
        lara_item->rot.x -= 2 * DEG_1;
        break;

    case COLL_TOP_FRONT:
        lara_item->fall_speed = 0;
        break;

    case COLL_LEFT:
        lara_item->rot.y += 5 * DEG_1;
        break;

    case COLL_RIGHT:
        lara_item->rot.y -= 5 * DEG_1;
        break;
    }

    if (coll->side_mid.floor < 0) {
        Lara_Col_AlignToFloor(lara_item, coll);
    }

    Lara_Col_Shift(coll);
    coll->old_pos = lara_item->pos;
}

static void M_WaterCurrent(COLL_INFO *const coll)
{
    if (g_TRVersion < 3) {
        M_WaterCurrent_TR12(coll);
    } else {
        M_WaterCurrent_TR34(coll);
    }
}

static void M_SoftStaticCollision(COLL_INFO *const coll)
{
    ITEM *const lara_item = Lara_GetItem();
    Room_GetNearbyRooms(
        lara_item->pos, coll->radius + 50, LARA_HEIGHT + 50,
        lara_item->room_num);

    for (int32_t i = 0; i < Room_DrawGetCount(); i++) {
        const ROOM *const room = Room_Get(Room_DrawGetRoom(i));
        for (int32_t j = 0; j < room->num_static_meshes; j++) {
            const STATIC_MESH *const mesh = &room->static_meshes[j];
            const STATIC_OBJECT_3D *const obj =
                Object_Get3DStatic(mesh->static_num);
            if (!obj->collidable || Room_IsStaticShattered(mesh)
                || !XYZ_32_IsNearby(
                    lara_item->pos, mesh->pos, M_STATIC_COLL_DIST)) {
                continue;
            }

            if (Item_TestStatic3DBoundsCollide(mesh, lara_item, coll->radius)) {
                Lara_Col_Static3DPush(mesh, coll);
            }
        }
    }
}

static void M_ObjectCollision(COLL_INFO *const coll)
{
    ITEM *const lara_item = Lara_GetItem();
    LARA_INFO *const lara_info = Lara_GetLaraInfo();
    lara_info->hit_direction = DIR_UNKNOWN;
    lara_item->hit_status = false;
    if (lara_item->hit_points <= 0) {
        return;
    }

    int16_t nearby_rooms[M_MAX_COLL_ROOMS];
    const int32_t room_count = Room_GetAdjoiningRooms(
        lara_item->room_num, nearby_rooms, M_MAX_COLL_ROOMS);

    for (int32_t i = 0; i < room_count; i++) {
        const ROOM *const room = Room_Get(nearby_rooms[i]);
        int16_t item_num = room->item_num;
        while (item_num != NO_ITEM) {
            const ITEM *const item = Item_Get(item_num);
            // The collision routine can destroy the item - need to store the
            // next item beforehand.
            const int16_t next_item_num = item->next_item;

            if (lara_info->water_status == LWS_CHEAT
                && !ObjectFamily_Has(item->object_id, OBJ_FAMILY_PICKUP)
                && !ObjectFamily_Has(item->object_id, OBJ_FAMILY_SWITCH)) {
                goto loop_end;
            }
            if (!item->is_collidable || !item->is_visible) {
                goto loop_end;
            }

            const OBJECT *const obj = Object_Get(item->object_id);
            if (obj->collision_func == nullptr
                || !Item_IsNearby(lara_item, item, M_ITEM_COLL_DIST)) {
                goto loop_end;
            }

            obj->collision_func(item_num, lara_item, coll);

        loop_end:
            item_num = next_item_num;
        }
    }

    if (g_Config.gameplay.enable_soft_statics) {
        M_SoftStaticCollision(coll);
    }

    if (lara_info->hit_effect_count != 0 && lara_info->hit_effect != nullptr
        && coll->enable_hit) {
        const int32_t dx = lara_info->hit_effect->pos.x - lara_item->pos.x;
        const int32_t dz = lara_info->hit_effect->pos.z - lara_item->pos.z;
        Lara_TakeHit(lara_item, dx, dz);
        lara_info->hit_effect_count--;
    }

    if (lara_info->hit_direction < 0) {
        lara_info->hit_frame = 0;
    }
}

static void M_UpdateEnvironment(void)
{
    ITEM *const item = Lara_GetItem();
    LARA_INFO *const lara_info = Lara_GetLaraInfo();
    if (lara_info->extra_anim) {
        return;
    }

    if (Lara_Vehicle_IsMounted()) {
        return;
    }

    const ROOM *const room = Room_Get(item->room_num);
    const int32_t water_depth = Lara_GetWaterDepth(item->pos, item->room_num);
    const int32_t water_height = Room_GetWaterHeight(item->pos, item->room_num);
    const int32_t water_height_diff =
        water_height == NO_HEIGHT ? NO_HEIGHT : item->pos.y - water_height;
    lara_info->water_surface_dist = -water_height_diff;

    if (g_TRVersion >= 3) {
        FX_Water_WadeSplash(item, water_depth);
    } else if (
        g_Config.gameplay.enable_wading
        && lara_info->water_status != LWS_CHEAT) {
        // Create splash if Lara lands in wading height water. TR3+ feature.
        const BOUNDS_16 *const bounds = &Item_GetBestFrame(item)->bounds;
        if (bounds != nullptr && item->pos.y + bounds->min.y <= water_height
            && item->pos.y + bounds->max.y >= water_height
            && item->fall_speed > 0 && water_depth < LARA_SWIM_DEPTH - STEP_L) {
            Spawn_Splash(item);
        }
    }

    switch (lara_info->water_status) {
    case LWS_ABOVE_WATER: {
        if (g_Config.gameplay.enable_wading
            && (water_height_diff == NO_HEIGHT
                || water_height_diff < M_WADE_DEPTH)) {
            break;
        }

        if (water_depth > LARA_SWIM_DEPTH - STEP_L && !room->flags.swamp) {
            if (room->flags.underwater) {
                if (g_Config.gameplay.enable_wading
                    && (item->current_anim_state == LS_U(LS_WALK_BACK)
                        || item->current_anim_state == LS_U(LS_WALK))) {
                    // Previous collision tests will have deemed the walking
                    // state to be valid, so Lara can safely continue the linked
                    // animation into wading depth.
                    lara_info->water_status = LWS_WADE;
                } else {
                    lara_info->air = LARA_MAX_AIR;
                    lara_info->water_status = LWS_UNDERWATER;
                    item->gravity = false;
                    item->pos.y += 100;
                    Lara_UpdateRoomToHeight(0);
                    Sound_StopEffect(SFX_LARA_FALL);
                    if (item->current_anim_state == LS(LS_SWAN_DIVE)) {
                        item->rot.x = -M_DIVE_TILT_MED;
                        item->goal_anim_state = LS(LS_DIVE);
                        Lara_Animate(item);
                        item->fall_speed *= 2;
                    } else if (item->current_anim_state == LS(LS_FAST_DIVE)) {
                        item->rot.x = -M_DIVE_TILT_MAX;
                        item->goal_anim_state = LS(LS_DIVE);
                        Lara_Animate(item);
                        item->fall_speed *= 2;
                    } else {
                        item->rot.x = -M_DIVE_TILT_MED;
                        Item_SwitchToAnim(
                            item, LA(LA_FREEFALL_TO_UNDERWATER), 0);
                        item->current_anim_state = LS(LS_DIVE);
                        item->goal_anim_state = LS(LS_SWIM);
                        item->fall_speed = (item->fall_speed * 3) / 2;
                    }
                    lara_info->head_rot.x = 0;
                    lara_info->head_rot.y = 0;
                    lara_info->torso_rot.x = 0;
                    lara_info->torso_rot.y = 0;
                    Spawn_Splash(item);
                }
            }
        } else if (
            g_Config.gameplay.enable_wading
            && water_height_diff > M_WADE_DEPTH) {
            lara_info->water_status = LWS_WADE;
            if (!item->gravity) {
                item->goal_anim_state = LS(LS_STOP);
            } else if (room->flags.swamp) {
                if (item->current_anim_state == LS(LS_SWAN_DIVE)
                    || item->current_anim_state == LS(LS_FAST_DIVE)) {
                    item->pos.y = water_height + 1000;
                }
                Item_SwitchToAnim(item, LA(LA_WADE), 0);
                item->current_anim_state = LS(LS_WADE);
                item->goal_anim_state = LS(LS_WADE);
            }
        }

        break;
    }

    case LWS_UNDERWATER: {
        if (room->flags.underwater) {
            break;
        }

        if (water_depth == NO_HEIGHT || ABS(water_height_diff) >= STEP_L) {
            lara_info->water_status = LWS_ABOVE_WATER;
            Item_SwitchToAnim(item, LA(LA_FALL_START), 0);
            item->current_anim_state = LS(LS_JUMP_FORWARD);
            item->goal_anim_state = LS(LS_JUMP_FORWARD);
            item->gravity = true;
            item->speed = item->fall_speed / 4;
            item->fall_speed = 0;
            item->rot.x = 0;
            item->rot.z = 0;
            lara_info->head_rot.x = 0;
            lara_info->head_rot.y = 0;
            lara_info->torso_rot.x = 0;
            lara_info->torso_rot.y = 0;
            if (g_TRVersion == 1) {
                lara_info->gun_status = LGS_ARMLESS;
            }
        } else {
            lara_info->water_status = LWS_SURFACE;
            Item_SwitchToAnim(item, LA(LA_UNDERWATER_TO_ONWATER), 0);
            item->current_anim_state = LS(LS_SURF_TREAD);
            item->goal_anim_state = LS(LS_SURF_TREAD);
            item->fall_speed = 0;
            item->pos.y += 1 - water_height_diff;
            item->rot.x = 0;
            item->rot.z = 0;
            lara_info->dive_timer = LARA_DIVE_WAIT + 1;
            lara_info->head_rot.x = 0;
            lara_info->head_rot.y = 0;
            lara_info->torso_rot.x = 0;
            lara_info->torso_rot.y = 0;
            Lara_UpdateRoomToHeight(-LARA_HEIGHT / 2);
            Sound_Effect(SFX_LARA_BREATH, &item->pos, SPM_ALWAYS);
        }
        break;
    }

    case LWS_SURFACE: {
        if (room->flags.underwater) {
            break;
        }

        if (g_Config.gameplay.enable_wading
            && water_height_diff > M_WADE_DEPTH) {
            lara_info->water_status = LWS_WADE;
            Item_SwitchToAnim(item, LA(LA_STAND_IDLE), 0);
            item->current_anim_state = LS(LS_STOP);
            item->goal_anim_state = LS(LS_WADE);
            Item_Animate(item);
            item->fall_speed = 0;
        } else {
            lara_info->water_status = LWS_ABOVE_WATER;
            Item_SwitchToAnim(item, LA(LA_FALL_START), 0);
            item->current_anim_state = LS(LS_JUMP_FORWARD);
            item->goal_anim_state = LS(LS_JUMP_FORWARD);
            item->gravity = true;
            item->speed = item->fall_speed / 4;
            if (g_TRVersion == 1) {
                lara_info->gun_status = LGS_ARMLESS;
            }
        }
        item->rot.x = 0;
        item->rot.z = 0;
        lara_info->head_rot.x = 0;
        lara_info->head_rot.y = 0;
        lara_info->torso_rot.x = 0;
        lara_info->torso_rot.y = 0;
        break;
    }

    case LWS_WADE: {
        g_Camera.target_elevation = CAM_WADE_ELEVATION;

        if (water_height_diff <= M_WADE_DEPTH) {
            lara_info->water_status = LWS_ABOVE_WATER;
            if (item->current_anim_state == LS(LS_WADE)) {
                item->goal_anim_state = LS(LS_RUN);
            }
        } else if (water_height_diff > LARA_SWIM_DEPTH && !room->flags.swamp) {
            lara_info->water_status = LWS_SURFACE;
            item->pos.y += 1 - water_height_diff;

            LARA_ANIMATION_SLOT anim_idx;
            switch (LS_U(item->current_anim_state)) {
            case LS_WALK_BACK:
                item->goal_anim_state = LS(LS_SURF_BACK);
                anim_idx = LA(LA_ONWATER_IDLE_TO_SWIM_BACK);
                break;

            case LS_STEP_RIGHT:
                item->goal_anim_state = LS(LS_SURF_RIGHT);
                anim_idx = LA(LA_ONWATER_SWIM_RIGHT);
                break;

            case LS_STEP_LEFT:
                item->goal_anim_state = LS(LS_SURF_LEFT);
                anim_idx = LA(LA_ONWATER_SWIM_LEFT);
                break;

            default:
                item->goal_anim_state = LS(LS_SURF_SWIM);
                anim_idx = LA(LA_ONWATER_SWIM_FORWARD);
                break;
            }

            item->current_anim_state = item->goal_anim_state;
            Item_SwitchToAnim(item, anim_idx, 0);

            item->rot.z = 0;
            item->rot.x = 0;
            item->gravity = false;
            item->fall_speed = 0;
            lara_info->dive_timer = 0;
            lara_info->torso_rot.y = 0;
            lara_info->torso_rot.x = 0;
            lara_info->head_rot.y = 0;
            lara_info->head_rot.x = 0;
            Lara_UpdateRoomToHeight(-LARA_HEIGHT / 2);
            lara_info->is_crouched = false;
            lara_info->crouching = false;
            if (lara_info->gun_status == LGS_HANDS_BUSY) {
                lara_info->gun_status = LGS_ARMLESS;
            }
        }
        break;
    }

    default:
        break;
    }
}

static void M_UndoRot(int16_t *const rot, const int16_t rate)
{
    if (*rot < -rate) {
        *rot += rate;
    } else if (*rot > rate) {
        *rot -= rate;
    } else {
        *rot = 0;
    }
}

static void M_HandleTrainDeath(ITEM *const item)
{
    const GF_LEVEL *const level = GF_GetCurrentLevel();
    const int32_t ground = level->train_ground;
    if (ground == NO_HEIGHT || item->pos.y < ground
        || Lara_GetLaraInfo()->water_status == LWS_CHEAT
        || g_Config.debug.enable_invulnerability) {
        return;
    }

    const GF_TRAIN_DEATH_CAMERA *const camera = &level->train_death_camera;
    if (item->current_anim_state != LS(LS_DEATH)) {
        if (camera->enabled) {
            XYZ_32 cam_pos = { .x = item->pos.x };
            if (item->pos.z > camera->min_z && item->pos.z < camera->max_z) {
                cam_pos.y = ground + M_TRAIN_CAM_Y_MID;
                cam_pos.z = camera->mid_z;
            } else {
                cam_pos.y = ground + M_TRAIN_CAM_Y_SIDE;
                cam_pos.z = item->pos.z <= camera->min_z ? camera->near_z
                                                         : camera->far_z;
            }
            Camera_UpdateDynamicFixedObject(cam_pos, item->room_num);
            g_Camera.speed = 1;
        }

        Item_SwitchToAnim(item, LA(LA_TRAIN_DEATH), 0);
        item->current_anim_state = LS(LS_DEATH);
        item->goal_anim_state = LS(LS_DEATH);
        item->rot.y = -DEG_90;
        item->gravity = false;
        item->fall_speed = 0;
        item->speed = 0;
    }

    if (camera->enabled && Item_TestAnimEqual(item, LA(LA_TRAIN_DEATH))) {
        g_Camera.num = Camera_GetDynamicFixedObjectIdx();
        g_Camera.type = CAM_FIXED;
        g_Camera.flags = CF_FOLLOW_CENTRE;
    }
}

static void M_HandleAboveWater(COLL_INFO *const coll)
{
    ITEM *const item = Lara_GetItem();
    LARA_INFO *const lara_info = Lara_GetLaraInfo();

    coll->old_pos = item->pos;
    coll->old_anim_state = item->current_anim_state;
    coll->old_anim_num = item->anim_num;
    coll->old_frame_num = item->frame_num;
    coll->radius = LARA_RADIUS;

    coll->lava_is_pit = 0;
    coll->slopes_are_walls = 0;
    coll->slopes_are_pits = 0;
    coll->enable_hit = 1;
    coll->enable_baddie_push = 1;

    // The boat and the RIB do not set gun_status to LGS_HANDS_BUSY because Lara
    // is able to light flares while riding them.
    const bool is_on_a_boat =
        Lara_Vehicle_IsOnType(O_BOAT) || Lara_Vehicle_IsOnType(O_RIB);
    if (lara_info->gun_status == LGS_HANDS_BUSY || is_on_a_boat) {
        uint8_t smoothing_factor = LARA_TORSO_SMOOTHING;
        // In animations where Lara is grabbing quickly onto something from
        // midair, her torso smoothens to neutral less gradually to maintain her
        // movement natural.
        if (Lara_HasAnimation(m_MidairGrabAnims)) {
            smoothing_factor /= 2;
        }
        Lara_SmoothlyRotateMeshTo(
            &lara_info->torso_rot, 0, 0, smoothing_factor);
    }

    Lara_Look_Update();

    const ITEM *const vehicle = Lara_Vehicle_GetItem();
    if (vehicle != nullptr) {
        // TODO: make this Object_Get(…)->control
        switch (vehicle->object_id) {
        case O_SKIDOO_FAST:
            if (Skidoo_Control()) {
                return;
            }
            break;

        case O_QUAD_BIKE:
            if (QuadBike_Control()) {
                return;
            }
            break;

        case O_KAYAK:
            if (Kayak_Control()) {
                return;
            }
            break;

        case O_UPV:
            if (UPV_Control()) {
                return;
            }
            break;

        case O_MOUNTED_GUN:
            if (MountedGun_Control()) {
                coll->enable_hit = false;
                coll->enable_baddie_push = false;
                M_ObjectCollision(coll);
                return;
            }
            break;

        case O_MINE_CART:
            if (MineCart_Control()) {
                return;
            }
            break;

        case O_JEEP:
            Jeep_Control();
            return;

        case O_MOTORBIKE:
            Motorbike_Control();
            return;

        default:
            Gun_Control();
            return;
        }

        if (!Lara_Vehicle_IsMounted()
            && (lara_info->water_status == LWS_UNDERWATER
                || lara_info->water_status == LWS_SURFACE)) {
            // When dismounting an underwater vehicle, do not continue
            // with above-surface control, and instead run relevant
            // underwater or surface routines
            return;
        }
    }

    M_HandleTrainDeath(item);

    lara_info->is_crouched = false;
    Lara_State_Update(item, coll);

    M_UndoRot(&item->rot.x, LARA_LEAN_UNDO);
    M_UndoRot(&item->rot.z, LARA_LEAN_UNDO);
    M_UndoRot(&lara_info->turn_rate, LARA_TURN_UNDO);
    item->rot.y += lara_info->turn_rate;

    Lara_Animate(item);
    const SECTOR *const sector = M_GetCurrentSector();

    if (!lara_info->extra_anim && lara_info->water_status != LWS_CHEAT) {
        M_ObjectCollision(coll);
        if (!Lara_Vehicle_IsMounted() && !lara_info->extra_anim) {
            Lara_Col_Update(item, coll);
        }
    }

    Lara_UpdateRoomToHeight(-LARA_HEIGHT / 2);
    Gun_Control();
    M_TestTriggers(item, sector, coll);
}

static void M_HandleUnderwater(COLL_INFO *const coll)
{
    ITEM *const item = Lara_GetItem();
    LARA_INFO *const lara_info = Lara_GetLaraInfo();

    coll->old_pos = item->pos;
    coll->radius = M_RADIUS_UW;

    coll->bad_pos = NO_BAD_POS;
    coll->bad_neg = -LARA_HEIGHT_UW;
    coll->bad_ceiling = LARA_HEIGHT_UW;

    coll->slopes_are_walls = 0;
    coll->slopes_are_pits = 0;
    coll->lava_is_pit = 0;
    coll->enable_hit = 0;
    coll->enable_baddie_push = 1;

    Lara_Look_Update();
    Lara_State_Update(item, coll);

    if (item->rot.z > M_LEAN_UNDO_UW) {
        item->rot.z -= M_LEAN_UNDO_UW;
    } else if (item->rot.z < -M_LEAN_UNDO_UW) {
        item->rot.z += M_LEAN_UNDO_UW;
    } else {
        item->rot.z = 0;
    }

    if (g_Config.gameplay.enable_tr2_swimming) {
        CLAMP(item->rot.x, -M_DIVE_TILT_MAX, M_DIVE_TILT_MAX);
        CLAMP(item->rot.z, -M_LEAN_MAX_UW, M_LEAN_MAX_UW);

        if (lara_info->turn_rate < -LARA_TURN_UNDO) {
            lara_info->turn_rate += LARA_TURN_UNDO;
        } else if (lara_info->turn_rate > LARA_TURN_UNDO) {
            lara_info->turn_rate -= LARA_TURN_UNDO;
        } else {
            lara_info->turn_rate = 0;
        }
        item->rot.y += lara_info->turn_rate;
    } else {
        CLAMP(item->rot.x, -M_DIVE_TILT_MAX_ALT, M_DIVE_TILT_MAX_ALT);
        CLAMP(item->rot.z, -M_LEAN_MAX_UW, M_LEAN_MAX_UW);
    }

    if (lara_info->current.active && lara_info->water_status != LWS_CHEAT) {
        M_WaterCurrent(coll);
    } else {
        LOT_ClearLOT(&lara_info->lot);
    }

    Lara_Animate(item);
    // The step is taken along the heading first and foreshortened by the
    // pitch after, which is the order the original swims in and the one the
    // recorded demos are played back against.
    const XYZ_32 step =
        XYZ_32_RotateYaw((XYZ_32) { .z = item->fall_speed }, item->rot.y);
    const int32_t foreshorten = Math_Cos(item->rot.x);
    item->pos.x += (foreshorten * (step.x >> 2)) >> W2V_SHIFT;
    item->pos.y -=
        (item->fall_speed * Math_Sin(item->rot.x)) >> (W2V_SHIFT + 2);
    item->pos.z += (foreshorten * (step.z >> 2)) >> W2V_SHIFT;

    const SECTOR *const sector = M_GetCurrentSector();
    if (!lara_info->extra_anim) {
        M_ObjectCollision(coll);
    }

    if (lara_info->water_status == LWS_CHEAT) {
        if (m_OpenDoorsCheatCooldown > 0) {
            m_OpenDoorsCheatCooldown--;
        } else if (g_Input.draw) {
            m_OpenDoorsCheatCooldown = LOGIC_FPS;
            Lara_Cheat_OpenNearestDoor();
        }
    }

    if (!Lara_Vehicle_IsMounted() && !lara_info->extra_anim) {
        Lara_Col_Update(item, coll);
    }

    Lara_UpdateRoomToHeight(0);
    Gun_Control();
    M_TestTriggers(item, sector, coll);
}

static void M_HandleSurface(COLL_INFO *const coll)
{
    ITEM *const item = Lara_GetItem();
    LARA_INFO *const lara_info = Lara_GetLaraInfo();
    g_Camera.target_elevation = CAM_WADE_ELEVATION;

    coll->old_pos = item->pos;
    coll->radius = M_RADIUS_SURF;

    coll->bad_pos = NO_BAD_POS;
    coll->bad_neg = g_TRVersion == 1 ? -100 : -STEP_L / 2;
    coll->bad_ceiling = 100;

    coll->slopes_are_walls = 0;
    coll->slopes_are_pits = 0;
    coll->lava_is_pit = 0;
    coll->enable_hit = 0;
    coll->enable_baddie_push = 0;

    Lara_Look_Update();
    Lara_State_Update(item, coll);

    if (item->rot.z > M_LEAN_UNDO_SURF) {
        item->rot.z -= M_LEAN_UNDO_SURF;
    } else if (item->rot.z < -M_LEAN_UNDO_SURF) {
        item->rot.z += M_LEAN_UNDO_SURF;
    } else {
        item->rot.z = 0;
    }

    if (lara_info->current.active && lara_info->water_status != LWS_CHEAT) {
        M_WaterCurrent(coll);
    } else {
        LOT_ClearLOT(&lara_info->lot);
    }

    Lara_Animate(item);
    const XYZ_32 step = XYZ_32_RotateYaw(
        (XYZ_32) { .z = item->fall_speed }, lara_info->move_angle);
    item->pos.x += step.x >> 2;
    item->pos.z += step.z >> 2;

    const SECTOR *const sector = M_GetCurrentSector();

    M_ObjectCollision(coll);
    if (!Lara_Vehicle_IsMounted() && !lara_info->extra_anim) {
        Lara_Col_Update(item, coll);
    }

    Lara_UpdateRoomToHeight(100);
    Gun_Control();
    M_TestTriggers(item, sector, coll);
}

static void M_HandleExposure(void)
{
    const ITEM *const lara_item = Lara_GetItem();
    LARA_INFO *const lara_info = Lara_GetLaraInfo();

    // Widened, so a rule set to either extreme moves the timer to the end of
    // its range rather than around it.
    int32_t timer = lara_info->exposure_timer;
    if (lara_info->water_status == LWS_CHEAT) {
        timer = g_Rules.exposure.max;
    } else if (Room_Get(lara_item->room_num)->flags.damaging) {
        switch (lara_info->water_status) {
        case LWS_ABOVE_WATER:
        case LWS_WADE:
            timer -= g_Rules.exposure.drain_land;
            break;
        case LWS_UNDERWATER:
        case LWS_SURFACE:
            timer -= g_Rules.exposure.drain_water;
            break;
        default:
            break;
        }
    } else {
        timer += g_Rules.exposure.recovery;
    }
    CLAMP(timer, -1, g_Rules.exposure.max);
    lara_info->exposure_timer = timer;

    if (lara_info->exposure_timer < 0) {
        Lara_TakeDamage(g_Rules.exposure.damage, false);
    }
}

static void M_HandleEnvironment(void)
{
    ITEM *const item = Lara_GetItem();
    LARA_INFO *const lara_info = Lara_GetLaraInfo();
    COLL_INFO coll = {};

    if (item->current_anim_state != LS(LS_SPRINT)) {
        lara_info->sprint_timer++;
        CLAMPG(lara_info->sprint_timer, LARA_MAX_SPRINT);
    }
    if (item->current_anim_state != LS(LS_STOP)
        && item->current_anim_state != LS(LS_POSE)) {
        lara_info->idle_timer = 0;
    }

    switch (lara_info->water_status) {
    case LWS_ABOVE_WATER:
    case LWS_WADE: {
        const ROOM *const room = Room_Get(item->room_num);
        if (room->flags.swamp && lara_info->water_surface_dist < -775) {
            if (item->hit_points >= 0) {
                lara_info->air -= 6;
                if (lara_info->air < 0) {
                    lara_info->air = -1;
                    Lara_TakeDamage(M_SWAMP_DAMAGE, false);
                }
            }
        } else if (!Lara_Vehicle_IsOnType(O_UPV) && item->hit_points >= 0) {
            // TODO: make option for air replenish mode
            lara_info->air += g_TRVersion >= 3 ? 10 : LARA_MAX_AIR;
            CLAMPG(lara_info->air, LARA_MAX_AIR);
        }
        M_HandleAboveWater(&coll);
        break;
    }

    case LWS_UNDERWATER:
        if (item->hit_points >= 0) {
            lara_info->air--;
            if (lara_info->air < 0) {
                lara_info->air = -1;
                Lara_TakeDamage(M_UW_DAMAGE, false);
            }
        }
        M_HandleUnderwater(&coll);
        break;

    case LWS_SURFACE:
        if (item->hit_points >= 0) {
            lara_info->air += 10;
            CLAMPG(lara_info->air, LARA_MAX_AIR);
        }
        M_HandleSurface(&coll);
        break;

    case LWS_CHEAT:
        item->hit_points = LARA_MAX_HITPOINTS;
        Lara_Poison_Reset();
        lara_info->death_timer = 0;
        M_HandleUnderwater(&coll);
        if (g_InputDB.slow && !g_Input.look && !g_Input.fly_cheat) {
            Lara_Cheat_ExitFlyMode();
        }
        break;

    default:
        break;
    }

    M_HandleExposure();
}

static void M_HandleStartState(const LARA_EXTRA_STATE start_state)
{
    ITEM *const lara_item = Lara_GetItem();
    LARA_INFO *const lara_info = Lara_GetLaraInfo();
    const XYZ_16 old_rot = lara_item->rot;

    lara_info->water_status = LWS_ABOVE_WATER;
    Lara_SwitchToExtraState(start_state);
    if (g_Config.gameplay.enable_cinematics) {
        Camera_InvokeCinematic(lara_item, 0, 0);
        return;
    }

    // Skip the starting cinematic, but force animation control to play out to
    // honour extra state specifics.
    COLL_INFO coll = {};
    do {
        Lara_State_Update(lara_item, &coll);
        Lara_Animate(lara_item);
    } while (lara_info->extra_anim);
    lara_item->rot = old_rot;
}

static void M_CalculateDistanceTravelled(
    const ITEM *const item, LARA_INFO *const lara)
{
    // Performing certain glitches can cause Lara to travel enormous distances
    // in the Y direction. Thwart this to avoid overflows and inaccurate stats.
    XYZ_32 pos = item->pos;
    if (pos.y <= NO_HEIGHT || pos.y > MAX_HEIGHT) {
        pos.y = lara->last_pos.y;
    }

    Stats_AddDistanceTravelled(pos, lara->last_pos);
    lara->last_pos = pos;
}

void Lara_Control_Initialise(
    const GF_LEVEL_TYPE level_type, const LARA_EXTRA_STATE start_state)
{
    if ((level_type == GFL_NORMAL || level_type == GFL_BONUS)
        && start_state != LS_EXTRA_BREATH) {
        M_HandleStartState(start_state);
        return;
    }
    Lara_Control_SelectEnvironment();
}

void Lara_Control_SelectEnvironment(void)
{
    ITEM *const lara_item = Lara_GetItem();
    LARA_INFO *const lara_info = Lara_GetLaraInfo();

    lara_info->water_status = LWS_ABOVE_WATER;
    LARA_ANIMATION_ID goal_anim = LA_STAND_STILL;

    const ROOM *const room = Room_Get(lara_item->room_num);
    if (room->flags.underwater) {
        const int32_t water_depth =
            Lara_GetWaterDepth(lara_item->pos, lara_item->room_num);
        const int32_t water_height = Room_GetWaterHeightEx(
            lara_item->pos, lara_item->room_num,
            (ROOM_WATER_HEIGHT_ARGS) {
                .fix_tilts = true,
                .require_air_above = true,
            });
        const int32_t water_height_diff = water_height == NO_HEIGHT
            ? NO_HEIGHT
            : lara_item->pos.y - water_height;
        if (water_height == NO_HEIGHT || water_depth > LARA_SWIM_DEPTH
            || !g_Config.gameplay.enable_wading) {
            if (water_height == NO_HEIGHT || water_height_diff >= STEP_L) {
                lara_info->water_status = LWS_UNDERWATER;
                if (Lara_HasState(m_StartSwimStates)) {
                    return;
                }
                goal_anim = LA_UNDERWATER_IDLE;
            } else {
                lara_info->water_status = LWS_SURFACE;
                lara_item->pos.y = 1 + water_height;
                goal_anim = LA_ONWATER_IDLE;
            }
            goto finish;
        } else if (
            g_Config.gameplay.enable_wading
            && water_height_diff > M_WADE_DEPTH) {
            lara_info->water_status = LWS_WADE;
        }
    }

    if (room->flags.swamp) {
        lara_info->water_status = LWS_WADE;
    } else if (g_Config.gameplay.enable_crawling) {
        int16_t room_num = lara_item->room_num;
        const SECTOR *const sector = Room_GetSector(lara_item->pos, &room_num);
        const int32_t height = Room_GetHeight(sector, lara_item->pos);
        const int32_t ceiling = Room_GetCeiling(sector, lara_item->pos);
        if (height != NO_HEIGHT && height - ceiling < LARA_HEIGHT) {
            goal_anim = LA_CROUCH_IDLE;
            lara_item->pos.y = height;
        }
    }

finish:
    if (goal_anim != LA_U(Item_GetRelativeAnim(lara_item))) {
        Item_SwitchToAnim(lara_item, LA(goal_anim), 0);
        const ANIM *const anim = Item_GetAnim(lara_item);
        lara_item->current_anim_state = anim->current_anim_state;
        lara_item->goal_anim_state = anim->current_anim_state;
    }
}

void Lara_Control(void)
{
    ITEM *const item = Lara_GetItem();
    LARA_INFO *const lara_info = Lara_GetLaraInfo();

    if (Lara_IsControllable()) {
        Waypoint_ClearPad();
    }

    const int32_t time4 = (int32_t)Output_GetTimeInGame() * 4;
    Lara_Poison_Tick();
    if (lara_info->blind_timer > 0) {
        lara_info->blind_timer--;
    }
    if (lara_info->electric != 0) {
        if (lara_info->electric < 16) {
            lara_info->electric++;
        }
        Lara_Electricity_UpdatePoints();
        Lara_Electricity_EmitLight();
    }

    if (lara_info->has_fired && (time4 & 0x7F) == 0) {
        Creature_AlertNearbyGuards(item);
        lara_info->has_fired = false;
    }

    if (item->hit_points > 0 && g_Config.debug.enable_invulnerability) {
        item->hit_points = LARA_MAX_HITPOINTS;
        Lara_Poison_Reset();
    }

    M_Cheat();

    if (lara_info->interact_target.is_moving
        && lara_info->interact_target.move_count++ > M_MOVE_TIMEOUT) {
        lara_info->interact_target.is_moving = false;
        lara_info->gun_status = LGS_ARMLESS;
    }

    if (Lara_Interact_IsGlitchy() && lara_info->gun_status == LGS_HANDS_BUSY
        && item->current_anim_state == LS(LS_STOP)
        && item->goal_anim_state == LS(LS_STOP)
        && Item_GetRelativeAnim(item) == LA(LA_STAND_IDLE) && !item->gravity) {
        lara_info->gun_status = LGS_ARMLESS;
    }

    M_UpdateEnvironment();

    if (item->hit_points <= 0) {
        item->hit_points = -1;
        if (Game_IsInGym()) {
            Gym_SetInventoryOpenEnabled(true);
        }
        if (lara_info->death_timer == 0) {
            if (!g_Config.audio.enable_music_on_death) {
                Music_Stop();
            }
            Stats_AddDeath();
        }
        lara_info->death_timer++;
        lara_info->target = nullptr;

        if (item->trigger.spent) {
            lara_info->death_timer++;
            return;
        }
    } else if (Room_IsAbyssHeight(item->pos.y)) {
        Lara_Kill();
        lara_info->death_timer = 9 * LOGIC_FPS;
    }

    Camera_MoveManual();
    M_HandleEnvironment();
    Lara_Breath_Control(item);
    M_CalculateDistanceTravelled(item, lara_info);
}
