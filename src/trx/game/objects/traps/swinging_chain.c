#include <trx/game/objects.h>

// clang-format off
#define M_DEADLY_BITS_SHORT   0b00000111'10000000
#define M_DEADLY_BITS_LONG    0b01111000'01111110
#define M_DEFAULT_DAMAGE      25
#define M_DEFAULT_DAMAGE_LONG 75
// clang-format on

typedef struct {
    int32_t damage;
    int32_t long_damage;
} M_PRIV;

static bool M_IsLong(const ITEM *const item)
{
    TRX_VALUE value;
    return ObjectProperty_GetItemValue(item, "ocb", &value)
        && value.as_int != 0;
}

static void M_Collision(
    const int16_t item_num, ITEM *const lara_item, COLL_INFO *const coll)
{
    const ITEM *const item = Item_Get(item_num);
    const M_PRIV *const p = item->priv;
    const bool is_long = M_IsLong(item);
    const bool is_active = Item_IsTriggerActiveRO(item);
    const int32_t damage = is_long ? p->long_damage : p->damage;
    const int32_t deadly_bits =
        is_long ? M_DEADLY_BITS_LONG : M_DEADLY_BITS_SHORT;
    Object_Collision_SphereTrap(
        item_num, lara_item, coll, is_active ? damage : 0,
        is_active ? deadly_bits : 0, is_long);
}

static void M_Control(const int16_t item_num)
{
    ITEM *const item = Item_Get(item_num);
    if (Item_IsTriggerActive(item)) {
        Item_Animate(item);
    }
}

static void M_Setup(OBJECT *const obj)
{
    if (!obj->loaded) {
        return;
    }

    obj->collision_func = M_Collision;
    obj->control_func = M_Control;

    obj->priv_size = sizeof(M_PRIV);
    obj->save_flags = true;
    obj->save_anim = true;

    OBJECT_PROPERTIES(
        obj,
        OBJECT_PROPERTY(
            M_PRIV, damage, M_DEFAULT_DAMAGE,
            "Damage dealt when Lara is struck by the chain."),
        OBJECT_PROPERTY(
            M_PRIV, long_damage, M_DEFAULT_DAMAGE_LONG,
            "Damage dealt when Lara is struck by the chain, if its OCB is "
            "not 0."));
}

REGISTER_OBJECT(O_SWINGING_CHAIN, M_Setup)
