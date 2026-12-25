#include <trx/core/json/util/read_io.h>
#include <trx/core/json/util/write_io.h>
#include <trx/game/camera.h>
#include <trx/game/lara.h>
#include <trx/game/objects.h>
#include <trx/game/random.h>
#include <trx/game/sound.h>
#include <trx/game/spawn.h>

// clang-format off
#define M_RUMBLE_TIME   60
#define M_RUMBLE_OFFSET 92
#define M_LAND_FRAME    8
#define M_LAND_BOUNCE   -96
#define M_BLOOD_COUNT   12
// clang-format on

typedef struct {
    int32_t rumble_timer;
} M_PRIV;

static RESULT M_LoadPriv(ITEM *const item, JSON_READ_IO *const io)
{
    M_PRIV *const p = item->priv;
    MUST(JSON_READ_OPT(io, "rumble_timer", &p->rumble_timer));
    return OK;
}

static void M_SavePriv(const ITEM *const item, JSON_WRITE_IO *const io)
{
    const M_PRIV *const p = item->priv;
    JSONW_WRITE(io, "rumble_timer", p->rumble_timer);
}

static void M_Control(const int16_t item_num)
{
    ITEM *const item = Item_Get(item_num);
    if (!Item_IsTriggerActive(item)) {
        return;
    }

    M_PRIV *const p = item->priv;
    if (p->rumble_timer < M_RUMBLE_TIME) {
        Sound_Effect(SFX_EARTHQUAKE_LOOP, &item->pos, SPM_NORMAL);
        g_Camera.bounce = (p->rumble_timer - M_RUMBLE_OFFSET) >> 1;
        p->rumble_timer++;
        return;
    }

    if (Item_TestFrameEqual(item, M_LAND_FRAME)) {
        g_Camera.bounce = M_LAND_BOUNCE;
    }
    Item_Animate(item);
}

static void M_Collision(
    const int16_t item_num, ITEM *const lara_item, COLL_INFO *const coll)
{
    ITEM *const item = Item_Get(item_num);
    if (!Lara_TestBoundsCollide(item, coll->radius)
        || !Collide_TestCollision(item, lara_item)) {
        return;
    }

    if (Item_GetRelativeFrame(item) > M_LAND_FRAME) {
        if (lara_item->hit_points > 0) {
            Lara_Col_ItemPush(item, coll, false, true);
        }
        return;
    }

    item->frame_num += 2;
    Lara_Kill();
    lara_item->current_anim_state = LS(LS_DEATH);
    lara_item->goal_anim_state = LS(LS_DEATH);
    Item_SwitchToAnim(lara_item, LA(LA_STAND_DEATH), 50);
    lara_item->fall_speed = 0;
    lara_item->speed = 0;
    for (int32_t i = 0; i < M_BLOOD_COUNT; i++) {
        Spawn_Blood(
            lara_item->pos.x, lara_item->pos.y - 128, lara_item->pos.z, 3,
            Random_GetControl() << 1, lara_item->room_num);
    }
}

static void M_Setup(OBJECT *const obj)
{
    if (!obj->loaded) {
        return;
    }

    obj->collision_func = M_Collision;
    obj->control_func = M_Control;

    obj->priv_size = sizeof(M_PRIV);
    obj->priv_load_func = M_LoadPriv;
    obj->priv_save_func = M_SavePriv;
    obj->save_anim = true;
    obj->save_flags = true;
}

REGISTER_OBJECT(O_FALLING_CEILING_3, M_Setup)
