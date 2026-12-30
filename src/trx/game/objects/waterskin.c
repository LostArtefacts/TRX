#include <trx/game/objects/waterskin.h>

#include <trx/core/utils.h>
#include <trx/game/inventory.h>
#include <trx/game/objects.h>

#define M_MAX_CAPACITY 5

typedef struct {
    OBJECT_ID option_id;
    int32_t capacity;
    OBJECT_ID pickups[M_MAX_CAPACITY + 1];
} M_WATERSKIN;

static const M_WATERSKIN m_Waterskins[] = {
    {
        .option_id = O_WATERSKIN_1_OPTION,
        .capacity = 3,
        .pickups = {
            O_WATERSKIN_1_EMPTY, O_WATERSKIN_1_1, O_WATERSKIN_1_2,
            O_WATERSKIN_1_3,
        },
    },
    {
        .option_id = O_WATERSKIN_2_OPTION,
        .capacity = 5,
        .pickups = {
            O_WATERSKIN_2_EMPTY, O_WATERSKIN_2_1, O_WATERSKIN_2_2,
            O_WATERSKIN_2_3, O_WATERSKIN_2_4, O_WATERSKIN_2_5,
        },
    },
};

static const M_WATERSKIN *M_Find(const OBJECT_ID option_id)
{
    for (int32_t i = 0; i < (int32_t)ARRAY_SIZE(m_Waterskins); i++) {
        if (m_Waterskins[i].option_id == option_id) {
            return &m_Waterskins[i];
        }
    }
    return nullptr;
}

bool Waterskin_IsOption(const OBJECT_ID option_id)
{
    return M_Find(option_id) != nullptr;
}

int32_t Waterskin_GetCapacity(const OBJECT_ID option_id)
{
    const M_WATERSKIN *const skin = M_Find(option_id);
    return skin == nullptr ? 0 : skin->capacity;
}

int32_t Waterskin_GetPickupLitres(const OBJECT_ID object_id)
{
    for (int32_t i = 0; i < (int32_t)ARRAY_SIZE(m_Waterskins); i++) {
        for (int32_t litres = 0; litres <= m_Waterskins[i].capacity; litres++) {
            if (m_Waterskins[i].pickups[litres] == object_id) {
                return litres;
            }
        }
    }
    return -1;
}

OBJECT_ID Waterskin_GetPickup(const OBJECT_ID option_id, const int32_t litres)
{
    const M_WATERSKIN *const skin = M_Find(option_id);
    if (skin == nullptr) {
        return NO_OBJECT;
    }
    return skin->pickups[MIN(MAX(litres, 0), skin->capacity)];
}

void Waterskin_RefreshModels(void)
{
    for (int32_t i = 0; i < (int32_t)ARRAY_SIZE(m_Waterskins); i++) {
        const OBJECT_ID option_id = m_Waterskins[i].option_id;
        const OBJECT_ID pickup_id =
            Waterskin_GetPickup(option_id, Inv_GetLitres(option_id));
        OBJECT *const option_obj = Object_Get(option_id);
        const OBJECT *const pickup_obj = Object_Get(pickup_id);
        if (!option_obj->loaded || !pickup_obj->loaded) {
            continue;
        }
        option_obj->mesh_count = pickup_obj->mesh_count;
        option_obj->mesh_idx = pickup_obj->mesh_idx;
        option_obj->bone_idx = pickup_obj->bone_idx;
        option_obj->frame_ofs = pickup_obj->frame_ofs;
        option_obj->frame_base = pickup_obj->frame_base;
        option_obj->anim_idx = pickup_obj->anim_idx;
        option_obj->anim_count = pickup_obj->anim_count;
    }
}
