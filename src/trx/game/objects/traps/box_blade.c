#include <trx/game/objects/traps/box_blade.h>

#include <trx/core/json/util/read_io.h>
#include <trx/core/json/util/write_io.h>
#include <trx/game/objects.h>

static RESULT M_LoadPriv(ITEM *const item, JSON_READ_IO *const io)
{
    BOX_BLADE_PRIV *const p = item->priv;
    MUST(JSON_READ_OPT(io, "applied_damage", &p->applied_damage));
    return OK;
}

static void M_SavePriv(const ITEM *const item, JSON_WRITE_IO *const io)
{
    const BOX_BLADE_PRIV *const p = item->priv;
    JSONW_WRITE(io, "applied_damage", p->applied_damage);
}

static void M_Collision(
    const int16_t item_num, ITEM *const lara_item, COLL_INFO *const coll)
{
    const ITEM *const item = Item_Get(item_num);
    const BOX_BLADE_PRIV *const p = item->priv;
    Object_Collision_BoxTrap(item_num, lara_item, coll, p->applied_damage);
}

void BoxBlade_Setup(
    OBJECT *const obj, void (*const control_func)(int16_t item_num))
{
    obj->collision_func = M_Collision;
    obj->control_func = control_func;

    obj->priv_load_func = M_LoadPriv;
    obj->priv_save_func = M_SavePriv;
    obj->save_anim = true;
    obj->save_flags = true;
}

void BoxBlade_Control(ITEM *const item, const bool is_damaging)
{
    if (!Item_IsTriggerActive(item)) {
        Item_SwitchToAnim(item, 0, 0);
        return;
    }

    BOX_BLADE_PRIV *const p = item->priv;
    p->applied_damage = is_damaging ? p->damage : 0;
    Item_Animate(item);
}
