#include <trx/game/objects/general/scales.h>

#include <trx/core/json/util/read_io.h>
#include <trx/core/json/util/write_io.h>
#include <trx/game/collision/common.h>
#include <trx/game/fx/droplets.h>
#include <trx/game/items.h>
#include <trx/game/lara.h>
#include <trx/game/lara/col.h>
#include <trx/game/lara/pour.h>
#include <trx/game/objects.h>
#include <trx/game/objects/property.h>
#include <trx/game/random.h>
#include <trx/game/rooms.h>
#include <trx/game/sound.h>

// clang-format off
#define M_HIT_RADIUS         100
#define M_FILL_SOUND_FRAME   51
#define M_FILL_END_FRAME     74
#define M_LOW_DRIP_START     44
#define M_LOW_DRIP_END       72
#define M_EQUAL_MASK         1
#define M_UNEQUAL_MASK       2
// clang-format on

typedef enum {
    M_STATE_IDLE = 1,
    M_STATE_EQUAL = 2,
    M_STATE_TOO_MUCH = 3,
    M_STATE_TOO_LITTLE = 4,
} M_STATE;

typedef struct {
    bool is_unequal_triggered;
} M_PRIV;

static const OBJECT_BOUNDS m_Bounds = {
    .shift = {
        .min = { .x = -1408, .y = 0, .z = -512, },
        .max = { .x = -640, .y = 0, .z = 0, },
    },
    .rot = {
        .min = { .x = -10 * DEG_1, .y = -30 * DEG_1, .z = -10 * DEG_1, },
        .max = { .x = +10 * DEG_1, .y = +30 * DEG_1, .z = +10 * DEG_1, },
    },
};

static const BOUNDS_16 m_PushBounds[] = {
    {
        .min = { .x = 640, .y = -1280, .z = -256, },
        .max = { .x = 1280, .y = 0, .z = 384, },
    },
    {
        .min = { .x = -256, .y = -1280, .z = -256, },
        .max = { .x = 256, .y = 0, .z = 384, },
    },
    {
        .min = { .x = -1280, .y = -1280, .z = -256, },
        .max = { .x = -640, .y = 0, .z = 384, },
    },
};

static int32_t M_GetLitres(const ITEM *const item)
{
    TRX_VALUE ocb = {};
    if (!ObjectProperty_GetItemValue(item, "ocb", &ocb)
        || ocb.type != TVT_S32) {
        return 0;
    }
    return ocb.as_int;
}

static RESULT M_LoadPriv(ITEM *const item, JSON_READ_IO *const io)
{
    M_PRIV *const p = item->priv;
    SHOULD(JSON_READ_OPT(io, "is_unequal_triggered", &p->is_unequal_triggered));
    return OK;
}

static void M_SavePriv(const ITEM *const item, JSON_WRITE_IO *const io)
{
    const M_PRIV *const p = item->priv;
    JSONW_WRITE(io, "is_unequal_triggered", p->is_unequal_triggered);
}

static OBJECT_BOUNDS M_Bounds(const ITEM *const item)
{
    return m_Bounds;
}

static void M_ResetTarget(const ITEM *const item)
{
    const int16_t item_num = Item_GetIndex(item);
    int16_t room_num = item->room_num;
    const SECTOR *const sector = Room_GetSector(item->pos, &room_num);
    if (sector->trigger == nullptr) {
        return;
    }

    int16_t target_num = NO_ITEM;
    for (const TRIGGER_CMD *cmd = sector->trigger->command; cmd != nullptr;
         cmd = cmd->next_cmd) {
        const int16_t cmd_item_num = (int16_t)(intptr_t)cmd->parameter;
        if (cmd->type == TO_ITEM && cmd_item_num != item_num
            && Item_Get(cmd_item_num)->object_id != O_FLAME_EMITTER_TR4_WALL) {
            target_num = cmd_item_num;
        }
    }

    if (target_num != NO_ITEM) {
        Item_Get(target_num)->trigger = (ITEM_TRIGGER_STATE) {
            .mask = M_UNEQUAL_MASK,
        };
    }
}

static void M_Control(const int16_t item_num)
{
    ITEM *const item = Item_Get(item_num);
    M_PRIV *const p = item->priv;

    if (Item_TestFrameEqual(item, -1)) {
        if (item->current_anim_state != M_STATE_IDLE
            && !p->is_unequal_triggered) {
            int32_t required_mask = M_UNEQUAL_MASK;
            if (item->current_anim_state == M_STATE_EQUAL) {
                required_mask = M_EQUAL_MASK;
                Item_RemoveSimulated(item_num);
            } else {
                p->is_unequal_triggered = true;
            }
            Room_TestHeavyTriggers(item, required_mask);
        } else if (Item_TestAnimEqual(item, 0)) {
            Item_RemoveSimulated(item_num);
            p->is_unequal_triggered = false;
        }
    }

    Item_Animate(item);
}

