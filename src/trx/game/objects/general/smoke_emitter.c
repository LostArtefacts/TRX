#include <trx/config.h>
#include <trx/core/json/util/read_io.h>
#include <trx/core/json/util/write_io.h>
#include <trx/game/fx/bubble.h>
#include <trx/game/lara.h>
#include <trx/game/objects.h>
#include <trx/game/output.h>
#include <trx/game/random.h>
#include <trx/game/rooms.h>
#include <trx/game/sparks.h>
#include <trx/version.h>

#define M_BUBBLE_STREAM_OCB 1
#define M_JET_OCB_FLAG 8
#define M_BUBBLE_STREAM_BUBBLES 20

typedef struct {
    // How many bubbles are left in the current burst.
    int16_t burst_left;
    // Whether the emitter releases bubbles on its own, without a burst.
    bool is_stream;
} M_STEAM_PRIV;

static int32_t M_GetOCB(const ITEM *const item)
{
    TRX_VALUE value = {};
    if (!ObjectProperty_GetItemValue(item, "ocb", &value)
        || value.type != TVT_S32) {
        return 0;
    }
    return value.as_int;
}

static void M_InitialiseSteam(const int16_t item_num)
{
    ITEM *const item = Item_Get(item_num);
    M_STEAM_PRIV *const p = item->priv;
    if (g_TRVersion != 4 || !Room_Get(item->room_num)->flags.underwater) {
        return;
    }

    const int32_t ocb = M_GetOCB(item);
    if ((ocb & M_JET_OCB_FLAG) != 0) {
        p->burst_left = ocb >> 4;
    } else if (ocb == M_BUBBLE_STREAM_OCB) {
        p->burst_left = M_BUBBLE_STREAM_BUBBLES;
        p->is_stream = true;
    }
}

static void M_ControlBubbles(ITEM *const item)
{
    M_STEAM_PRIV *const p = item->priv;
    const bool is_big = M_GetOCB(item) == M_BUBBLE_STREAM_OCB;

    if (p->burst_left == 0 && (Random_GetControl() & 0x1F) != 0 && !is_big) {
        if ((Random_GetControl() & 0x1F) == 0) {
            p->burst_left = (Random_GetControl() & 3) + 4;
        }
        return;
    }

    if ((Random_GetControl() & 3) != 0 && !p->is_stream) {
        return;
    }

    const XYZ_32 pos = {
        .x = item->pos.x + (Random_GetControl() & 0x3F) - 32,
        .y = item->pos.y - (Random_GetControl() & 0x1F) - 16,
        .z = item->pos.z + (Random_GetControl() & 0x3F) - 32,
    };
    if (is_big) {
        FX_Bubble_Create(pos, item->room_num, 15, 15);
    } else {
        FX_Bubble_Create(pos, item->room_num, 8, 7);
    }
    if (p->burst_left != 0) {
        p->burst_left--;
        if (p->burst_left == 0) {
            p->is_stream = false;
        }
    }
}

