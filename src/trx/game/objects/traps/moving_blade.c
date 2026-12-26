#include <trx/game/objects.h>
#include <trx/game/objects/traps/box_blade.h>

#define M_DEFAULT_DAMAGE 50

static void M_Control(const int16_t item_num)
{
    ITEM *const item = Item_Get(item_num);
    BoxBlade_Control(item, true);
}

static void M_Setup(OBJECT *const obj)
{
    if (!obj->loaded) {
        return;
    }

    BoxBlade_Setup(obj, M_Control);
    obj->priv_size = sizeof(BOX_BLADE_PRIV);

    OBJECT_PROPERTIES(
        obj,
        OBJECT_PROPERTY(
            BOX_BLADE_PRIV, damage, M_DEFAULT_DAMAGE,
            "Damage dealt when Lara touches the blade."));
}

REGISTER_OBJECT(O_MOVING_BLADE, M_Setup)
