#include <trx/game/lara/pour.h>

#include <trx/core/utils.h>
#include <trx/game/collision/common.h>
#include <trx/game/inventory.h>
#include <trx/game/items/anim.h>
#include <trx/game/lara.h>
#include <trx/game/lara/skin/common.h>
#include <trx/game/objects.h>
#include <trx/game/objects/waterskin.h>
#include <trx/game/rooms.h>

typedef struct {
    OBJECT_ID option_id;
    LARA_SKIN_EXTRA_MESH mesh;
} M_POURABLE;

// The items that Lara pours out of the inventory, which are the pickups of
// the level with the element puzzle.
static const M_POURABLE m_Pourables[] = {
    { O_PICKUP_OPTION_1, EXTRA_MESH_SANDBAG },
    { O_PICKUP_OPTION_2, EXTRA_MESH_JERRYCAN },
};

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

static void M_Start(
    const LARA_ANIMATION_ID anim, const LARA_SKIN_EXTRA_MESH mesh,
    const int32_t litres)
{
    LARA_INFO *const lara = Lara_GetLaraInfo();
    ITEM *const lara_item = Lara_GetItem();
    lara->pour.mesh = mesh;
    lara->pour.litres = litres;
    Item_SwitchToAnim(lara_item, LA(anim), 0);
    lara_item->current_anim_state = LS(LS_CONTROLLED);
    lara_item->goal_anim_state = LS(LS_CONTROLLED);
    lara->gun_status = LGS_HANDS_BUSY;
}

static bool M_IsReady(void)
{
    return Item_TestAnimEqual(Lara_GetItem(), LA(LA_STAND_IDLE))
        && Lara_GetLaraInfo()->gun_status == LGS_ARMLESS;
}

static const M_POURABLE *M_FindPourable(const OBJECT_ID option_id)
{
    if (!Object_Get(O_ELEMENT_PUZZLE)->loaded) {
        return nullptr;
    }
    for (size_t i = 0; i < ARRAY_SIZE(m_Pourables); i++) {
        if (m_Pourables[i].option_id == option_id) {
            return &m_Pourables[i];
        }
    }
    return nullptr;
}

bool Lara_Pour_UseWaterskin(const OBJECT_ID option_id)
{
    if (!M_IsReady()) {
        return false;
    }

    const int32_t litres = Inv_GetLitres(option_id);
    if (litres < Waterskin_GetCapacity(option_id)
        && (M_IsFootInWater(LM_FOOT_L) || M_IsFootInWater(LM_FOOT_R))) {
        Inv_SetLitres(option_id, Waterskin_GetCapacity(option_id));
        M_Start(LA_FILL_WATERSKIN, EXTRA_MESH_WATERSKIN, 0);
    } else if (litres > 0) {
        Inv_SetLitres(option_id, 0);
        M_Start(LA_POUR_WATERSKIN_LOW, EXTRA_MESH_WATERSKIN, litres);
    } else {
        return false;
    }
    return true;
}

bool Lara_Pour_IsPourable(const OBJECT_ID option_id)
{
    return M_FindPourable(option_id) != nullptr;
}

bool Lara_Pour_UseItem(const OBJECT_ID option_id)
{
    const M_POURABLE *const pourable = M_FindPourable(option_id);
    if (pourable == nullptr || !M_IsReady()) {
        return false;
    }
    M_Start(LA_POUR_WATERSKIN_LOW, pourable->mesh, 0);
    return true;
}

void Lara_Pour_Consume(void)
{
    for (size_t i = 0; i < ARRAY_SIZE(m_Pourables); i++) {
        if (Lara_Pour_IsHolding(m_Pourables[i].mesh)) {
            Inv_RemoveItem(m_Pourables[i].option_id);
        }
    }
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
