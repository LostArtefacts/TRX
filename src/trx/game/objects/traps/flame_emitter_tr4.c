// TR4 flame emitters.
//
// These map two Core Design objects whose behaviour is heavily overloaded on
// the OCB (trigger_flags): a single object slot switches between fire and
// several unrelated jobs. Only the fire and the electric arcs are ported
// here; the rest is left as TODOs so the mess stays contained and visible.
//
// O_FLAME_EMITTER_TR4_GROUND (Core FLAME_EMITTER):
//   OCB >= 0 : big static ground/brazier fire (ported). Also drives the library
//              puzzle "is it lit" table in the original (not ported).
//   OCB <  0 : a super-jet flame. The low three bits of -OCB pick the kind: 2
//              and 7 shoot a steady jet, 1 shoots an upright jet, and the
//              rest pulse. 7 also moves the emitter two sectors off its
//              wall. The rest of -OCB, divided by 8, lengthens each pulse.
//
// O_FLAME_EMITTER_TR4_WALL (Core FLAME_EMITTER2):
//   OCB 0/1/123 : wall flame, size from the OCB, fade from the fade of the
//                 emitter, which the air element puzzle sets.
//   OCB 2       : a fuse flame that drifts away from the wall along the
//                 floor. Once it enters an underwater room (the oily water),
//                 it flashes the screen orange and removes itself.
//   OCB <  0    : a flip-map trigger, not a flame at all (not ported).
//
// O_FLAME_EMITTER_TR4_SPREAD (Core FLAME_EMITTER3):
//   OCB 0   : small flames that flicker across one sector (ported).
//   OCB != 0: electric arcs (ported). Every one crackles with short sparks.
//             OCB 2 and 4 also strike a point two sectors behind the emitter.
//             OCB 3 and above also strike the ANIMATING3 items that share the
//             OCB, and the one with OCB 0, in turn.
//
// The ground and wall emitters are also torch-lighting targets: Lara lights
// her torch from a burning one, and lights an unlit one with her burning torch.

#include <trx/game/objects/traps/flame_emitter_tr4.h>

#include <trx/config.h>
#include <trx/core/json/util/read_io.h>
#include <trx/core/json/util/write_io.h>
#include <trx/core/math.h>
#include <trx/debug.h>
#include <trx/game/collision.h>
#include <trx/game/fx/fire.h>
#include <trx/game/fx/lightning.h>
#include <trx/game/gun.h>
#include <trx/game/items.h>
#include <trx/game/lara.h>
#include <trx/game/objects.h>
#include <trx/game/output.h>
#include <trx/game/output/flash.h>
#include <trx/game/output/lights.h>
#include <trx/game/random.h>
#include <trx/game/rooms.h>
#include <trx/game/sound.h>
#include <trx/game/sparks.h>

#define M_IGNITE_DISTANCE 600
#define M_IGNITE_DISTANCE_SQR 0x40000
#define M_SPREAD_BURN_DISTANCE_SQR 202500
#define M_SPREAD_BURN_DAMAGE 5
#define M_FUSE_SPEED_SHIFT 11
#define M_FUSE_FLAME_LIFT 32
#define M_FUSE_FLASH_COLOR ((RGB_888) { .r = 255, .g = 128, .b = 0 })
#define M_JET_PULSE_FRAMES_BASE 90
#define M_JET_PULSE_FRAMES_RANGE 0x3F
#define M_JET_FIRE_MAX 256
#define M_JET_FIRE_STEP 8
#define M_JET_REACH_MIN (-8192)
#define M_JET_REACH_STEP 512
#define M_JET_INITIAL_PUSH 512
#define M_ARC_REACH (WALL_L * 2)
#define M_ARC_SPARK_SPREAD 0x1FF
#define M_ARC_SIZE 32
#define M_ARC_GLOW 64
#define M_ARC_BEHIND_SEGMENTS 3
#define M_ARC_TARGET_SEGMENTS 5
#define M_ARC_SPARK_SEGMENTS 3
#define M_ARC_LIFE 24
#define M_ARC_LONG_LIFE 32
#define M_ARC_TARGET_COUNT 2

