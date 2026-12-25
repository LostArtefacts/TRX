#include <trx/config.h>
#include <trx/core/json/util/read_io.h>
#include <trx/core/json/util/write_io.h>
#include <trx/game/collision/common.h>
#include <trx/game/fx/fire.h>
#include <trx/game/gun.h>
#include <trx/game/gun/torch.h>
#include <trx/game/items.h>
#include <trx/game/lara.h>
#include <trx/game/lara/col.h>
#include <trx/game/lara/pour.h>
#include <trx/game/objects.h>
#include <trx/game/objects/property.h>
#include <trx/game/objects/traps/flame_emitter_tr4.h>
#include <trx/game/output.h>
#include <trx/game/output/lights.h>
#include <trx/game/random.h>
#include <trx/game/rooms.h>
#include <trx/game/sound.h>

// clang-format off
#define M_POUR_END_FRAME      74
#define M_LIGHT_FRAME         16
#define M_LIGHT_FIRST_ANIM    2
#define M_BOUNDS_MARGIN       200
#define M_WAIT_FRAMES         60
#define M_AIR_FRAMES          90
#define M_FADE_FRAMES         90
#define M_FIRE_HEIGHT         620
#define M_LIGHT_HEIGHT        768
#define M_LIGHT_FALLOFF       12
// clang-format on

typedef enum {
    M_OCB_WATER = 0,
    M_OCB_FIRE = 1,
    M_OCB_EARTH = 2,
    M_OCB_AIR = 3,
} M_OCB;

typedef enum {
    M_STATE_EMPTY = 0,
    M_STATE_POURED = 1,
    M_STATE_LIT = 2,
} M_STATE;

typedef struct {
    M_STATE state;
    // The air variant waits, then counts the frames until it triggers.
    int32_t wait_frames;
    int32_t air_frames;
    // The fire variant counts the frames left of its fade.
    int32_t fade_frames;
} M_PRIV;

static int32_t M_GetOCB(const ITEM *const item)
{
    TRX_VALUE value = {};
    if (!ObjectProperty_GetItemValue(item, "ocb", &value)
        || value.type != TVT_S32) {
        return 0;
    }
    return value.as_int;
}

static LARA_SKIN_EXTRA_MESH M_GetMesh(const ITEM *const item)
{
    switch (M_GetOCB(item)) {
    case M_OCB_WATER:
        return EXTRA_MESH_WATERSKIN;
    case M_OCB_FIRE:
        return EXTRA_MESH_JERRYCAN;
    case M_OCB_EARTH:
        return EXTRA_MESH_SANDBAG;
    default:
        return NUM_EXTRA_MESHES;
    }
}

static OBJECT_BOUNDS M_Bounds(const ITEM *const item)
{
    const BOUNDS_16 *const bounds = Item_GetBoundsAccurate(item);
    return (OBJECT_BOUNDS) {
        .shift = {
            .min = {
                .x = bounds->min.x,
                .y = -64,
                .z = bounds->min.z - M_BOUNDS_MARGIN,
            },
            .max = {
                .x = bounds->max.x,
                .y = 0,
                .z = bounds->min.z + M_BOUNDS_MARGIN,
            },
        },
        .rot = {
            .min = { .x = -10 * DEG_1, .y = -30 * DEG_1, .z = -10 * DEG_1, },
            .max = { .x = +10 * DEG_1, .y = +30 * DEG_1, .z = +10 * DEG_1, },
        },
    };
}

static RESULT M_LoadPriv(ITEM *const item, JSON_READ_IO *const io)
{
    M_PRIV *const p = item->priv;
    int32_t state = M_STATE_EMPTY;
    SHOULD(JSON_READ_OPT(io, "state", &state));
    p->state = state;
    SHOULD(JSON_READ_OPT(io, "wait_frames", &p->wait_frames));
    SHOULD(JSON_READ_OPT(io, "air_frames", &p->air_frames));
    SHOULD(JSON_READ_OPT(io, "fade_frames", &p->fade_frames));
    return OK;
}

