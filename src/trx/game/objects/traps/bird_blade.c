#include <trx/core/json/util/read_io.h>
#include <trx/core/json/util/write_io.h>
#include <trx/game/objects.h>

// clang-format off
#define M_DEADLY_BITS    0b110
#define M_DEFAULT_DAMAGE 100
#define M_DEADLY_START   15
#define M_DEADLY_END     30
// clang-format on

typedef struct {
    int32_t damage;
    int32_t deadly_bits;
} M_PRIV;

static RESULT M_LoadPriv(ITEM *const item, JSON_READ_IO *const io)
{
    M_PRIV *const p = item->priv;
    MUST(JSON_READ_OPT(io, "deadly_bits", &p->deadly_bits));
    return OK;
}

static void M_SavePriv(const ITEM *const item, JSON_WRITE_IO *const io)
{
    const M_PRIV *const p = item->priv;
    JSONW_WRITE(io, "deadly_bits", p->deadly_bits);
}

static void M_Collision(
    const int16_t item_num, ITEM *const lara_item, COLL_INFO *const coll)
{
    const ITEM *const item = Item_Get(item_num);
    const M_PRIV *const p = item->priv;
    Object_Collision_SphereTrap(
        item_num, lara_item, coll, p->damage, p->deadly_bits, false);
}

static void M_Control(const int16_t item_num)
{
    ITEM *const item = Item_Get(item_num);
    M_PRIV *const p = item->priv;
    if (!Item_IsTriggerActive(item)
        && (Item_GetRelativeFrame(item) == 0
            || Item_TestFrameEqual(item, -1))) {
        p->deadly_bits = 0;
        return;
    }

    p->deadly_bits = Item_TestFrameRange(item, M_DEADLY_START, M_DEADLY_END)
        ? M_DEADLY_BITS
        : 0;
    Item_Animate(item);
}

static void M_Setup(OBJECT *const obj)
{
    if (!obj->loaded) {
        return;
    }

    obj->collision_func = M_Collision;
    obj->control_func = M_Control;

    obj->priv_size = sizeof(M_PRIV);
    obj->priv_load_func = M_LoadPriv;
    obj->priv_save_func = M_SavePriv;
    obj->save_anim = true;
    obj->save_flags = true;

    OBJECT_PROPERTIES(
        obj,
        OBJECT_PROPERTY(
            M_PRIV, damage, M_DEFAULT_DAMAGE,
            "Damage dealt when Lara is struck by the blade."));
}

REGISTER_OBJECT(O_BIRD_BLADE, M_Setup)