typedef enum {
    M_OCB_ARC_BEHIND_1 = 2,
    M_OCB_ARC_BEHIND_2 = 4,
    // Applies to this OCB and all above it.
    M_OCB_ARC_TARGETS = 3,
} M_OCB;

typedef struct {
    // How many frames the jet still shoots, and how many frames it waits
    // before the next pulse.
    int16_t pulse_left;
    int16_t pulse_wait;
    // The height of the flame at the base, and the reach of the jet.
    int16_t fire;
    int16_t reach;
    // Counts frames, to alternate the deadly particles and the spread of the
    // steady jet.
    int32_t counter;
} M_GROUND_PRIV;

typedef struct {
    int16_t timer;
    int16_t offsets;
    bool second;
    // The ANIMATING3 items that the arcs strike in turn: the one that shares
    // the OCB of the emitter, and the one with OCB 0.
    int16_t arc_target_nums[M_ARC_TARGET_COUNT];
} M_SPREAD_PRIV;

typedef struct {
    int32_t fade;
} M_WALL_PRIV;

static const uint8_t m_SpreadOffsets[16][2] = {
    { 9, 9 },   { 24, 9 },  { 40, 9 },  { 55, 9 },  { 9, 24 },  { 24, 24 },
    { 40, 24 }, { 55, 24 }, { 9, 40 },  { 24, 40 }, { 40, 40 }, { 55, 40 },
    { 9, 55 },  { 24, 55 }, { 40, 55 }, { 55, 55 },
};

static int32_t M_GetOCB(const ITEM *const item)
{
    TRX_VALUE value = {};
    if (!ObjectProperty_GetItemValue(item, "ocb", &value)
        || value.type != TVT_S32) {
        return 0;
    }
    return value.as_int;
}

static void M_BurnLaraIfNear(const ITEM *const item)
{
    const LARA_INFO *const lara = Lara_GetLaraInfo();
    if (lara->burn || !Lara_IsNearItem(&item->pos, M_IGNITE_DISTANCE)) {
        return;
    }

    const ITEM *const lara_item = Lara_GetItem();
    const int32_t dx = lara_item->pos.x - item->pos.x;
    const int32_t dz = lara_item->pos.z - item->pos.z;
    if (SQUARE(dx) + SQUARE(dz) < M_IGNITE_DISTANCE_SQR) {
        Lara_CatchFire();
    }
}

static void M_Light(const XYZ_32 pos, const int32_t falloff, const int32_t fade)
{
    if (!g_Config.visuals.enable_fire_lighting) {
        return;
    }
    uint8_t r = (Random_GetControl() & 0x3F) + 192;
    uint8_t g = (Random_GetControl() & 0x1F) + 96;
    if (fade != 0) {
        r = (r * fade) >> 8;
        g = (g * fade) >> 8;
    }
    Output_AddDynamicLightRGB(pos, falloff, (RGB_888) { r, g, 0 });
}

static void M_InitialiseGround(const int16_t item_num)
{
    ITEM *const item = Item_Get(item_num);
    const int32_t ocb = M_GetOCB(item);
    if (ocb >= 0) {
        return;
    }

    M_GROUND_PRIV *const p = item->priv;
    p->pulse_left = (Random_GetControl() & M_JET_PULSE_FRAMES_RANGE)
        + M_JET_PULSE_FRAMES_BASE;
    p->fire = M_JET_FIRE_MAX;

    if ((-ocb & 7) != 7) {
        return;
    }
    switch (item->rot.y) {
    case 0:
        item->pos.z += M_JET_INITIAL_PUSH;
        break;
    case DEG_90:
        item->pos.x += M_JET_INITIAL_PUSH;
        break;
    case -DEG_180:
        item->pos.z -= M_JET_INITIAL_PUSH;
        break;
    case -DEG_90:
        item->pos.x -= M_JET_INITIAL_PUSH;
        break;
    default:
        break;
    }
}

