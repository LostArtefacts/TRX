#include <trx/game/objects/general/clockwork_beetle.h>

#include <trx/core/json/util/read_io.h>
#include <trx/core/json/util/write_io.h>
#include <trx/core/math.h>
#include <trx/game/collision.h>
#include <trx/game/const.h>
#include <trx/game/fx/debris.h>
#include <trx/game/inventory.h>
#include <trx/game/items.h>
#include <trx/game/lara.h>
#include <trx/game/objects.h>
#include <trx/game/objects/general/mapper.h>
#include <trx/game/objects/general/pickup.h>
#include <trx/game/random.h>
#include <trx/game/rooms.h>
#include <trx/game/rooms/utils.h>
#include <trx/game/sound.h>

// clang-format off
#define M_PUT_HIDDEN_FRAMES  14
#define M_PUT_RELEASE_FRAME  104
#define M_PUT_TILT           (-12740)
#define M_PUT_HAND_OFFSET_Z  (-32)
#define M_WOBBLE_TIME        150
#define M_TURN_STEP          256
#define M_ARRIVE_DIST        8
#define M_SLOW_DIST_SQR      0x19000
#define M_MAX_SPEED          32
#define M_DEBRIS_FACES       128
#define M_SHADE              (-0x3DF0)
// clang-format on

typedef enum {
    M_PHASE_TURN_TO_CENTRE,
    M_PHASE_WALK_TO_CENTRE,
    M_PHASE_TURN_TO_EXIT,
    M_PHASE_WALK_OUT,
    M_PHASE_WALK_BACK,
    M_PHASE_DONE,
} M_PHASE;

typedef struct {
    bool on_mapper;
    uint16_t exit_yaw;
    int32_t phase;
    int32_t timer;
    int32_t frame;
} M_PRIV;

static RESULT M_LoadPriv(ITEM *const item, JSON_READ_IO *const io)
{
    M_PRIV *const p = item->priv;
    MUST(JSON_READ_OPT(io, "on_mapper", &p->on_mapper));
    MUST(JSON_READ_OPT(io, "exit_yaw", &p->exit_yaw));
    MUST(JSON_READ_OPT(io, "phase", &p->phase));
    MUST(JSON_READ_OPT(io, "timer", &p->timer));
    return OK;
}

static void M_SavePriv(const ITEM *const item, JSON_WRITE_IO *const io)
{
    const M_PRIV *const p = item->priv;
    JSONW_WRITE(io, "on_mapper", p->on_mapper);
    JSONW_WRITE(io, "exit_yaw", p->exit_yaw);
    JSONW_WRITE(io, "phase", p->phase);
    JSONW_WRITE(io, "timer", p->timer);
}

static int16_t M_FindMapper(const ITEM *const item)
{
    int16_t item_num = Room_Get(item->room_num)->item_num;
    while (item_num != NO_ITEM) {
        const ITEM *const other = Item_Get(item_num);
        if (other->object_id == O_MAPPER
            && Item_IsNearby(item, other, WALL_L)) {
            return item_num;
        }
        item_num = other->next_item;
    }
    return NO_ITEM;
}

static XZ_32 M_GetCentreOffset(const ITEM *const item)
{
    const int32_t centre_x = ROUND_TO_SECTOR_MID(item->pos.x);
    const int32_t centre_z = ROUND_TO_SECTOR_MID(item->pos.z);
    return (XZ_32) { .x = centre_x - item->pos.x, .z = centre_z - item->pos.z };
}

static bool M_IsAtCentre(const XZ_32 offset)
{
    return ABS(offset.x) < M_ARRIVE_DIST && ABS(offset.z) < M_ARRIVE_DIST;
}

static void M_SnapToCentre(ITEM *const item)
{
    item->pos.x = ROUND_TO_SECTOR_MID(item->pos.x);
    item->pos.z = ROUND_TO_SECTOR_MID(item->pos.z);
}

static bool M_TurnToward(ITEM *const item, const uint16_t angle)
{
    int32_t delta = angle - (uint16_t)item->rot.y;
    if (ABS(delta) > DEG_180) {
        delta = (uint16_t)item->rot.y - angle;
    }
    if (ABS(delta) < M_TURN_STEP) {
        item->rot.y = angle;
        return true;
    }
    item->rot.y += delta < 0 ? -M_TURN_STEP : M_TURN_STEP;
    return false;
}

static void M_Walk(ITEM *const item)
{
    item->pos = XYZ_32_OffsetYaw(item->pos, item->rot.y, item->speed);
}

