#include <trx/game/objects/general/locust_emitter.h>

#include <trx/core/json/util/read_io.h>
#include <trx/core/json/util/write_io.h>
#include <trx/core/math.h>
#include <trx/core/utils.h>
#include <trx/game/collision.h>
#include <trx/game/effects.h>
#include <trx/game/items.h>
#include <trx/game/lara.h>
#include <trx/game/matrix.h>
#include <trx/game/objects.h>
#include <trx/game/objects/draw.h>
#include <trx/game/output.h>
#include <trx/game/output/lights.h>
#include <trx/game/random.h>
#include <trx/game/rooms.h>
#include <trx/game/sound.h>
#include <trx/game/spawn.h>

#define M_MAX_LOCUSTS 64
#define M_EMITTER_OFFSET (WALL_L / 2)
#define M_DAMAGE 3
#define M_FADE_COUNTER 90

typedef struct {
    int16_t count;
} M_PRIV;

typedef struct {
    int16_t lara_target;
    int8_t x_target;
    int8_t z_target;
} M_EFFECT_PRIV;

static int32_t M_GetOCB(const ITEM *const item)
{
    TRX_VALUE value;
    if (!ObjectProperty_GetItemValue(item, "ocb", &value)) {
        return 0;
    }
    return value.as_int;
}

static int32_t M_CountLocusts(void)
{
    int32_t count = 0;
    for (int16_t effect_num = Effect_GetActiveNum(); effect_num != NO_EFFECT;
         effect_num = Effect_Get(effect_num)->next_active) {
        if (Effect_Get(effect_num)->object_id == O_LOCUST_EMITTER) {
            count++;
        }
    }
    return count;
}

static int32_t M_GetLaraDistanceSqr(const EFFECT *const effect)
{
    const XYZ_32 lara_pos = Lara_GetItem()->pos;
    return SQUARE(lara_pos.x - effect->pos.x)
        + SQUARE(lara_pos.z - effect->pos.z);
}

static bool M_IsClosestToLara(const int16_t effect_num)
{
    const int32_t distance = M_GetLaraDistanceSqr(Effect_Get(effect_num));
    for (int16_t other_num = Effect_GetActiveNum(); other_num != NO_EFFECT;
         other_num = Effect_Get(other_num)->next_active) {
        const EFFECT *const other = Effect_Get(other_num);
        if (other_num == effect_num || other->object_id != O_LOCUST_EMITTER) {
            continue;
        }
        const int32_t other_distance = M_GetLaraDistanceSqr(other);
        if (other_distance < distance
            || (other_distance == distance && other_num < effect_num)) {
            return false;
        }
    }
    return true;
}

static RESULT M_LoadPriv(ITEM *const item, JSON_READ_IO *const io)
{
    M_PRIV *const p = item->priv;
    MUST(JSON_READ_OPT(io, "count", &p->count));
    return OK;
}

static void M_SavePriv(const ITEM *const item, JSON_WRITE_IO *const io)
{
    const M_PRIV *const p = item->priv;
    JSONW_WRITE(io, "count", p->count);
}

static RESULT M_LoadEffectPriv(EFFECT *const effect, JSON_READ_IO *const io)
{
    M_EFFECT_PRIV *const p = effect->priv;
    int32_t x_target = 0;
    int32_t z_target = 0;
    SHOULD(JSON_READ_OPT(io, "lara_target", &p->lara_target));
    SHOULD(JSON_READ_OPT(io, "x_target", &x_target));
    SHOULD(JSON_READ_OPT(io, "z_target", &z_target));
    p->x_target = (int8_t)x_target;
    p->z_target = (int8_t)z_target;
    return OK;
}

static void M_SaveEffectPriv(
    const EFFECT *const effect, JSON_WRITE_IO *const io)
{
    const M_EFFECT_PRIV *const p = effect->priv;
    JSONW_WRITE(io, "lara_target", p->lara_target);
    JSONW_WRITE(io, "x_target", (int32_t)p->x_target);
    JSONW_WRITE(io, "z_target", (int32_t)p->z_target);
}

