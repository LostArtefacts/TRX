#include <trx/game/creature.h>
#include <trx/game/objects.h>

// clang-format off
#define M_ANIM  2
#define M_STATE 1
// clang-format on

static void M_Initialise(const int16_t item_num)
{
    ITEM *const item = Item_Get(item_num);
    Item_SwitchToAnim(item, M_ANIM, 0);
    item->current_anim_state = M_STATE;
    item->goal_anim_state = M_STATE;
}

static ITEM_HIT_EFFECT M_GetHitEffect(const ITEM *const item)
{
    return ITEM_HIT_NONE;
}

static void M_Setup(OBJECT *const obj)
{
    if (!obj->loaded) {
        return;
    }

    obj->initialise_func = M_Initialise;
    obj->collision_func = Object_Collision;
    obj->get_hit_effect_func = M_GetHitEffect;
    obj->shadow_size = UNIT_SHADOW / 2;
    obj->save_flags = true;
    obj->save_anim = true;
    obj->save_position = true;
}

REGISTER_OBJECT(O_HORSE, M_Setup)