static void M_ShootJet(
    const ITEM *const item, M_GROUND_PRIV *const p, const int32_t y_vel)
{
    Sound_Effect(SFX_FLAME_EMITTER, &item->pos, SPM_NORMAL);
    const bool is_deadly = (p->counter & 1) != 0;
    const int32_t spread = -256 - ((3072 * p->counter) & 0x1C00);
    Sparks_TriggerSuperJetFlame(
        item->pos, item->rot.y, y_vel == 0 ? spread : y_vel,
        (-M_GetOCB(item) & 7) == 1, is_deadly);
}

static void M_ControlJet(ITEM *const item)
{
    M_GROUND_PRIV *const p = item->priv;
    const int32_t ocb = M_GetOCB(item);
    p->counter++;

    int32_t light_falloff = 10;
    if ((-ocb & 7) == 2 || (-ocb & 7) == 7) {
        M_ShootJet(item, p, 0);
        light_falloff = (Random_GetControl() & 3) + 20;
    } else {
        if (p->pulse_left != 0) {
            if (p->reach != 0) {
                p->reach -= p->reach >> 2;
            }
            if (p->fire < M_JET_FIRE_MAX) {
                p->fire += M_JET_FIRE_STEP;
            }
            p->pulse_left--;
            if (p->pulse_left == 0) {
                p->pulse_wait = (Random_GetControl() & 0x3F) + 150;
            }
        } else {
            p->pulse_wait--;
            if (p->pulse_wait == 0) {
                const int32_t scale = -ocb >> 3;
                p->pulse_left = scale != 0
                    ? (Random_GetControl() & 0x1F) + 30 * scale
                    : (Random_GetControl() & 0x3F) + 60;
            }
            if (p->fire != 0) {
                p->fire -= M_JET_FIRE_STEP;
            }
            if (p->reach > M_JET_REACH_MIN) {
                p->reach -= M_JET_REACH_STEP;
            }
        }

        if (p->fire != 0) {
            FX_Fire_Add(item->pos, 0, item->room_num, p->fire & 0xFF);
        }
        if (p->reach != 0) {
            M_ShootJet(item, p, p->reach > M_JET_REACH_MIN ? p->reach : 0);
            light_falloff = (-p->reach >> 10) - (Random_GetControl() & 1) + 16;
        } else {
            light_falloff = 10 - (Random_GetControl() & 1);
        }
    }

    M_Light(item->pos, light_falloff, 0);
    Sound_Effect(SFX_LOOP_FOR_SMALL_FIRES, &item->pos, SPM_NORMAL);
}

static void M_ControlGround(const int16_t item_num)
{
    ITEM *const item = Item_Get(item_num);
    if (!Item_IsTriggerActive(item)) {
        return;
    }

    if (M_GetOCB(item) < 0) {
        M_ControlJet(item);
        return;
    }

    FX_Fire_Add(item->pos, 2, item->room_num, 0);
    M_Light(item->pos, 16 - (Random_GetControl() & 1), 0);
    Sound_Effect(SFX_LOOP_FOR_SMALL_FIRES, &item->pos, SPM_NORMAL);
    M_BurnLaraIfNear(item);
}

static void M_InitialiseWall(const int16_t item_num)
{
    ITEM *const item = Item_Get(item_num);
    item->pos.y -= 64;

    const int32_t ocb = M_GetOCB(item);
    if (ocb == 123) {
        return;
    }

    // Push the flame off the wall it faces.
    const int32_t offset = ocb == 2 ? 80 : 256;
    switch (item->rot.y) {
    case 0:
        item->pos.z += offset;
        break;
    case DEG_90:
        item->pos.x += offset;
        break;
    case -DEG_180:
        item->pos.z -= offset;
        break;
    case -DEG_90:
        item->pos.x -= offset;
        break;
    default:
        break;
    }
}