static void M_InitialiseEffect(const int16_t effect_num)
{
    Effect_AllocPriv(effect_num, sizeof(M_EFFECT_PRIV));
}

static void M_Initialise(const int16_t item_num)
{
    ITEM *const item = Item_Get(item_num);
    M_PRIV *const p = item->priv;
    p->count = M_GetOCB(item);

    switch (item->rot.y) {
    case 0:
        item->pos.z += M_EMITTER_OFFSET;
        break;
    case DEG_90:
        item->pos.x += M_EMITTER_OFFSET;
        break;
    case -DEG_180:
        item->pos.z -= M_EMITTER_OFFSET;
        break;
    case -DEG_90:
        item->pos.x -= M_EMITTER_OFFSET;
        break;
    }
}

static void M_Control(const int16_t item_num)
{
    ITEM *const item = Item_Get(item_num);
    M_PRIV *const p = item->priv;
    if (!Item_IsTriggerActive(item)) {
        return;
    }

    if (p->count == 0) {
        Item_Destroy(item_num);
    } else {
        LocustEmitter_Spawn(
            item->pos, item->room_num, item->rot.y + DEG_180, 0);
        p->count--;
    }
}

static void M_ControlEffect(const int16_t effect_num)
{
    EFFECT *const effect = Effect_Get(effect_num);
    M_EFFECT_PRIV *const p = effect->priv;
    const ITEM *const lara_item = Lara_GetItem();

    if ((Lara_GetLaraInfo()->burn || lara_item->hit_points <= 0)
        && effect->counter > M_FADE_COUNTER && (Random_GetControl() & 7) == 0) {
        effect->counter = M_FADE_COUNTER;
    }

    effect->counter--;
    if (effect->counter == 0) {
        Effect_Destroy(effect_num);
        return;
    }

    if ((Random_GetControl() & 7) == 0) {
        p->lara_target = Random_GetControl() % 640 + 128;
        p->x_target = (Random_GetControl() & 0x7F) - 64;
        p->z_target = (Random_GetControl() & 0x7F) - 64;
    }

    int16_t angles[2];
    Math_GetVectorAngles(
        lara_item->pos.x + (p->x_target << 3) - effect->pos.x,
        lara_item->pos.y - p->lara_target - effect->pos.y,
        lara_item->pos.z + (p->z_target << 3) - effect->pos.z, angles);

    const int32_t lara_distance = M_GetLaraDistanceSqr(effect);
    int32_t target_speed = (int32_t)Math_Sqrt(lara_distance) >> 3;
    CLAMP(target_speed, 48, 128);
    if (effect->speed < target_speed) {
        effect->speed++;
    } else if (effect->speed > target_speed) {
        effect->speed--;
    }

    if (effect->counter > M_FADE_COUNTER) {
        const int32_t max_turn = effect->speed << 7;
        int32_t turn_y = (uint16_t)angles[0] - (uint16_t)effect->rot.y;
        if (ABS(turn_y) > DEG_180) {
            turn_y = (uint16_t)effect->rot.y - (uint16_t)angles[0];
        }
        int32_t turn_x = (uint16_t)angles[1] - (uint16_t)effect->rot.x;
        if (ABS(turn_x) > DEG_180) {
            turn_x = (uint16_t)effect->rot.x - (uint16_t)angles[0];
        }
        turn_x >>= 3;
        turn_y >>= 3;
        CLAMP(turn_x, -max_turn, max_turn);
        CLAMP(turn_y, -max_turn, max_turn);
        effect->rot.y += (int16_t)turn_y;
        effect->rot.x += (int16_t)turn_x;
    }

    const int32_t horizontal_speed =
        (Math_Cos(effect->rot.x) * effect->speed) >> W2V_SHIFT;
    effect->pos.x += (Math_Sin(effect->rot.y) * horizontal_speed) >> W2V_SHIFT;
    effect->pos.y += (Math_Sin(-effect->rot.x) * effect->speed) >> W2V_SHIFT;
    effect->pos.z += (Math_Cos(effect->rot.y) * horizontal_speed) >> W2V_SHIFT;

    int16_t room_num = effect->room_num;
    Room_GetSector(effect->pos, &room_num);
    if (room_num != effect->room_num) {
        Effect_UpdateRoom(effect_num, room_num);
    }

    if ((effect_num & 1) == 0) {
        const BOUNDS_16 *const bounds = Item_GetBoundsAccurate(lara_item);
        const XYZ_32 min = {
            .x = lara_item->pos.x + bounds->min.x - (bounds->min.x >> 2),
            .y = lara_item->pos.y + bounds->min.y - (bounds->min.y >> 2),
            .z = lara_item->pos.z + bounds->min.z - (bounds->min.z >> 2),
        };
        const XYZ_32 max = {
            .x = lara_item->pos.x + bounds->max.x - (bounds->max.x >> 2),
            .y = lara_item->pos.y + bounds->max.y - (bounds->max.y >> 2),
            .z = lara_item->pos.z + bounds->max.z - (bounds->max.z >> 2),
        };
        if (effect->pos.x > min.x && effect->pos.x < max.x
            && effect->pos.y > min.y && effect->pos.y < max.y
            && effect->pos.z > min.z && effect->pos.z < max.z) {
            Spawn_Blood(
                effect->pos.x, effect->pos.y, effect->pos.z, 2,
                Random_GetControl() << 1, effect->room_num);
            if (lara_item->hit_points > 0) {
                Lara_TakeDamage(M_DAMAGE, false);
            }
        }
    }

    if (M_IsClosestToLara(effect_num)) {
        Sound_Effect(SFX_LOCUSTS, &effect->pos, SPM_NORMAL);
    }
}