static void M_Explode(const int16_t item_num)
{
    ITEM *const item = Item_Get(item_num);
    Sound_Effect(SFX_BEETLE_CLK_EXP, &item->pos, SPM_NORMAL);
    Sound_Effect(SFX_HIT_ROCK, &item->pos, SPM_NORMAL);
    XYZ_32 pos = {};
    Collide_GetJointAbsPosition(item, &pos, 0);
    FX_Debris_ShatterItem(
        &(SHATTER_ITEM) {
            .pos = pos,
            .mesh = Object_GetMesh(Object_Get(item->object_id)->mesh_idx),
            .bit = ITEM_MESH(0),
            .yaw = item->rot.y,
            .shade = M_SHADE,
        },
        M_DEBRIS_FACES, item->room_num, 0);
    Item_Destroy(item_num);
}

static void M_ControlWobble(const int16_t item_num, const bool bounced)
{
    ITEM *const item = Item_Get(item_num);
    M_PRIV *const p = item->priv;
    const LARA_INFO *const lara = Lara_GetLaraInfo();

    item->rot.z = Math_Sin((p->frame & 7) << 13) >> 1;
    if (p->timer != 0) {
        p->timer--;
    }

    if (lara->beetle_uses != 0) {
        int32_t spin =
            p->timer > M_WOBBLE_TIME / 2 ? M_WOBBLE_TIME - p->timer : p->timer;
        item->rot.y += spin << 5;
        spin >>= 1;
        if (bounced && p->timer > 30 && spin != 0) {
            item->fall_speed = -((spin >> 1) + Random_GetControl() % spin);
        }
        return;
    }

    item->rot.z <<= 1;
    const int32_t spin = (M_WOBBLE_TIME - p->timer) >> 1;
    item->rot.y += spin << 7;
    if (bounced && spin != 0) {
        item->fall_speed = -((spin >> 1) + Random_GetControl() % spin);
    } else if (p->timer < 30) {
        M_Explode(item_num);
    }
}

static void M_ControlPath(const int16_t item_num)
{
    ITEM *const item = Item_Get(item_num);
    M_PRIV *const p = item->priv;
    LARA_INFO *const lara = Lara_GetLaraInfo();

    item->rot.z = Math_Sin((p->frame & 15) << 12) >> 2;

    switch (p->phase) {
    case M_PHASE_TURN_TO_CENTRE: {
        const XZ_32 offset = M_GetCentreOffset(item);
        if (M_IsAtCentre(offset)) {
            M_SnapToCentre(item);
            p->phase = M_PHASE_TURN_TO_EXIT;
        } else if (
            M_TurnToward(item, (uint16_t)Math_Atan(offset.z, offset.x))) {
            p->phase = M_PHASE_WALK_TO_CENTRE;
        }
        break;
    }

    case M_PHASE_WALK_TO_CENTRE:
    case M_PHASE_WALK_BACK: {
        const XZ_32 offset = M_GetCentreOffset(item);
        if (M_IsAtCentre(offset)) {
            M_SnapToCentre(item);
            if (p->phase == M_PHASE_WALK_TO_CENTRE) {
                p->phase = M_PHASE_TURN_TO_EXIT;
                break;
            }

            if (lara->beetle_uses > 0) {
                lara->beetle_uses--;
            }
            p->phase = M_PHASE_DONE;
            const int16_t mapper_num = M_FindMapper(item);
            if (mapper_num != NO_ITEM) {
                Mapper_SetClaimed(Item_Get(mapper_num), true);
            }
            break;
        }

        item->rot.y = Math_Atan(offset.z, offset.x);
        if (offset.x * offset.x + offset.z * offset.z < M_SLOW_DIST_SQR) {
            if (item->speed > 4) {
                item->speed -= p->phase == M_PHASE_WALK_BACK ? 2 : 1;
            } else if (item->speed < 4) {
                item->speed++;
            }
        } else if (item->speed < M_MAX_SPEED) {
            item->speed++;
        }
        M_Walk(item);
        break;
    }

    case M_PHASE_TURN_TO_EXIT:
        if (M_TurnToward(item, p->exit_yaw)) {
            p->phase = M_PHASE_WALK_OUT;
        }
        break;

    case M_PHASE_WALK_OUT:
        if (item->speed < M_MAX_SPEED) {
            item->speed++;
        }
        M_Walk(item);
        if (!lara->on_beetle_floor) {
            p->timer = 1;
        } else if (p->timer != 0) {
            p->phase = M_PHASE_WALK_BACK;
        }
        break;

    default:
        break;
    }
}

