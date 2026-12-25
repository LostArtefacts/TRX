#include <trx/game/objects/general/smashable_switch.h>

#include <trx/game/items.h>
#include <trx/game/objects.h>
#include <trx/game/rooms.h>

static void M_Control(const int16_t item_num)
{
    ITEM *const item = Item_Get(item_num);
    if (Item_IsTriggerActive(item)) {
        Item_Animate(item);
    }
}

// Does nothing, but blasts, grenades and rockets hit only objects that have
// a collision function.
static void M_Collision(
    const int16_t item_num, ITEM *const lara_item, COLL_INFO *const coll)
{
}

static void M_Setup(OBJECT *const obj)
{
    obj->control_func = M_Control;
    obj->collision_func = M_Collision;
    obj->save_flags = true;
    obj->save_anim = true;
}

void SmashableSwitch_Shoot(const int16_t item_num)
{
    ITEM *const item = Item_Get(item_num);
    if (item->trigger.switch_spent) {
        return;
    }

    const int32_t mask = item->trigger.mask;
    if (mask == 0 || mask == TRIGGER_MASK_ALL) {
        Room_TriggerSectorItems(item_num, item);
    } else {
        Room_TestTriggers(item);
    }

    item->trigger.switch_spent = true;
    item->trigger.mask = TRIGGER_MASK_ALL;
    Item_Activate(item_num, false);
}

REGISTER_OBJECT(O_SMASHABLE_SWITCH_2, M_Setup)