static bool M_DrawEffect(const EFFECT *const effect)
{
    const OBJECT *const obj = Object_Get(O_LOCUST_GFX);
    Matrix_Push();
    Matrix_TranslateAbs32(effect->interp.result.pos);
    Matrix_Rot16(effect->interp.result.rot);
    Output_CalculateStaticLightRGB_F((RGB_F) { 1.0f, 1.0f, 1.0f });
    Object_DrawMesh(
        obj->mesh_idx + (-(int32_t)Output_GetTimeInGame() & 3), -1, false);
    Matrix_Pop();
    return true;
}

static void M_Setup(OBJECT *const obj)
{
    obj->initialise_func = M_Initialise;
    obj->control_func = M_Control;
    obj->draw_func = nullptr;
    obj->effect_initialise_func = M_InitialiseEffect;
    obj->effect_control_func = M_ControlEffect;
    obj->effect_draw_func = M_DrawEffect;
    obj->effect_priv_load_func = M_LoadEffectPriv;
    obj->effect_priv_save_func = M_SaveEffectPriv;
    obj->priv_size = sizeof(M_PRIV);
    obj->priv_load_func = M_LoadPriv;
    obj->priv_save_func = M_SavePriv;
    obj->save_flags = true;
}

void LocustEmitter_Spawn(
    const XYZ_32 pos, const int16_t room_num, const int16_t yaw,
    const int16_t pitch)
{
    if (M_CountLocusts() >= M_MAX_LOCUSTS) {
        return;
    }

    const int16_t effect_num = Effect_Create(O_LOCUST_EMITTER, room_num);
    if (effect_num == NO_EFFECT) {
        return;
    }

    EFFECT *const effect = Effect_Get(effect_num);
    M_EFFECT_PRIV *const p = effect->priv;
    effect->pos = pos;
    effect->rot.y = (Random_GetControl() & 0x7FF) + yaw - 1024;
    effect->rot.x = (Random_GetControl() & 0x3FF) + pitch - 512;
    effect->rot.z = 0;
    effect->speed = (Random_GetControl() & 0x1F) + 16;
    p->lara_target = Random_GetControl() & 0x1FF;
    effect->counter = 20 * ((Random_GetControl() & 7) + 15);
}

REGISTER_OBJECT(O_LOCUST_EMITTER, M_Setup)
