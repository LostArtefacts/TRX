#include <trx/game/objects/general/smashable_switch.h>

#include <trx/game/fx/debris.h>
#include <trx/game/items.h>
#include <trx/game/objects.h>
#include <trx/game/rooms.h>
#include <trx/game/sound.h>

#define M_DEBRIS_FACES 64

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

// Fires the items that the trigger on the switch's own sector targets, and
// nothing else the trigger holds, such as flip maps.
static void M_TriggerTargets(const int16_t item_num, const ITEM *const item)
{
    int16_t room_num = item->room_num;
    const SECTOR *const sector = Room_GetSector(
        (XYZ_32) { item->pos.x, MAX_HEIGHT, item->pos.z }, &room_num);
    if (sector->trigger == nullptr) {
        return;
    }

    const ITEM_TRIGGER item_trigger = {
        .kind = ITEM_TRIGGER_NORMAL,
        .mask = TRIGGER_MASK_ALL,
    };
    for (const TRIGGER_CMD *cmd = sector->trigger->command; cmd != nullptr;
         cmd = cmd->next_cmd) {
        if (cmd->type != TO_ITEM) {
            continue;
        }
        const int16_t target_num = (int16_t)(intptr_t)cmd->parameter;
        if (target_num != item_num) {
            Item_Trigger(target_num, &item_trigger);
        }
    }
}

bool SmashableSwitch_Is(const OBJECT_ID object_id)
{
    return object_id == O_SMASHABLE_SWITCH_1
        || object_id == O_SMASHABLE_SWITCH_2;
}

void SmashableSwitch_Shoot(const int16_t item_num)
{
    ITEM *const item = Item_Get(item_num);
    if (item->trigger.switch_spent) {
        return;
    }

    if (item->object_id == O_SMASHABLE_SWITCH_1) {
        const int32_t mesh_idx = Object_Get(item->object_id)->mesh_count - 1;
        if (FX_Debris_ShatterItemMesh(
                item, mesh_idx, M_DEBRIS_FACES, 0, false)) {
            Sound_Effect(SFX_HIT_ROCK, &item->pos, SPM_NORMAL);
        }
    }

    const int32_t mask = item->trigger.mask;
    if (mask == 0 || mask == TRIGGER_MASK_ALL) {
        M_TriggerTargets(item_num, item);
    } else {
        Room_TestTriggers(item);
    }

    item->trigger.switch_spent = true;
    item->trigger.mask = TRIGGER_MASK_ALL;
    Item_Activate(item_num, false);
}

REGISTER_OBJECT(O_SMASHABLE_SWITCH_1, M_Setup)
REGISTER_OBJECT(O_SMASHABLE_SWITCH_2, M_Setup)
