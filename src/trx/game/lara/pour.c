#include <trx/game/lara/pour.h>

#include <trx/game/lara.h>
#include <trx/game/lara/skin/common.h>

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
