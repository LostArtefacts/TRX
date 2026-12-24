#include <trx/game/lara.h>
#include <trx/game/objects.h>
#include <trx/game/objects/general/animating.h>
#include <trx/game/rooms.h>

#define M_TRIGGER_DIST (STEP_L * 8)

static const OBJECT_BOUNDS m_Bounds = {
    .shift = {
        .min = { .x = -STEP_L, .y = -100, .z = -STEP_L * 2, },
        .max = { .x = +STEP_L, .y = +100, .z = -460, },
    },
    .rot = {
        .min = { .x = -10 * DEG_1, .y = -30 * DEG_1, .z = 0, },
        .max = { .x = +10 * DEG_1, .y = +30 * DEG_1, .z = 0, },
    },
};

static const XYZ_32 m_Position = { .x = 0, .y = 0, .z = -460 };

static bool M_CanInteract(const ITEM *const item)
{
    return Item_IsInactive(item)
        && Lara_Interact_CanControl(
               LARA_INTERACT_RECEPTACLE, Item_GetIndex(item));
}

static void M_Interact(ITEM *const item, ITEM *const lara_item)
{
    const int16_t item_num = Item_GetIndex(item);
    LARA_INFO *const lara = Lara_GetLaraInfo();

    if (!Lara_TestPosition(item, &m_Bounds)) {
        Lara_Interact_Release(item_num);
        return;
    }

    if (Lara_MovePosition(item, &m_Position)) {
        Item_SwitchToAnim(lara_item, LA(LA_DRAG_BODY), 0);
        lara_item->current_anim_state = LS(LS_CONTROLLED);
        lara_item->rot.y = item->rot.y;
        Lara_Interact_FinishControl(LARA_INTERACT_RECEPTACLE);
        item->trigger.mask = TRIGGER_MASK_ALL;
        Item_AddSimulated(item_num);
    } else {
        lara->interact_target.item_num = item_num;
    }
}

static void M_Collision(
    const int16_t item_num, ITEM *const lara_item, COLL_INFO *const coll)
{
    ITEM *const item = Item_Get(item_num);
    if (M_CanInteract(item)) {
        M_Interact(item, lara_item);
    } else {
        Object_Collision(item_num, lara_item, coll);
    }
}

static void M_Control(const int16_t item_num)
{
    ITEM *const item = Item_Get(item_num);
    Animating_Control(item_num);
    if (!Item_TestFrameEqual(item, -1)) {
        return;
    }

    const ITEM *const lara_item = Lara_GetItem();
    const ITEM trigger_item = {
        .object_id = NO_OBJECT,
        .pos =
            XYZ_32_OffsetYaw(lara_item->pos, lara_item->rot.y, -M_TRIGGER_DIST),
        .room_num = lara_item->room_num,
    };
    Room_TestTriggersEx(&trigger_item, true);
    Item_RemoveSimulated(item_num);
    Item_SetFinished(item, true);
}

static void M_Setup(OBJECT *const obj)
{
    obj->collision_func = M_Collision;
    obj->control_func = M_Control;
    obj->save_position = true;
    obj->save_flags = true;
    obj->save_anim = true;
}

REGISTER_OBJECT(O_DEAD_SOLDIER, M_Setup)