static void M_Control(const int16_t item_num)
{
    ITEM *const item = Item_Get(item_num);
    M_PRIV *const p = item->priv;
    const ITEM *const lara_item = Lara_GetItem();
    p->frame++;

    if (Item_TestAnimEqual(lara_item, LA(LA_BEETLE_PUT))) {
        const int16_t frame = Item_GetRelativeFrame(lara_item);
        if (frame < M_PUT_HIDDEN_FRAMES) {
            Item_SetVisible(item, false);
            return;
        }

        if (frame < M_PUT_RELEASE_FRAME) {
            XYZ_32 pos = { .x = 0, .y = 0, .z = M_PUT_HAND_OFFSET_Z };
            if (Lara_GetMeshPos(LM_HAND_R, &pos)) {
                item->pos = pos;
            }
            item->rot.y = lara_item->rot.y;
            item->rot.z = M_PUT_TILT;
            Item_SetVisible(item, true);
            return;
        }

        if (frame == M_PUT_RELEASE_FRAME) {
            int16_t room_num = item->room_num;
            const SECTOR *const sector = Room_GetSector(item->pos, &room_num);
            const int32_t height = Room_GetHeight(sector, item->pos);
            if (ABS(lara_item->pos.y - height) > 64) {
                item->pos = lara_item->pos;
            }
            return;
        }
    }

    Sound_Effect(SFX_BEETLE_CLK_WHIRR, &item->pos, SPM_NORMAL);
    item->fall_speed += 12;
    item->pos.y += item->fall_speed;

    int16_t room_num = item->room_num;
    const SECTOR *const sector = Room_GetSector(item->pos, &room_num);
    const int32_t height = Room_GetHeight(sector, item->pos);
    bool bounced = false;
    if (item->pos.y > height) {
        item->pos.y = height;
        item->fall_speed = item->fall_speed > 32 ? -item->fall_speed >> 1 : 0;
        bounced = true;
    }
    if (room_num != item->room_num) {
        Item_UpdateRoom(item_num, room_num);
    }
    Room_TestTriggersEx(item, false);

    if (p->on_mapper) {
        M_ControlPath(item_num);
    } else {
        M_ControlWobble(item_num, bounced);
    }
}

static void M_Setup(OBJECT *const obj)
{
    obj->control_func = M_Control;
    obj->collision_func = Pickup_Collision;
    obj->bounds_func = Pickup_Bounds;
    obj->priv_size = sizeof(M_PRIV);
    obj->priv_load_func = M_LoadPriv;
    obj->priv_save_func = M_SavePriv;
    obj->save_position = true;
    obj->save_flags = true;
}

RESULT ClockworkBeetle_Place(void)
{
    ITEM *const lara_item = Lara_GetItem();
    LARA_INFO *const lara = Lara_GetLaraInfo();
    FAIL_IF(
        lara_item->current_anim_state != LS(LS_STOP)
            || !Item_TestAnimEqual(lara_item, LA(LA_STAND_IDLE))
            || lara_item->gravity || lara->gun_status != LGS_ARMLESS,
        "Lara is not standing still with free hands");

    const int16_t item_num = Item_Create();
    FAIL_IF(item_num == NO_ITEM, "no free item slot for the beetle");

    ITEM *const item = Item_Get(item_num);
    item->object_id = O_CLOCKWORK_BEETLE;
    item->room_num = lara_item->room_num;
    item->pos = lara_item->pos;
    Item_Initialise(item_num);
    item->shade.value_1 = M_SHADE;
    item->rot.y = lara_item->rot.y;

    M_PRIV *const p = item->priv;
    if (lara->beetle_uses != 0 && lara->on_beetle_floor) {
        p->on_mapper = true;
        const int16_t mapper_num = M_FindMapper(item);
        if (mapper_num != NO_ITEM) {
            ITEM *const mapper = Item_Get(mapper_num);
            p->exit_yaw = (uint16_t)(mapper->rot.y + DEG_180);
            if (Mapper_IsClaimed(mapper)) {
                p->on_mapper = false;
            } else {
                Mapper_SetClaimed(mapper, true);
            }
        }
    }
    if (!p->on_mapper) {
        p->timer = M_WOBBLE_TIME;
    }
    Item_AddSimulated(item_num);
    Inv_RemoveItem(O_CLOCKWORK_BEETLE);

    Item_SwitchToAnim(lara_item, LA(LA_BEETLE_PUT), 0);
    lara_item->current_anim_state = LS(LS_CONTROLLED);
    lara_item->goal_anim_state = LS(LS_CONTROLLED);
    lara->gun_status = LGS_HANDS_BUSY;
    return OK;
}

bool ClockworkBeetle_CanPickUp(const ITEM *const item)
{
    const M_PRIV *const p = item->priv;
    return !p->on_mapper || p->phase == M_PHASE_DONE;
}

REGISTER_OBJECT(O_CLOCKWORK_BEETLE, M_Setup)
