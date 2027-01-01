#include <trx/game/objects/effects/gun_shell.h>

#include <trx/core/math.h>
#include <trx/game/const.h>
#include <trx/game/effects.h>
#include <trx/game/effects/draw.h>
#include <trx/game/fx/water.h>
#include <trx/game/lara.h>
#include <trx/game/lara/draw.h>
#include <trx/game/objects.h>
#include <trx/game/output.h>
#include <trx/game/random.h>
#include <trx/game/rooms.h>
#include <trx/game/sound.h>
#include <trx/game/sparks.h>
#include <trx/version.h>

static int32_t m_ShotgunShellMeshCount = 0;

static void M_Control(const int16_t effect_num)
{
    EFFECT *const effect = Effect_Get(effect_num);
    const int32_t old_x = effect->pos.x;
    const int32_t old_y = effect->pos.y;
    const int32_t old_z = effect->pos.z;

    effect->fall_speed += 6;
    effect->rot.x += DEG_1 * ((effect->speed >> 1) + 7);
    effect->rot.y += DEG_1 * effect->speed;
    effect->rot.z += 4186;

    const XYZ_32 step =
        XYZ_32_RotateYaw((XYZ_32) { .z = effect->speed }, effect->flag1);
    effect->pos.x += step.x >> 1;
    effect->pos.y += effect->fall_speed;
    effect->pos.z += step.z >> 1;

    int16_t room_num = effect->room_num;
    const SECTOR *const sector = Room_GetSector(effect->pos, &room_num);

    if (effect->room_num != room_num) {
        Effect_UpdateRoom(effect_num, room_num);
    }

    const ROOM *const room = Room_Get(room_num);
    if (room->flags.underwater) {
        FX_Water_SmallSplash(
            (XYZ_32) { effect->pos.x, room->max_ceiling, effect->pos.z });
        Effect_Destroy(effect_num);
        return;
    }

    const int32_t ceiling = Room_GetCeiling(sector, effect->pos);
    if (effect->pos.y < ceiling) {
        Sound_Effect(SFX_LARA_SHOTGUN_SHELL, &effect->pos, SPM_NORMAL);
        effect->speed -= 4;
        effect->counter--;

        if (effect->counter < 0 || effect->speed < 8) {
            Effect_Destroy(effect_num);
            return;
        }

        effect->fall_speed = -effect->fall_speed;
        effect->pos.y = ceiling;
    }

    const bool path_is_blocked = Room_IsPathBlocked(
        (XYZ_32) { old_x, old_y, old_z }, effect->pos, room_num, MOVER_OTHER, 1,
        1);
    const int32_t height = Room_GetHeight(sector, effect->pos);
    if (effect->pos.y >= height || path_is_blocked) {
        Sound_Effect(SFX_LARA_SHOTGUN_SHELL, &effect->pos, SPM_NORMAL);
        effect->speed -= 8;
        effect->counter--;

        if (effect->counter < 0 || effect->speed < 8) {
            Effect_Destroy(effect_num);
            return;
        }

        if (old_y > height || path_is_blocked) {
            effect->flag1 += DEG_180;
            effect->pos.x = old_x;
            effect->pos.z = old_z;
        } else {
            effect->fall_speed = -effect->fall_speed >> 1;
        }

        effect->pos.y = old_y;
    }
}

// Lights a shell as the original TR4 does in effect: it takes the light of
// the item drawn before it, which is Lara.
static bool M_Draw(const EFFECT *const effect)
{
    if (g_TRVersion != 4) {
        return Effect_Draw(effect);
    }
    const ITEM *const lara_item = Lara_GetItem();
    GAME_VECTOR sample_pos;
    if (lara_item == nullptr || !Lara_GetLightSamplePos(&sample_pos)) {
        return Effect_Draw(effect);
    }
    Output_CalculateObjectLightingAt(lara_item, sample_pos);
    return Effect_DrawEx(effect, &(EFFECT_DRAW_DESC) { .keep_light = true });
}

static void M_Setup(OBJECT *const obj)
{
    obj->effect_control_func = M_Control;
    obj->effect_draw_func = M_Draw;
    obj->mesh_count = 0;
}

static void M_SetupShotgun(OBJECT *const obj)
{
    m_ShotgunShellMeshCount = obj->mesh_count;
    M_Setup(obj);
}

int16_t GunShell_GetShotgunMeshIdx(const bool wideshot)
{
    const OBJECT *const obj = Object_Get(O_SHOTGUN_SHELL);
    return wideshot && m_ShotgunShellMeshCount > 1 ? obj->mesh_idx + 1
                                                   : obj->mesh_idx;
}

REGISTER_OBJECT(O_GUN_SHELL, M_Setup)
REGISTER_OBJECT(O_SHOTGUN_SHELL, M_SetupShotgun)
