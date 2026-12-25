#include <trx/game/items/anim.h>
#include <trx/game/items/col.h>
#include <trx/game/items/manager.h>
#include <trx/game/items/utils.h>
#include <trx/game/lara.h>
#include <trx/game/objects.h>
#include <trx/game/objects/property.h>
#include <trx/game/random.h>
#include <trx/game/sound.h>
#include <trx/game/spawn.h>

// clang-format off
#define M_TOUCH_RADIUS          512
#define M_DETONATE_FRAME        57
#define M_SOUND_CHANCE_MASK     3
// clang-format on

static int32_t M_GetOCB(const ITEM *const item)
{
    TRX_VALUE value;
    if (!ObjectProperty_GetItemValue(item, "ocb", &value)) {
        return 0;
    }
    return value.as_int;
}

static bool M_IsLandMine(const ITEM *const item)
{
    return !item->is_destroyed && M_GetOCB(item) == 0;
}

static void M_Explode(ITEM *const item, const bool with_sound)
{
    Spawn_Explosion(item->pos, item->room_num, false);
    if (with_sound) {
        Sound_Effect(SFX_MINE_EXPLOSION, &item->pos, SPM_NORMAL);
    }
    item->mesh_bits = 1;
    Item_Shatter(Item_GetIndex(item), (ITEM_SHATTER_ARGS) { .mesh_bits = -1 });
    Item_Destroy(Item_GetIndex(item));
}

static void M_DetonateAll(void)
{
    for (int16_t item_num = 0; item_num < Item_GetTotalCount(); item_num++) {
        ITEM *const item = Item_Get(item_num);
        if (item->object_id != O_MINE_TR4 || !M_IsLandMine(item)) {
            continue;
        }

        M_Explode(item, (Random_GetControl() & M_SOUND_CHANCE_MASK) == 0);
    }
}

static void M_Initialise(const int16_t item_num)
{
    ITEM *const item = Item_Get(item_num);
    if (M_GetOCB(item) == 0) {
        item->mesh_bits = 0;
    }
}

static void M_Collision(
    const int16_t item_num, ITEM *const lara_item, COLL_INFO *const coll)
{
    ITEM *const item = Item_Get(item_num);
    if (!M_IsLandMine(item)) {
        return;
    }

    if (Item_TestAnimEqual(lara_item, LA(LA_DETONATOR_USE))
        && Item_GetRelativeFrame(lara_item) >= M_DETONATE_FRAME) {
        M_DetonateAll();
    } else if (Item_TestBoundsCollide(item, lara_item, M_TOUCH_RADIUS)) {
        M_Explode(item, true);
        Item_SwitchToAnim(lara_item, LA(LA_DEATH_BLOWUP), 0);
        lara_item->current_anim_state = LS(LS_DEATH);
        lara_item->speed = 0;
        Lara_Kill();
    }
}

static void M_Setup(OBJECT *const obj)
{
    obj->initialise_func = M_Initialise;
    obj->collision_func = M_Collision;
    obj->save_flags = true;
}

REGISTER_OBJECT(O_MINE_TR4, M_Setup)