static void M_SavePriv(const ITEM *const item, JSON_WRITE_IO *const io)
{
    const M_PRIV *const p = item->priv;
    JSONW_WRITE(io, "state", (int32_t)p->state);
    JSONW_WRITE(io, "wait_frames", p->wait_frames);
    JSONW_WRITE(io, "air_frames", p->air_frames);
    JSONW_WRITE(io, "fade_frames", p->fade_frames);
}

static void M_Initialise(const int16_t item_num)
{
    ITEM *const item = Item_Get(item_num);
    switch (M_GetOCB(item)) {
    case M_OCB_WATER:
        item->mesh_bits = 0x50;
        break;
    case M_OCB_FIRE:
        item->mesh_bits = 0x41;
        break;
    case M_OCB_EARTH:
        item->mesh_bits = 0x44;
        break;
    default:
        item->mesh_bits = 0;
        break;
    }
}

static void M_Receive(ITEM *const item)
{
    M_PRIV *const p = item->priv;
    switch (M_GetOCB(item)) {
    case M_OCB_WATER:
        item->mesh_bits = 0x30;
        Room_TestTriggersEx(item, true);
        break;
    case M_OCB_FIRE:
        item->mesh_bits = 0x3;
        Lara_Pour_Consume();
        break;
    default:
        item->mesh_bits = 0xC;
        Room_TestTriggersEx(item, true);
        Lara_Pour_Consume();
        break;
    }
    p->state = M_STATE_POURED;
}

static void M_Pour(
    ITEM *const item, ITEM *const lara_item, const LARA_SKIN_EXTRA_MESH mesh)
{
    const int16_t old_rot_y = item->rot.y;
    item->rot.y = lara_item->rot.y;
    const OBJECT_BOUNDS bounds = M_Bounds(item);
    if (Lara_TestPosition(item, &bounds) && Lara_Pour_IsHolding(mesh)) {
        if (Item_TestAnimEqual(lara_item, LA(LA_POUR_WATERSKIN_LOW))) {
            Item_SwitchToAnim(lara_item, LA(LA_POUR_WATERSKIN_HIGH), 0);
        }
        if (Item_TestAnimEqual(lara_item, LA(LA_POUR_WATERSKIN_HIGH))
            && Item_TestFrameEqual(lara_item, M_POUR_END_FRAME)) {
            M_Receive(item);
        }
    }
    item->rot.y = old_rot_y;
}

static void M_Ignite(const int16_t item_num, ITEM *const item)
{
    M_PRIV *const p = item->priv;
    Room_TestTriggersEx(item, true);
    item->trigger.mask = TRIGGER_MASK_ALL;
    item->trigger.reversed = false;
    item->timer = 0;
    Item_AddSimulated(item_num);
    p->state = M_STATE_LIT;
}

static void M_PushLara(
    const int16_t item_num, ITEM *const lara_item, COLL_INFO *const coll)
{
    ITEM *const item = Item_Get(item_num);
    if (Lara_TestBoundsCollide(item, coll->radius)
        && Collide_TestCollision(item, lara_item) && coll->enable_baddie_push) {
        Lara_Col_ItemPush(item, coll, false, false);
    }
}

static void M_Collision(
    const int16_t item_num, ITEM *const lara_item, COLL_INFO *const coll)
{
    ITEM *const item = Item_Get(item_num);
    const M_PRIV *const p = item->priv;
    const LARA_SKIN_EXTRA_MESH mesh = M_GetMesh(item);
    if (mesh == NUM_EXTRA_MESHES) {
        return;
    }

    const bool is_pouring =
        Item_TestAnimEqual(lara_item, LA(LA_POUR_WATERSKIN_LOW))
        || Item_TestAnimEqual(lara_item, LA(LA_POUR_WATERSKIN_HIGH));
    if (is_pouring && p->state == M_STATE_EMPTY) {
        M_Pour(item, lara_item, mesh);
    } else if (M_GetOCB(item) == M_OCB_FIRE && p->state == M_STATE_POURED) {
        const OBJECT_BOUNDS bounds = M_Bounds(item);
        if (Gun_Torch_LightItem(
                item_num, lara_item, &bounds, M_LIGHT_FIRST_ANIM,
                M_LIGHT_FRAME)) {
            M_Ignite(item_num, item);
        } else {
            M_PushLara(item_num, lara_item, coll);
        }
    } else {
        M_PushLara(item_num, lara_item, coll);
    }
}