static void M_Control(const int16_t item_num)
{
    ITEM *const item = Item_Get(item_num);
    ITEM *const lara_item = Lara_GetItem();

    int32_t time = Output_GetTimeInGame();
    if (!Item_IsTriggerActive(item)) {
        return;
    }

    if (g_TRVersion == 4 && item->object_id == O_STEAM_EMITTER
        && Room_Get(item->room_num)->flags.underwater) {
        M_ControlBubbles(item);
        return;
    }

    if ((time % 4) || (item->object_id == O_STEAM_EMITTER && (time % 8))) {
        return;
    }

    if (!Sparks_IsPosInRange(item->pos, 16)) {
        return;
    }

    SPARK *const spark =
        Sparks_InitialiseSpriteSpark(SPARK_TYPE_EXPLOSION, SPARK_CONTEXT_SMOKE);
    if (spark == nullptr) {
        return;
    }

    spark->src_color.r = 0;
    spark->src_color.g = 0;
    spark->src_color.b = 0;
    spark->dst_color.r = 32;
    spark->dst_color.g = 32;
    spark->dst_color.b = 32;

    spark->fade_to_black = 64;
    spark->col_fade_speed = (Random_GetControl() & 7) + 16;
    spark->life = (Random_GetControl() & 0xF) + 96;
    spark->s_life = spark->life;

    if (item->object_id == O_SMOKE_EMITTER_BLACK
        && g_Config.visuals.fix_smoke_emitters) {
        spark->draw_type = DRAW_BLEND_SUB;
    } else {
        spark->draw_type = DRAW_BLEND_ADD;
    }

    spark->extras = 0;
    spark->dynamic = -1;
    spark->pos.x = item->pos.x + (Random_GetControl() & 0xF) - 8;
    spark->pos.y = item->pos.y + (Random_GetControl() & 0xF) - 8;
    spark->pos.z = item->pos.z + (Random_GetControl() & 0xF) - 8;
    spark->vel.x = (Random_GetControl() & 0xFF) - 128;
    spark->vel.y = -16 - (Random_GetControl() & 0xF);
    spark->vel.z = (Random_GetControl() & 0xFF) - 128;
    spark->friction = 4;

    if (Random_GetControl() & 1) {
        spark->flags = SPARK_F_ALT_SPRITE | SPARK_F_OUTSIDE | SPARK_F_ROTATE
            | SPARK_F_SPRITE | SPARK_F_SCALE;
        spark->rot_angle = Random_GetControl() & 0xFFF;

        if (Random_GetControl() & 1) {
            spark->rot_add = -4 - (Random_GetControl() & 7);
        } else {
            spark->rot_add = (Random_GetControl() & 7) + 4;
        }
    } else {
        spark->flags = SPARK_F_ALT_SPRITE | SPARK_F_OUTSIDE | SPARK_F_SPRITE
            | SPARK_F_SCALE;
    }

    spark->scalar = 3;
    spark->gravity = -8 - (Random_GetControl() & 7);
    spark->max_y_vel = -4 - (Random_GetControl() & 7);
    spark->dst_size.width = (Random_GetControl() & 0x1F) + 128;
    spark->dst_size.height =
        spark->dst_size.width + (Random_GetControl() & 0x1F) + 32;
    spark->size.width = spark->dst_size.width >> 2;
    spark->size.height = spark->dst_size.height >> 2;
    spark->src_size.width = spark->size.width;
    spark->src_size.height = spark->size.height >> 2;

    if (item->object_id == O_STEAM_EMITTER) {
        spark->gravity >>= 1;
        spark->vel.y >>= 1;
        spark->max_y_vel >>= 1;
        spark->dst_color.r = 24;
        spark->dst_color.g = 24;
        spark->dst_color.b = 24;
    }
    Sparks_FinishSetup(spark);
}

static RESULT M_LoadSteamPriv(ITEM *const item, JSON_READ_IO *const io)
{
    M_STEAM_PRIV *const p = item->priv;
    SHOULD(JSON_READ(io, "burst_left", &p->burst_left));
    SHOULD(JSON_READ(io, "is_stream", &p->is_stream));
    return OK;
}

static void M_SaveSteamPriv(const ITEM *const item, JSON_WRITE_IO *const io)
{
    const M_STEAM_PRIV *const p = item->priv;
    JSONW_WRITE(io, "burst_left", p->burst_left);
    JSONW_WRITE(io, "is_stream", p->is_stream);
}

static void M_SetupSteam(OBJECT *const obj)
{
    obj->initialise_func = M_InitialiseSteam;
    obj->priv_size = sizeof(M_STEAM_PRIV);
    obj->priv_load_func = M_LoadSteamPriv;
    obj->priv_save_func = M_SaveSteamPriv;
    obj->control_func = M_Control;
    obj->draw_func = nullptr;
    obj->save_flags = true;
}

static void M_Setup(OBJECT *const obj)
{
    obj->control_func = M_Control;
    obj->draw_func = nullptr;
    obj->save_flags = true;
}

REGISTER_OBJECT(O_SMOKE_EMITTER_WHITE, M_Setup)
REGISTER_OBJECT(O_SMOKE_EMITTER_BLACK, M_Setup)
REGISTER_OBJECT(O_STEAM_EMITTER, M_SetupSteam)