static bool M_DriftFuse(const int16_t item_num, ITEM *const item)
{
    item->pos.x += Math_Sin(item->rot.y + DEG_180) >> M_FUSE_SPEED_SHIFT;
    item->pos.z += Math_Cos(item->rot.y + DEG_180) >> M_FUSE_SPEED_SHIFT;

    int16_t room_num = item->room_num;
    const SECTOR *const sector = Room_GetSector(item->pos, &room_num);
    if (Room_Get(room_num)->flags.underwater) {
        Output_Flash_Trigger(M_FUSE_FLASH_COLOR);
        Item_Destroy(item_num);
        return false;
    }

    if (item->room_num != room_num) {
        Item_UpdateRoom(item_num, room_num);
    }
    item->pos.y = Room_GetHeight(sector, item->pos);
    if (((int32_t)Output_GetTimeInGame() & 1) != 0) {
        Sparks_TriggerFireFlame(
            (XYZ_32) {
                .x = item->pos.x,
                .y = item->pos.y - M_FUSE_FLAME_LIFT,
                .z = item->pos.z,
            },
            -1, 1);
    }
    return true;
}

static void M_ControlWall(const int16_t item_num)
{
    ITEM *const item = Item_Get(item_num);
    if (!Item_IsTriggerActive(item)) {
        return;
    }

    const M_WALL_PRIV *const p = item->priv;
    const int32_t ocb = M_GetOCB(item);
    if (ocb < 0) {
        // TODO: flip-map trigger (not a flame), not ported.
        return;
    }

    if (ocb != 2) {
        int32_t size = ocb == 123 ? 1 : 1 - ocb;
        CLAMP(size, 0, 2);
        FX_Fire_Add(item->pos, size, item->room_num, p->fade);
    }

    if (ocb == 0 || ocb == 2) {
        M_Light(item->pos, 10, p->fade);
    }
    if (ocb == 2 && !M_DriftFuse(item_num, item)) {
        return;
    }
    Sound_Effect(SFX_LOOP_FOR_SMALL_FIRES, &item->pos, SPM_NORMAL);
}

static void M_BurnLaraInSpread(const ITEM *const item)
{
    const LARA_INFO *const lara = Lara_GetLaraInfo();
    if (lara->burn || !Lara_IsNearItem(&item->pos, M_IGNITE_DISTANCE)) {
        return;
    }

    Lara_TakeDamage(M_SPREAD_BURN_DAMAGE, true);
    const ITEM *const lara_item = Lara_GetItem();
    const int32_t dx = lara_item->pos.x - item->pos.x;
    const int32_t dz = lara_item->pos.z - item->pos.z;
    if (SQUARE(dx) + SQUARE(dz) < M_SPREAD_BURN_DISTANCE_SQR) {
        Lara_CatchFire();
    }
}

static void M_InitialiseSpread(const int16_t item_num)
{
    ITEM *const item = Item_Get(item_num);
    M_SPREAD_PRIV *const p = item->priv;
    p->arc_target_nums[0] = NO_ITEM;
    p->arc_target_nums[1] = NO_ITEM;

    const int32_t ocb = M_GetOCB(item);
    if (ocb < M_OCB_ARC_TARGETS) {
        return;
    }

    for (int16_t i = 0; i < Item_GetLevelCount(); i++) {
        const ITEM *const other = Item_Get(i);
        if (other->object_id != O_ANIMATING_3) {
            continue;
        }
        const int32_t other_ocb = M_GetOCB(other);
        if (other_ocb == ocb) {
            p->arc_target_nums[0] = i;
        } else if (other_ocb == 0) {
            p->arc_target_nums[1] = i;
        }
    }
}

static void M_CreateArc(
    const XYZ_32 src, const XYZ_32 dst, const RGB_888 color,
    const uint8_t segments)
{
    if ((Random_GetControl() & 3) == 0) {
        FX_Lightning_Create(&(FX_LIGHTNING_SETUP) {
            .src = src,
            .dst = dst,
            .variation = (Random_GetControl() & 0x1F) + 96,
            .color = color,
            .life = M_ARC_LONG_LIFE,
            .size = M_ARC_SIZE,
            .segments = segments,
            .flags = FX_LIGHTNING_F_CURVED,
        });
    } else {
        FX_Lightning_Create(&(FX_LIGHTNING_SETUP) {
            .src = src,
            .dst = dst,
            .variation = (Random_GetControl() & 0x1F) + 64,
            .color = color,
            .life = M_ARC_LIFE,
            .size = M_ARC_SIZE,
            .segments = segments,
            .flags = FX_LIGHTNING_F_NONE,
        });
    }
}

