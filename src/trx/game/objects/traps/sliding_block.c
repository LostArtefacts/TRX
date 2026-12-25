#include <trx/core/json/util/read_io.h>
#include <trx/core/json/util/write_io.h>
#include <trx/core/math.h>
#include <trx/game/lara.h>
#include <trx/game/objects.h>

// clang-format off
#define M_LEFT_FRAME   0
#define M_LEFT_STOP    9
#define M_RIGHT_FRAME  33
#define M_RIGHT_STOP   42
// clang-format on

typedef struct {
    int32_t stop_frame;
} M_PRIV;

static RESULT M_LoadPriv(ITEM *const item, JSON_READ_IO *const io)
{
    M_PRIV *const p = item->priv;
    MUST(JSON_READ_OPT(io, "stop_frame", &p->stop_frame));
    return OK;
}

static void M_SavePriv(const ITEM *const item, JSON_WRITE_IO *const io)
{
    const M_PRIV *const p = item->priv;
    JSONW_WRITE(io, "stop_frame", p->stop_frame);
}

static void M_Control(const int16_t item_num)
{
    ITEM *const item = Item_Get(item_num);
    if (!Item_IsTriggerActive(item)) {
        return;
    }

    M_PRIV *const p = item->priv;
    if (item->touch_bits != 0) {
        ITEM *const lara_item = Lara_GetItem();
        const uint16_t angle = (uint16_t)(Math_Atan(
                                              item->pos.z - lara_item->pos.z,
                                              item->pos.x - lara_item->pos.x)
                                          - item->rot.y);
        if (Item_TestFrameEqual(item, M_LEFT_FRAME) && angle > DEG_225
            && angle < DEG_315) {
            p->stop_frame = M_LEFT_STOP;
            Lara_Kill();
            lara_item->rot.y = item->rot.y - DEG_90;
        } else if (
            Item_TestFrameEqual(item, M_RIGHT_FRAME) && angle > DEG_45
            && angle < DEG_135) {
            p->stop_frame = M_RIGHT_STOP;
            Lara_Kill();
            lara_item->rot.y = item->rot.y + DEG_90;
        }
    }

    if (p->stop_frame == 0 || !Item_TestFrameEqual(item, p->stop_frame)) {
        Item_Animate(item);
    }
}

static void M_Setup(OBJECT *const obj)
{
    if (!obj->loaded) {
        return;
    }

    obj->collision_func = Object_Collision;
    obj->control_func = M_Control;

    obj->priv_size = sizeof(M_PRIV);
    obj->priv_load_func = M_LoadPriv;
    obj->priv_save_func = M_SavePriv;
    obj->save_anim = true;
    obj->save_flags = true;
}

REGISTER_OBJECT(O_SLIDING_BLOCK, M_Setup)
