#include <trx/game/items/walkable.h>
#include <trx/game/lara.h>
#include <trx/game/rooms.h>
#include <trx/game/sound.h>

#define M_INTACT_BITS (ITEM_MESH(0))
#define M_NUM_SECTORS 4
#define M_HEIGHT_STEP (STEP_L / 8) // = 32
#define M_SHATTER_SPEED 8

typedef struct {
    int32_t count;
    XYZ_32 positions[M_NUM_SECTORS];
} M_PRIV;

static void M_SetFootprint(const ITEM *const item, M_PRIV *const p)
{
    XZ_32 step_x;
    XZ_32 step_z;
    switch (item->rot.y) {
    case 0:
        step_x = (XZ_32) { .x = -1, .z = 0 };
        step_z = (XZ_32) { .x = 0, .z = +1 };
        break;
    case DEG_90:
    case -DEG_180:
        step_x = (XZ_32) { .x = +1, .z = 0 };
        step_z = (XZ_32) { .x = 0, .z = -1 };
        break;
    case -DEG_90:
        step_x = (XZ_32) { .x = -1, .z = 0 };
        step_z = (XZ_32) { .x = 0, .z = -1 };
        break;
    default:
        p->count = 0;
        return;
    }

    p->count = 0;
    for (int32_t i = 0; i < 2; i++) {
        for (int32_t j = 0; j < 2; j++) {
            p->positions[p->count++] = (XYZ_32) {
                .x = item->pos.x + (step_x.x * i + step_z.x * j) * WALL_L,
                .y = item->pos.y,
                .z = item->pos.z + (step_x.z * i + step_z.z * j) * WALL_L,
            };
        }
    }
}

static bool M_IsWithinFootprint(const ITEM *const item, const XYZ_32 pos)
{
    const M_PRIV *const p = item->priv;
    for (int32_t i = 0; i < p->count; i++) {
        if ((p->positions[i].x >> WALL_SHIFT) == (pos.x >> WALL_SHIFT)
            && (p->positions[i].z >> WALL_SHIFT) == (pos.z >> WALL_SHIFT)) {
            return true;
        }
    }
    return false;
}

static void M_Initialise(const int16_t item_num)
{
    ITEM *const item = Item_Get(item_num);
    item->mesh_bits = M_INTACT_BITS;
    M_SetFootprint(item, item->priv);
    Walkable_AllocateNodes(item, M_NUM_SECTORS);
}

static void M_AddWalkable(const int16_t item_num)
{
    const ITEM *const item = Item_Get(item_num);
    const M_PRIV *const p = item->priv;
    for (int32_t i = 0; i < p->count; i++) {
        Walkable_Add(item_num, p->positions[i]);
    }
}

static int32_t M_GetFloorHeight(
    const ITEM *const item, const XYZ_32 pos, const int32_t height,
    const ROOM_HEIGHT_CTX *const ctx)
{
    if (!M_IsWithinFootprint(item, pos)) {
        return height;
    }
    if (pos.y > item->pos.y + M_HEIGHT_STEP || item->pos.y >= height) {
        return height;
    }
    return item->pos.y;
}

static int32_t M_GetCeilingHeight(
    const ITEM *const item, const XYZ_32 pos, const int32_t height,
    const ROOM_HEIGHT_CTX *const ctx)
{
    if (!M_IsWithinFootprint(item, pos)) {
        return height;
    }
    if (pos.y <= item->pos.y + M_HEIGHT_STEP || item->pos.y <= height) {
        return height;
    }
    return item->pos.y + STEP_L;
}

static void M_Control(const int16_t item_num)
{
    ITEM *const item = Item_Get(item_num);
    const ITEM *const lara_item = Lara_GetItem();
    if (!Item_IsTriggerActive(item) || !Lara_Vehicle_IsMounted()
        || lara_item->pos.y != item->pos.y
        || !M_IsWithinFootprint(item, lara_item->pos)) {
        return;
    }

    Sound_Effect(SFX_VEHICLE_HIT_OBJECT, &item->pos, SPM_NORMAL);
    item->mesh_bits = -1;
    Item_Shatter(
        item_num,
        (ITEM_SHATTER_ARGS) {
            .mesh_bits = ~M_INTACT_BITS,
            .gib_flags = GIB_DEBRIS,
            .speed = M_SHATTER_SPEED,
            .fall_speed = M_SHATTER_SPEED,
        });
    Item_Destroy(item_num);
    Walkable_Remove(item_num);
}

static void M_HandleSave(ITEM *const item, const SAVEGAME_STAGE stage)
{
    if (stage == SAVEGAME_STAGE_AFTER_LOAD && item->is_destroyed) {
        Walkable_Remove(Item_GetIndex(item));
    }
}

static void M_Setup(OBJECT *const obj)
{
    if (!obj->loaded) {
        return;
    }

    obj->initialise_func = M_Initialise;
    obj->control_func = M_Control;
    obj->collision_func = Object_Collision;
    obj->add_walkable_func = M_AddWalkable;
    obj->floor_height_func = M_GetFloorHeight;
    obj->ceiling_height_func = M_GetCeilingHeight;
    obj->handle_save_func = M_HandleSave;
    obj->priv_size = sizeof(M_PRIV);
    obj->save_flags = true;
}

REGISTER_OBJECT(O_SMASHABLE_VEHICLE_FLOOR, M_Setup)