static void M_ControlArcs(const ITEM *const item, const int32_t ocb)
{
    const M_SPREAD_PRIV *const p = item->priv;
    Sound_Effect(SFX_ELECTRIC_ARCING_LOOP, &item->pos, SPM_NORMAL);
    const uint8_t g = (Random_GetControl() & 0x3F) + 192;
    const uint8_t b = (Random_GetControl() & 0x3F) + 192;
    const RGB_888 color = { .r = 0, .g = g, .b = b };
    const int32_t counter = (int32_t)Output_GetTimeInGame();

    if ((counter & 3) == 0
        && (ocb == M_OCB_ARC_BEHIND_1 || ocb == M_OCB_ARC_BEHIND_2)) {
        const XYZ_32 dst =
            XYZ_32_OffsetYaw(item->pos, item->rot.y - DEG_180, M_ARC_REACH);
        M_CreateArc(item->pos, dst, color, M_ARC_BEHIND_SEGMENTS);
    }

    const int16_t target_num = p->arc_target_nums[(counter >> 2) & 1];
    if (ocb >= M_OCB_ARC_TARGETS && (counter & 1) == 0
        && target_num != NO_ITEM) {
        const ITEM *const target = Item_Get(target_num);
        XYZ_32 dst = { .x = 0, .y = -64, .z = 20 };
        Collide_GetJointAbsPosition(target, &dst, 0);
        if ((counter & 3) == 0) {
            M_CreateArc(item->pos, dst, color, M_ARC_TARGET_SEGMENTS);
        }
        if (ocb != M_OCB_ARC_TARGETS || M_GetOCB(target) != 0) {
            FX_Lightning_CreateGlow(dst, color, M_ARC_GLOW);
        }
    }

    if ((counter & 3) == 2) {
        XYZ_32 dst = item->pos;
        dst.x += (Random_GetControl() & M_ARC_SPARK_SPREAD)
            - (M_ARC_SPARK_SPREAD + 1) / 2;
        dst.y += (Random_GetControl() & M_ARC_SPARK_SPREAD)
            - (M_ARC_SPARK_SPREAD + 1) / 2;
        dst.z += (Random_GetControl() & M_ARC_SPARK_SPREAD)
            - (M_ARC_SPARK_SPREAD + 1) / 2;
        FX_Lightning_Create(&(FX_LIGHTNING_SETUP) {
            .src = item->pos,
            .dst = dst,
            .variation = (Random_GetControl() & 0xF) + 16,
            .color = color,
            .life = M_ARC_LIFE,
            .size = M_ARC_SIZE,
            .segments = M_ARC_SPARK_SEGMENTS,
            .flags = FX_LIGHTNING_F_CURVED | FX_LIGHTNING_F_MOVING_END,
        });
        FX_Lightning_CreateGlow(item->pos, color, M_ARC_GLOW);
    }
}

static void M_ControlSpread(const int16_t item_num)
{
    ITEM *const item = Item_Get(item_num);
    if (!Item_IsTriggerActive(item)) {
        return;
    }

    const int32_t ocb = M_GetOCB(item);
    if (ocb != 0) {
        M_ControlArcs(item, ocb);
        return;
    }

    M_SPREAD_PRIV *const p = item->priv;
    if (p->timer == 0) {
        p->timer = (Random_GetControl() & 3) + 8;
        const int16_t offsets = Random_GetControl() & 0x3F;
        p->offsets = offsets == p->offsets ? (offsets + 13) & 0x3F : offsets;
    } else {
        p->timer--;
    }

    const int32_t idx = p->second ? (p->offsets >> 3) + 8 : p->offsets & 7;
    p->second = !p->second;
    const XYZ_32 pos = {
        .x = item->pos.x + 16 * (m_SpreadOffsets[idx][0] - 32),
        .y = item->pos.y,
        .z = item->pos.z + 16 * (m_SpreadOffsets[idx][1] - 32),
    };
    Sparks_TriggerFireFlame(pos, -1, 2);
    // The original adds its light at the flame offset rather than at the
    // flame, which puts it near the world origin, so these fires cast no
    // light.
    Sound_Effect(SFX_LOOP_FOR_SMALL_FIRES, &item->pos, SPM_NORMAL);
    M_BurnLaraInSpread(item);
}