static void M_ControlFire(ITEM *const item)
{
    M_PRIV *const p = item->priv;
    Sound_Effect(SFX_LOOP_FOR_SMALL_FIRES, &item->pos, SPM_NORMAL);

    int32_t r = (Random_GetControl() & 0x3F) + 192;
    int32_t g = (Random_GetControl() & 0x1F) + 96;
    int32_t fade = 0;
    if (p->fade_frames > 0) {
        p->fade_frames--;
        fade = 255
            - Random_GetControl() % ((M_FADE_FRAMES + 1 - p->fade_frames) << 2);
        CLAMPL(fade, 1);
        r = (r * fade) >> 8;
        g = (g * fade) >> 8;
    }

    XYZ_32 pos = item->pos;
    pos.y -= M_FIRE_HEIGHT;
    FX_Fire_Add(pos, 1, item->room_num, fade);

    if (g_Config.visuals.enable_fire_lighting) {
        pos = item->pos;
        pos.y -= M_LIGHT_HEIGHT;
        Output_AddDynamicLightRGB(
            pos, M_LIGHT_FALLOFF, (RGB_888) { .r = r, .g = g, .b = 0 });
    }
}

static void M_FadeNearby(const ITEM *const item)
{
    const M_PRIV *const p = item->priv;
    int16_t next_num = NO_ITEM;
    for (int16_t i = Room_Get(item->room_num)->item_num; i != NO_ITEM;
         i = next_num) {
        ITEM *const other = Item_Get(i);
        next_num = other->next_item;

        if (other->object_id == O_FLAME_EMITTER_TR4_WALL) {
            if (p->air_frames == M_AIR_FRAMES - 1) {
                Item_Deactivate(i);
                continue;
            }
            int32_t fade = 255 - Random_GetControl() % (p->air_frames << 2);
            if (fade < 2) {
                fade = 2;
                Item_Deactivate(i);
            }
            FlameEmitterTR4_SetFade(other, fade);
        } else if (
            other->object_id == O_ELEMENT_PUZZLE
            && M_GetOCB(other) == M_OCB_FIRE) {
            M_PRIV *const other_p = other->priv;
            if (other_p->fade_frames == 0) {
                other_p->fade_frames = M_FADE_FRAMES;
            }
        }
    }
}

static void M_ControlAir(const int16_t item_num, ITEM *const item)
{
    M_PRIV *const p = item->priv;
    if (p->wait_frames < M_WAIT_FRAMES) {
        p->wait_frames++;
        return;
    }

    p->air_frames++;
    if (p->air_frames == M_AIR_FRAMES) {
        Room_TriggerSectorItems(item_num, item);
        Item_Destroy(item_num);
    } else {
        M_FadeNearby(item);
    }
}

static void M_Control(const int16_t item_num)
{
    ITEM *const item = Item_Get(item_num);
    if (!Item_IsTriggerActive(item)) {
        return;
    }

    const int32_t ocb = M_GetOCB(item);
    if (ocb == M_OCB_FIRE) {
        M_ControlFire(item);
    } else if (ocb == M_OCB_AIR) {
        M_ControlAir(item_num, item);
    }
}

static void M_Setup(OBJECT *const obj)
{
    obj->initialise_func = M_Initialise;
    obj->collision_func = M_Collision;
    obj->control_func = M_Control;
    obj->priv_size = sizeof(M_PRIV);
    obj->priv_load_func = M_LoadPriv;
    obj->priv_save_func = M_SavePriv;
    obj->save_flags = true;
}

REGISTER_OBJECT(O_ELEMENT_PUZZLE, M_Setup)
