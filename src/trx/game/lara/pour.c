#include <trx/game/lara/pour.h>

#include <trx/game/collision/common.h>
#include <trx/game/inventory.h>
#include <trx/game/items/anim.h>
#include <trx/game/lara.h>
#include <trx/game/lara/skin/common.h>
#include <trx/game/objects.h>
#include <trx/game/objects/waterskin.h>
#include <trx/game/rooms.h>

static bool M_IsFootInWater(const LARA_MESH foot)
{
    const ITEM *const lara_item = Lara_GetItem();
    XYZ_32 pos = {};
    Collide_GetJointAbsPosition(lara_item, &pos, foot);
    int16_t room_num = lara_item->room_num;
    Room_GetSector(pos, &room_num);
    return Room_Get(room_num)->flags.underwater;
}

static bool M_IsPourAnim(const ITEM *const item)
{
    return Item_TestAnimEqual(item, LA(LA_POUR_WATERSKIN_LOW))
        || Item_TestAnimEqual(item, LA(LA_FILL_WATERSKIN))
        || Item_TestAnimEqual(item, LA(LA_POUR_WATERSKIN_HIGH));
}

bool Lara_Pour_UseWaterskin(const OBJECT_ID option_id)
{
    LARA_INFO *const lara = Lara_GetLaraInfo();
    ITEM *const lara_item = Lara_GetItem();
    if (!Item_TestAnimEqual(lara_item, LA(LA_STAND_IDLE))
        || lara->gun_status != LGS_ARMLESS) {
        return false;
    }

    const int32_t litres = Inv_GetLitres(option_id);
    LARA_ANIMATION_ID anim;
    if (litres < Waterskin_GetCapacity(option_id)
        && (M_IsFootInWater(LM_FOOT_L) || M_IsFootInWater(LM_FOOT_R))) {
        Inv_SetLitres(option_id, Waterskin_GetCapacity(option_id));
        lara->pour.litres = 0;
        anim = LA_FILL_WATERSKIN;
    } else if (litres > 0) {
        lara->pour.litres = litres;
        Inv_SetLitres(option_id, 0);
        anim = LA_POUR_WATERSKIN_LOW;
    } else {
        return false;
    }

    lara->pour.mesh = EXTRA_MESH_WATERSKIN;
    Item_SwitchToAnim(lara_item, LA(anim), 0);
    lara_item->current_anim_state = LS(LS_CONTROLLED);
    lara_item->goal_anim_state = LS(LS_CONTROLLED);
    lara->gun_status = LGS_HANDS_BUSY;
    return true;
}

bool Lara_Pour_IsPouring(void)
{
    return M_IsPourAnim(Lara_GetItem());
}

bool Lara_Pour_IsHolding(const LARA_SKIN_EXTRA_MESH mesh)
{
    return Lara_GetLaraInfo()->pour.mesh == mesh;
}

int32_t Lara_Pour_GetLitres(void)
{
    return Lara_GetLaraInfo()->pour.litres;
}

void Lara_Pour_Update(ITEM *const lara_item)
{
    if (!M_IsPourAnim(lara_item) || !Item_TestFrameEqual(lara_item, -1)) {
        return;
    }

    Lara_Pour_Drop();
    LARA_INFO *const lara = Lara_GetLaraInfo();
    lara->gun_status = LGS_ARMLESS;
    lara->pour.mesh = EXTRA_MESH_NONE;
    lara->pour.litres = 0;
}

void Lara_Pour_SwapHandTo(void)
{
    const LARA_SKIN_EXTRA_MESH mesh = Lara_GetLaraInfo()->pour.mesh;
    if (mesh != EXTRA_MESH_NONE) {
        Lara_Skin_SetExtraEquipment(LM_HAND_L, mesh);
    }
}

void Lara_Pour_Drop(void)
{
    Lara_Skin_ClearEquipment(LM_HAND_L);
}