static RESULT M_LoadGroundPriv(ITEM *const item, JSON_READ_IO *const io)
{
    M_GROUND_PRIV *const p = item->priv;
    SHOULD(JSON_READ(io, "pulse_left", &p->pulse_left));
    SHOULD(JSON_READ(io, "pulse_wait", &p->pulse_wait));
    SHOULD(JSON_READ(io, "fire", &p->fire));
    SHOULD(JSON_READ(io, "reach", &p->reach));
    SHOULD(JSON_READ(io, "counter", &p->counter));
    return OK;
}

static void M_SaveGroundPriv(const ITEM *const item, JSON_WRITE_IO *const io)
{
    const M_GROUND_PRIV *const p = item->priv;
    JSONW_WRITE(io, "pulse_left", p->pulse_left);
    JSONW_WRITE(io, "pulse_wait", p->pulse_wait);
    JSONW_WRITE(io, "fire", p->fire);
    JSONW_WRITE(io, "reach", p->reach);
    JSONW_WRITE(io, "counter", p->counter);
}

static void M_SetupGround(OBJECT *const obj)
{
    obj->initialise_func = M_InitialiseGround;
    obj->priv_size = sizeof(M_GROUND_PRIV);
    obj->priv_load_func = M_LoadGroundPriv;
    obj->priv_save_func = M_SaveGroundPriv;
    obj->control_func = M_ControlGround;
    obj->collision_func = Gun_Torch_FireCollision;
    obj->draw_func = nullptr;
    obj->save_flags = true;
}

static RESULT M_LoadWallPriv(ITEM *const item, JSON_READ_IO *const io)
{
    M_WALL_PRIV *const p = item->priv;
    SHOULD(JSON_READ(io, "fade", &p->fade));
    return OK;
}

static void M_SaveWallPriv(const ITEM *const item, JSON_WRITE_IO *const io)
{
    const M_WALL_PRIV *const p = item->priv;
    JSONW_WRITE(io, "fade", p->fade);
}

static void M_SetupWall(OBJECT *const obj)
{
    obj->priv_size = sizeof(M_WALL_PRIV);
    obj->priv_load_func = M_LoadWallPriv;
    obj->priv_save_func = M_SaveWallPriv;
    obj->initialise_func = M_InitialiseWall;
    obj->control_func = M_ControlWall;
    obj->collision_func = Gun_Torch_FireCollision;
    obj->draw_func = nullptr;
    obj->save_flags = true;
    obj->save_position = true;
}

static void M_SetupSpread(OBJECT *const obj)
{
    obj->initialise_func = M_InitialiseSpread;
    obj->control_func = M_ControlSpread;
    obj->draw_func = nullptr;
    obj->save_flags = true;
    obj->priv_size = sizeof(M_SPREAD_PRIV);
}

void FlameEmitterTR4_SetFade(ITEM *const item, const int32_t fade)
{
    ASSERT(item->object_id == O_FLAME_EMITTER_TR4_WALL);
    M_WALL_PRIV *const p = item->priv;
    p->fade = fade;
}

REGISTER_OBJECT(O_FLAME_EMITTER_TR4_GROUND, M_SetupGround)
REGISTER_OBJECT(O_FLAME_EMITTER_TR4_WALL, M_SetupWall)
REGISTER_OBJECT(O_FLAME_EMITTER_TR4_SPREAD, M_SetupSpread)
