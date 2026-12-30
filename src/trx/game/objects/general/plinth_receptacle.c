#include <trx/game/game_flow.h>
#include <trx/game/input.h>
#include <trx/game/inventory.h>
#include <trx/game/lara.h>
#include <trx/game/objects/common.h>
#include <trx/game/objects/property.h>
#include <trx/game/rooms/floor_data.h>

#define M_LF_PUT_STATUE 45
#define M_RANGE 200
#define M_ALL_MESHES 0xFF

static int32_t M_GetOCB(const ITEM *const item)
{
    TRX_VALUE ocb = {};
    if (!ObjectProperty_GetItemValue(item, "ocb", &ocb)
        || ocb.type != TVT_S32) {
        return 0;
    }
    return ocb.as_int;
}

static OBJECT_BOUNDS M_GetBounds(const ITEM *const item)
{
    const BOUNDS_16 *const frame = Item_GetBoundsAccurate(item);
    return (OBJECT_BOUNDS) {
        .shift = {
            .min = { .x = frame->min.x, .y = -64, .z = frame->min.z - M_RANGE, },
            .max = { .x = frame->max.x, .y = 0, .z = frame->min.z + M_RANGE, },
        },
        .rot = {
            .min = { .x = -10 * DEG_1, .y = -30 * DEG_1, .z = -10 * DEG_1, },
            .max = { .x = +10 * DEG_1, .y = +30 * DEG_1, .z = +10 * DEG_1, },
        },
    };
}

static bool M_IsUsable(const int16_t item_num)
{
    const ITEM *const item = Item_Get(item_num);
    return Item_IsInactive(item) && M_GetOCB(item) == 0;
}

static void M_Initialise(const int16_t item_num)
{
    ITEM *const item = Item_Get(item_num);
    if (M_GetOCB(item) == 0) {
        item->mesh_bits = 1;
    }
}

static void M_Finish(ITEM *const item)
{
    LARA_INFO *const lara = Lara_GetLaraInfo();
    const OBJECT_ID key_object_id = Object_FindReceptacleKey(item->object_id);
    if (key_object_id != NO_OBJECT) {
        Inv_RemoveItem(key_object_id);
    }
    lara->interact_target.item_num = NO_ITEM;

    Room_TestTriggersEx(item, true);
    item->mesh_bits = M_ALL_MESHES;
    Item_SetFinished(item, true);
}

static bool M_TestLaraPosition(ITEM *const item, const ITEM *const lara_item)
{
    const XYZ_16 old_rot = item->rot;
    item->rot.y = lara_item->rot.y;
    const OBJECT_BOUNDS bounds = M_GetBounds(item);
    const bool result = Lara_TestPosition(item, &bounds);
    item->rot = old_rot;
    return result;
}

static void M_Collision(
    const int16_t item_num, ITEM *const lara_item, COLL_INFO *const coll)
{
    ITEM *const item = Item_Get(item_num);
    LARA_INFO *const lara = Lara_GetLaraInfo();

    if (lara->interact_target.item_num == item_num
        && lara_item->current_anim_state == LS(LS_CONTROLLED)
        && Item_TestAnimEqual(lara_item, LA(LA_PLINTH_HIGH_PICKUP))
        && Item_TestFrameEqual(lara_item, M_LF_PUT_STATUE)) {
        M_Finish(item);
        return;
    }

    if (!M_IsUsable(item_num)) {
        Object_Collision(item_num, lara_item, coll);
        return;
    }

    if (Lara_Interact_HasActiveTarget(item_num)) {
        Item_SwitchToAnim(lara_item, LA(LA_PLINTH_HIGH_PICKUP), 0);
        lara_item->current_anim_state = LS(LS_CONTROLLED);
        lara->interact_target.is_moving = false;
        return;
    }

    if (!g_Input.action || lara->gun_status != LGS_ARMLESS || lara_item->gravity
        || !Lara_Interact_CanBegin(LARA_INTERACT_RECEPTACLE)
        || !M_TestLaraPosition(item, lara_item)
        || !Inv_HasItem(Object_FindReceptacleKey(item->object_id))) {
        Object_Collision(item_num, lara_item, coll);
        return;
    }

    if (!GF_ShowInventoryKeys(item->object_id)) {
        Lara_RefuseInteraction();
    }
}

static void M_Setup(OBJECT *const obj)
{
    obj->initialise_func = M_Initialise;
    obj->collision_func = M_Collision;
    obj->bounds_func = M_GetBounds;
    obj->is_usable_func = M_IsUsable;
    obj->save_flags = true;
}

REGISTER_OBJECT(O_PLINTH_RECEPTACLE, M_Setup)
