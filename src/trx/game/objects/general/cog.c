#include <trx/game/lara.h>
#include <trx/game/objects.h>
#include <trx/game/objects/general/animating.h>
#include <trx/game/random.h>
#include <trx/game/rooms.h>
#include <trx/game/spawn.h>
#include <trx/version.h>

#define M_DAMAGE 10

typedef enum {
    COG_STATE_INACTIVE = 0,
    COG_STATE_ACTIVE = 1,
} COG_STATE;

static void M_Control(const int16_t item_num)
{
    ITEM *const item = Item_Get(item_num);
    if (Item_IsTriggerActive(item)) {
        item->goal_anim_state = COG_STATE_ACTIVE;
    } else {
        item->goal_anim_state = COG_STATE_INACTIVE;
    }

    Item_Animate(item);

    int16_t room_num = item->room_num;
    Room_GetSector(item->pos, &room_num);
    Item_UpdateRoom(item_num, room_num);
}

static void M_CollisionTR4(
    const int16_t item_num, ITEM *const lara_item, COLL_INFO *const coll)
{
    const ITEM *const item = Item_Get(item_num);
    if (!item->is_visible || !Lara_TestBoundsCollide(item, coll->radius)) {
        return;
    }

    if (Item_IsTriggerActiveRO(item)) {
        const int32_t x = lara_item->pos.x + (Random_GetControl() & 0x3F) - 32;
        const int32_t y = item->pos.y + (Random_GetControl() & 0x1F) - 16;
        const int32_t z = lara_item->pos.z + (Random_GetControl() & 0x3F) - 32;
        const int16_t speed = (Random_GetControl() & 3) + 2;
        const int16_t angle = Random_GetControl() * 2;
        Spawn_Blood(x, y, z, speed, angle, lara_item->room_num);
        Lara_TakeDamage(M_DAMAGE, false);
    } else if (coll->enable_baddie_push) {
        Lara_Col_ItemPush(item, coll, false, false);
    }
}

static void M_Setup(OBJECT *const obj)
{
    obj->control_func = M_Control;
    obj->save_flags = true;

    if (g_TRVersion == 4) {
        obj->control_func = Animating_Control;
        obj->collision_func = M_CollisionTR4;
        obj->save_anim = true;
    }
}

REGISTER_OBJECT(O_COG_1, M_Setup)
REGISTER_OBJECT(O_COG_2, M_Setup)
REGISTER_OBJECT(O_COG_3, M_Setup)
