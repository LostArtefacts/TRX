#include <trx/core/json/util/read_io.h>
#include <trx/core/json/util/write_io.h>
#include <trx/game/collision.h>
#include <trx/game/fx/lightning.h>
#include <trx/game/items.h>
#include <trx/game/objects.h>
#include <trx/game/objects/families.h>
#include <trx/game/objects/general/pushable_object.h>
#include <trx/game/output.h>
#include <trx/game/random.h>
#include <trx/game/sound.h>

// clang-format off
#define M_PLANET_COUNT       4
#define M_CENTRAL_OCB        1
#define M_FIRST_PLANET_OCB   2
#define M_LIGHTNING_PERIOD   4
// clang-format on

typedef struct {
    int16_t pushable_num;
    int16_t planet_nums[M_PLANET_COUNT];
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

static bool M_AreAllPlanetsActive(const M_PRIV *const p)
{
    for (int32_t i = 0; i < M_PLANET_COUNT; i++) {
        if (p->planet_nums[i] == NO_ITEM
            || Item_GetTriggerMask(Item_Get(p->planet_nums[i]))
                != TRIGGER_MASK_ALL) {
            return false;
        }
    }
    return true;
}

static XYZ_32 M_GetPos(const ITEM *const item)
{
    XYZ_32 pos = {};
    Collide_GetJointAbsPosition(item, &pos, 0);
    return pos;
}

static RESULT M_LoadPriv(ITEM *const item, JSON_READ_IO *const io)
{
    M_PRIV *const p = item->priv;
    MUST(JSON_READ_OPT(io, "pushable_num", &p->pushable_num));
    return OK;
}

static void M_SavePriv(const ITEM *const item, JSON_WRITE_IO *const io)
{
    const M_PRIV *const p = item->priv;
    JSONW_WRITE(io, "pushable_num", p->pushable_num);
}

static void M_Initialise(const int16_t item_num)
{
    ITEM *const item = Item_Get(item_num);
    M_PRIV *const p = item->priv;
    item->mesh_bits = 0;

    const int32_t ocb = M_GetOCB(item);
    p->pushable_num = NO_ITEM;
    for (int32_t i = 0; i < Item_GetLevelCount(); i++) {
        const ITEM *const other = Item_Get(i);
        if (ObjectFamily_Has(other->object_id, OBJ_FAMILY_PUSHABLE_OBJECT)
            && M_GetOCB(other) == ocb) {
            p->pushable_num = i;
            break;
        }
    }

    for (int32_t i = 0; i < M_PLANET_COUNT; i++) {
        p->planet_nums[i] = NO_ITEM;
    }
    if (ocb != M_CENTRAL_OCB) {
        return;
    }

    for (int32_t i = 0; i < Item_GetLevelCount(); i++) {
        const ITEM *const other = Item_Get(i);
        if (i == item_num || other->object_id != item->object_id) {
            continue;
        }
        const int32_t index = M_GetOCB(other) - M_FIRST_PLANET_OCB;
        if (index >= 0 && index < M_PLANET_COUNT
            && p->planet_nums[index] == NO_ITEM) {
            p->planet_nums[index] = i;
        }
    }
}

static void M_Strike(const XYZ_32 src, const XYZ_32 dst, const RGB_888 color)
{
    FX_Lightning_Create(&(FX_LIGHTNING_SETUP) {
        .src = src,
        .dst = dst,
        .variation = (Random_GetControl() & 0x1F) + 32,
        .color = color,
        .life = 24,
        .size = 32,
        .segments = 5,
        .flags = FX_LIGHTNING_F_CURVED,
    });
}

static void M_Control(const int16_t item_num)
{
    ITEM *const item = Item_Get(item_num);
    M_PRIV *const p = item->priv;
    if (!Item_IsTriggerActive(item)) {
        return;
    }

    if (p->pushable_num > 0) {
        PushableObject_Lock(Item_Get(p->pushable_num));
        p->pushable_num = NO_ITEM;
    }
    item->mesh_bits = 0xFF;
    Item_Animate(item);

    if (M_GetOCB(item) != M_CENTRAL_OCB || !M_AreAllPlanetsActive(p)) {
        return;
    }

    const ITEM *const target = Item_Find(O_ANIMATING_4);
    if (target == nullptr) {
        return;
    }

    XYZ_32 pos = M_GetPos(item);
    XYZ_32 pos2 = M_GetPos(target);
    const bool is_strike_tick =
        ((int32_t)Output_GetTimeInGame() & (M_LIGHTNING_PERIOD - 1)) == 0;

    const int32_t b = (Random_GetControl() & 0x1F) + 224;
    const int32_t g = b - (Random_GetControl() & 0x3F);
    const RGB_888 color = { .r = 0, .g = (uint8_t)g, .b = (uint8_t)b };
    FX_Lightning_CreateGlow(pos, color, (Random_GetControl() & 0x1F) + 48);
    FX_Lightning_CreateGlow(pos2, color, (Random_GetControl() & 0x1F) + 64);
    if (is_strike_tick) {
        M_Strike(pos, pos2, color);
    }

    for (int32_t i = 0; i < M_PLANET_COUNT; i++) {
        pos2 = M_GetPos(Item_Get(p->planet_nums[i]));
        if (is_strike_tick) {
            M_Strike(pos2, pos, color);
        }
        FX_Lightning_CreateGlow(pos, color, (Random_GetControl() & 0x1F) + 48);
        Sound_Effect(SFX_ELECTRIC_ARCING_LOOP, &pos, SPM_NORMAL);
        pos = pos2;
    }
    FX_Lightning_CreateGlow(pos2, color, (Random_GetControl() & 0x1F) + 48);
}

static bool M_Draw(const ITEM *const item)
{
    if (item->mesh_bits == 0) {
        return false;
    }

    Item_DrawAnimatingEx(item, &(ITEM_DRAW_DESC) { .mesh_mask = 1 });
    return Item_DrawAnimatingEx(
        item, &(ITEM_DRAW_DESC) { .mesh_mask = 0xFFFFFFFF });
}

static void M_Setup(OBJECT *const obj)
{
    if (!obj->loaded) {
        return;
    }

    obj->initialise_func = M_Initialise;
    obj->control_func = M_Control;
    obj->draw_func = M_Draw;

    obj->priv_size = sizeof(M_PRIV);
    obj->priv_load_func = M_LoadPriv;
    obj->priv_save_func = M_SavePriv;
    obj->save_flags = true;
}

REGISTER_OBJECT(O_PLANET_EFFECT, M_Setup)