static void M_PushLara(const ITEM *const item, COLL_INFO *const coll)
{
    for (size_t i = 0; i < ARRAY_SIZE(m_PushBounds); i++) {
        Lara_Col_ItemPushEx(item, coll, false, false, &m_PushBounds[i]);
    }
}

static void M_Drip(const ITEM *const lara_item)
{
    XYZ_32 pos = {};
    if (!Lara_GetMeshPos(LM_HAND_L, &pos)) {
        return;
    }

    const RGB_888 color = {
        .r = (Random_GetControl() & 0xF) + 24,
        .g = (Random_GetControl() & 0xF) + 44,
        .b = (Random_GetControl() & 0xF) + 56,
    };
    const int16_t y_vel = (Random_GetControl() & 0x1F) + 32;
    const uint8_t gravity = (Random_GetControl() & 0x1F) + 32;
    const uint8_t life = (Random_GetControl() & 0x1F) + 16;
    FX_Droplet_Create(pos, lara_item->room_num, color, y_vel, gravity, life);
}

static void M_ReceivePour(
    ITEM *const item, ITEM *const lara_item, const int32_t litres)
{
    if (Item_TestAnimEqual(lara_item, LA(LA_POUR_WATERSKIN_LOW))) {
        Item_SwitchToAnim(lara_item, LA(LA_POUR_WATERSKIN_HIGH), 0);
    } else if (Item_TestFrameEqual(lara_item, M_FILL_SOUND_FRAME)) {
        Sound_Effect(SFX_POUR, &lara_item->pos, SPM_NORMAL);
    } else if (Item_TestFrameEqual(lara_item, M_FILL_END_FRAME)) {
        Item_AddSimulated(Item_GetIndex(item));
        const int32_t ocb = M_GetLitres(item);
        if (litres < ocb) {
            item->goal_anim_state = M_STATE_TOO_LITTLE;
        } else if (litres == ocb) {
            item->goal_anim_state = M_STATE_EQUAL;
        } else {
            item->goal_anim_state = M_STATE_TOO_MUCH;
        }
    }
}

static void M_Collision(
    const int16_t item_num, ITEM *const lara_item, COLL_INFO *const coll)
{
    ITEM *const item = Item_Get(item_num);
    if (Lara_TestBoundsCollide(item, M_HIT_RADIUS)) {
        const bool is_pouring =
            Item_TestAnimEqual(lara_item, LA(LA_POUR_WATERSKIN_LOW))
            || Item_TestAnimEqual(lara_item, LA(LA_POUR_WATERSKIN_HIGH));
        if (is_pouring && item->current_anim_state == M_STATE_IDLE) {
            const int16_t old_rot_y = item->rot.y;
            item->rot.y = (int16_t)((lara_item->rot.y + DEG_45) & 0xC000);
            const OBJECT_BOUNDS bounds = M_Bounds(item);
            if (Lara_TestPosition(item, &bounds)) {
                M_ReceivePour(item, lara_item, Lara_Pour_GetLitres());
            }
            item->rot.y = old_rot_y;
        } else {
            M_PushLara(item, coll);
        }
    }

    if ((Item_TestAnimEqual(lara_item, LA(LA_POUR_WATERSKIN_LOW))
         && Item_TestFrameRange(lara_item, M_LOW_DRIP_START, M_LOW_DRIP_END))
        || (Item_TestAnimEqual(lara_item, LA(LA_POUR_WATERSKIN_HIGH))
            && Item_TestFrameRange(
                lara_item, M_FILL_SOUND_FRAME, M_FILL_END_FRAME))) {
        M_Drip(lara_item);
    }
}

static void M_Setup(OBJECT *const obj)
{
    obj->collision_func = M_Collision;
    obj->control_func = M_Control;
    obj->bounds_func = M_Bounds;
    obj->priv_size = sizeof(M_PRIV);
    obj->priv_load_func = M_LoadPriv;
    obj->priv_save_func = M_SavePriv;
    obj->save_flags = true;
    obj->save_anim = true;
}

bool Scales_ResetTipped(void)
{
    for (int32_t i = 0; i < Item_GetTotalCount(); i++) {
        ITEM *const item = Item_Get(i);
        if (item->object_id != O_SCALES) {
            continue;
        }

        const M_PRIV *const p = item->priv;
        if (p->is_unequal_triggered && Item_TestFrameEqual(item, -1)
            && !Item_TestAnimEqual(item, 0)) {
            M_ResetTarget(item);
            item->goal_anim_state = M_STATE_IDLE;
            return true;
        }
    }
    return false;
}

REGISTER_OBJECT(O_SCALES, M_Setup)
