#include <trx/game/lara/cheat.h>

#include <trx/config.h>
#include <trx/core/vector.h>
#include <trx/game/camera.h>
#include <trx/game/console.h>
#include <trx/game/const.h>
#include <trx/game/game.h>
#include <trx/game/game_strings/entries.h>
#include <trx/game/gun.h>
#include <trx/game/gun/common.h>
#include <trx/game/gun/registry.h>
#include <trx/game/input.h>
#include <trx/game/interpolation.h>
#include <trx/game/inventory.h>
#include <trx/game/items.h>
#include <trx/game/lara.h>
#include <trx/game/objects.h>
#include <trx/game/objects/families.h>
#include <trx/game/rooms.h>
#include <trx/game/rope.h>
#include <trx/game/viewport.h>
#include <trx/version.h>

static void M_GiveAllGunsImpl(const bool ignore_exclusions)
{
    LARA_INFO *const lara_info = Lara_GetLaraInfo();
    const bool bonus_flag = Game_IsBonusFlagSet(GBF_NGPLUS);
    Inv_AddItem(Gun_GetGunObject(Gun_GetDefaultType()));
    for (int32_t i = 0; i < Gun_Registry_GetCount(); i++) {
        const WEAPON_INFO *const info = Gun_Registry_GetByIndex(i);
        const LARA_GUN_TYPE gun_type = info->gun_type;
        if (info->cheat_ammo == 0 || info->is_held_item) {
            continue;
        }
        if (Lara_Cheat_GiveGun(gun_type, ignore_exclusions)) {
            Inv_FillAmmo(gun_type, bonus_flag ? 10001 : info->cheat_ammo);
        }
    }
}

static void M_GiveAllMedpacksImpl(void)
{
    if (Gun_Registry_Get(Gun_GetFlareType())->is_available) {
        Inv_AddItemNTimes(O_FLARES_BOX_ITEM, 10);
    }
    Inv_AddItemNTimes(O_SMALL_MEDIPACK_ITEM, 10);
    Inv_AddItemNTimes(O_LARGE_MEDIPACK_ITEM, 10);
}

static bool M_IsHoldingItem(void)
{
    return Gun_Registry_Get(Lara_GetLaraInfo()->gun_type)->is_held_item;
}

static void M_ReinitialiseGunMeshes(void)
{
    Lara_Mesh_Initialise(Game_GetCurrentLevel());
    // Leaves the arm of a held item, such as the torch, as it is. A torch that
    // she is dropping or throwing may already be out of her hand, and a reset
    // arm would draw it there again.
    if (!M_IsHoldingItem()) {
        Gun_InitialiseNewWeapon();
    }
}

static void M_ClearHandWeaponMeshes(void)
{
    Gun_SetLaraHandRMesh(LGT_UNARMED);
    if (!Gun_Flare_IsMeshActive() && !M_IsHoldingItem()) {
        Gun_SetLaraHandLMesh(LGT_UNARMED);
    }
}

static void M_ResetGunStatus(void)
{
    const ITEM *const lara_item = Lara_GetItem();
    LARA_INFO *const lara_info = Lara_GetLaraInfo();
    const bool has_flare = Gun_Flare_IsMeshActive();
    if (has_flare) {
        lara_info->gun_type = Gun_GetFlareType();
        return;
    }
    if (M_IsHoldingItem()) {
        return;
    }

    lara_info->gun_status = LGS_ARMLESS;
    lara_info->gun_type = LGT_UNARMED;
    lara_info->request_gun_type = LGT_UNARMED;
    lara_info->gun_item_num = NO_ITEM;
    lara_info->left_arm.frame_num = 0;
    lara_info->left_arm.lock = 0;
    lara_info->right_arm.frame_num = 0;
    lara_info->right_arm.lock = 0;
    lara_info->left_arm.anim_num = lara_item->anim_num;
    lara_info->right_arm.anim_num = lara_item->anim_num;

    const ANIM *const anim = Item_GetAnim(lara_item);
    lara_info->left_arm.frame_base = anim->frame_ptr;
    lara_info->right_arm.frame_base = anim->frame_ptr;
}

static bool M_CanEnterFlyMode(void)
{
    const LARA_INFO *const lara_info = Lara_GetLaraInfo();
    if (lara_info->water_status == LWS_CHEAT) {
        return false;
    }

    const ITEM *const lara_item = Lara_GetItem();
    if (lara_item == nullptr) {
        return false;
    }

    if (lara_item->trigger.spent) {
        // The explosion cheat has been used, so Lara's death is permanent.
        return false;
    }

    switch (LA_U(Item_GetRelativeAnim(lara_item))) {
    case LA_FAST_PUSHABLE_PULL:
    case LA_FAST_PUSHABLE_PUSH:
    case LA_FAST_PUSHABLE_PULL_STOP:
    case LA_FAST_PUSHABLE_PUSH_STOP:
        // Continuous block-pushing is tied to Lara's animation, so prevent
        // abandoning blocks mid-sector.
        return false;
    default:
        return true;
    }
}

bool Lara_Cheat_GiveGun(
    const LARA_GUN_TYPE gun_type, const bool ignore_exclusions)
{
    const OBJECT_ID gun_object_id = Gun_GetGunObject(gun_type);
    if (gun_object_id == NO_OBJECT) {
        return false;
    }

    if (!ignore_exclusions && !Gun_Registry_Get(gun_type)->is_available) {
        return false;
    }

    return Inv_AddItem(gun_object_id);
}

void Lara_Cheat_GetStuff(void)
{
    M_GiveAllGunsImpl(false);
    M_GiveAllMedpacksImpl();
}

bool Lara_Cheat_OpenNearestDoor(void)
{
    const ITEM *const lara_item = Lara_GetItem();
    if (lara_item == nullptr) {
        return false;
    }

    int32_t opened = 0;
    int32_t closed = 0;

    const int32_t shift = 8; // constant shift to avoid overflow errors
    const int32_t max_dist = SQUARE((WALL_L * 2) >> shift);
    for (int32_t item_num = 0; item_num < Item_GetLevelCount(); item_num++) {
        ITEM *const item = Item_Get(item_num);
        if (!ObjectFamily_Has(item->object_id, OBJ_FAMILY_DOOR)
            && !ObjectFamily_Has(item->object_id, OBJ_FAMILY_TRAPDOOR)) {
            continue;
        }

        const int32_t dx = (item->pos.x - lara_item->pos.x) >> shift;
        const int32_t dy = (item->pos.y - lara_item->pos.y) >> shift;
        const int32_t dz = (item->pos.z - lara_item->pos.z) >> shift;
        const int32_t dist = SQUARE(dx) + SQUARE(dy) + SQUARE(dz);
        if (dist > max_dist) {
            continue;
        }

        if (!item->is_simulated) {
            Item_AddSimulated(item_num);
            item->trigger.mask = TRIGGER_MASK_ALL;
            opened++;
        } else if (item->trigger.mask != 0) {
            item->trigger.mask = 0;
            closed++;
        } else {
            item->trigger.mask = TRIGGER_MASK_ALL;
            opened++;
        }
        item->timer = 0;
        item->touch_bits = 0;
    }

    if (opened > 0 || closed > 0) {
        Console_Info(
            "%s",
            opened > 0 ? GS("general/osd/door_open")
                       : GS("general/osd/door_close"));
        return true;
    }
    Console_Error("%s", GS("general/osd/door_open_fail"));
    return false;
}

bool Lara_Cheat_EnterFlyMode(void)
{
    if (!M_CanEnterFlyMode()) {
        return false;
    }

    ITEM *const lara_item = Lara_GetItem();
    LARA_INFO *const lara_info = Lara_GetLaraInfo();

    Viewport_AlterFOV(-1, FOV_MODE_GAME);

    if (lara_info->extra_anim || lara_item->hit_points < 0) {
        M_ResetGunStatus();
        M_ClearHandWeaponMeshes();
        if (Gun_Flare_HasExpired()) {
            Gun_Flare_Dispose(false);
            lara_info->gun_type = LGT_UNARMED;
            lara_info->request_gun_type = LGT_UNARMED;
        }
    } else if (Gun_IsRifleType(lara_info->gun_type)) {
        while (lara_info->gun_item_num != NO_ITEM) {
            Gun_Rifle_Undraw(lara_info->gun_type);
        }
    }

    if (lara_info->gun_status == LGS_HANDS_BUSY
        || (lara_info->gun_status == LGS_UNDRAW
            && Lara_Skin_GetEquipment(LM_TORSO)->type
                == EQUIPMENT_TYPE_WEAPON)) {
        lara_info->gun_status = LGS_ARMLESS;
        M_ClearHandWeaponMeshes();
    }

    lara_info->extra_anim = false;
    Lara_Vehicle_Dismount();
    if (lara_info->water_status != LWS_UNDERWATER
        || lara_item->hit_points <= 0) {
        lara_item->pos.y -= STEP_L;
        lara_item->current_anim_state = LS(LS_SWIM);
        lara_item->goal_anim_state = LS(LS_SWIM);
        Item_SwitchToAnim(lara_item, LA(LA_UNDERWATER_SWIM_FORWARD_DRIFT), 0);
        lara_item->gravity = false;
        lara_item->rot.x = 30 * DEG_1;
        lara_item->fall_speed = 30;
        lara_info->head_rot.x = 0;
        lara_info->head_rot.y = 0;
        lara_info->torso_rot.x = 0;
        lara_info->torso_rot.y = 0;
    }
    lara_info->water_status = LWS_CHEAT;
    lara_info->hit_effect_count = 0;
    lara_info->hit_effect = nullptr;
    lara_info->hit_frame = 0;
    lara_info->hit_direction = DIR_UNKNOWN;
    lara_info->air = LARA_MAX_AIR;
    lara_info->death_timer = 0;
    lara_info->mesh_effects = 0;
    lara_item->enable_shadow = true;
    lara_item->hit_points = LARA_MAX_HITPOINTS;
    lara_info->interact_target.item_num = NO_ITEM;
    lara_info->interact_target.is_moving = false;
    lara_info->interact_target.move_count = 0;
    lara_info->rope.index = NO_ROPE;

    Item_ResetMeshBits(lara_item);
    Lara_Extinguish();
    M_ReinitialiseGunMeshes();
    Lara_Skin_ApplyOutfit();
    g_Camera.type = CAM_CHASE;

    Console_Info("%s", GS("general/osd/fly_mode_on"));
    return true;
}

bool Lara_Cheat_ExitFlyMode(void)
{
    ITEM *const lara_item = Lara_GetItem();
    LARA_INFO *const lara_info = Lara_GetLaraInfo();
    if (lara_item == nullptr) {
        return false;
    }

    Lara_Control_SelectEnvironment();
    if (lara_info->water_status != LWS_UNDERWATER) {
        lara_item->rot.x = 0;
        lara_item->rot.z = 0;
        lara_info->head_rot.x = 0;
        lara_info->head_rot.y = 0;
        lara_info->torso_rot.x = 0;
        lara_info->torso_rot.y = 0;
    }

    // A flare being put away keeps going, so that it finishes leaving her
    // hand rather than leaving her holding nothing in its place. A held item,
    // such as the torch, stays in her hand.
    const bool is_flare_undrawing = lara_info->gun_status == LGS_UNDRAW
        && lara_info->gun_type == Gun_GetFlareType();
    if (lara_info->gun_item_num != NO_ITEM || is_flare_undrawing) {
        lara_info->gun_status = LGS_UNDRAW;
    } else if (!M_IsHoldingItem()) {
        lara_info->gun_status = LGS_ARMLESS;
        M_ClearHandWeaponMeshes();
        M_ReinitialiseGunMeshes();
    }

    if (lara_info->water_status == LWS_ABOVE_WATER) {
        // Prevent Lara from jumping if the player holds the swim button
        // during the fly cheat exit (#4470)
        InputState_Clear(&g_Input);
        InputState_Clear(&g_InputDB);
        Lara_Control();
    }

    Console_Info("%s", GS("general/osd/fly_mode_off"));
    return true;
}

bool Lara_Cheat_Teleport(XYZ_32 pos, int16_t room_num)
{
    if (!Room_FindValidPos(&pos, &room_num)) {
        return false;
    }

    const SECTOR *const sector = Room_GetSector(pos, &room_num);
    const int32_t height = Room_GetHeightEx(
        sector, pos,
        &(ROOM_HEIGHT_CTX) { .fix_tilts = true, .untracked = true });
    const int32_t ceiling = Room_GetCeilingEx(
        sector, pos, &(ROOM_HEIGHT_CTX) { .fix_tilts = true });
    if (height == NO_HEIGHT || ceiling == NO_HEIGHT) {
        return false;
    }

    const ROOM *const room = Room_Get(room_num);
    const int32_t water_height = Room_GetWaterHeight(pos, room_num);
    const bool pos_submerged = room->flags.underwater
        || (water_height != NO_HEIGHT && water_height > 0);
    LARA_INFO *const lara_info = Lara_GetLaraInfo();

    if (!pos_submerged && lara_info->water_status != LWS_CHEAT) {
        const int32_t required_space = g_Config.gameplay.enable_crawling
                && (lara_info->gun_status == LGS_ARMLESS
                    || !Gun_IsRifleType(lara_info->gun_type))
            ? STEPUP_HEIGHT
            : LARA_HEIGHT;
        if (height - ceiling < required_space) {
            return false;
        }
    }

    ITEM *const lara_item = Lara_GetItem();
    lara_item->pos = pos;
    lara_item->floor = height;

    const int16_t item_num = Item_GetIndex(lara_item);
    Item_UpdateRoom(item_num, room_num);

    if (lara_info->gun_status == LGS_HANDS_BUSY) {
        lara_info->gun_status = LGS_ARMLESS;
    }

    Lara_Vehicle_Dismount();
    if (lara_info->extra_anim) {
        if (pos_submerged) {
            lara_info->water_status = LWS_UNDERWATER;
            lara_item->current_anim_state = LS(LS_SWIM);
            lara_item->goal_anim_state = LS(LS_SWIM);
            Item_SwitchToAnim(
                lara_item, LA(LA_UNDERWATER_SWIM_FORWARD_DRIFT), 0);
        } else {
            lara_info->water_status = LWS_ABOVE_WATER;
            lara_item->current_anim_state = LS(LS_STOP);
            lara_item->goal_anim_state = LS(LS_STOP);
            Item_SwitchToAnim(lara_item, LA(LA_STAND_STILL), 0);
            lara_item->rot.x = 0;
            lara_item->rot.z = 0;
            lara_info->head_rot.x = 0;
            lara_info->head_rot.y = 0;
            lara_info->torso_rot.x = 0;
            lara_info->torso_rot.y = 0;
        }

        lara_info->extra_anim = false;
        M_ResetGunStatus();
        M_ReinitialiseGunMeshes();
    }

    if (lara_info->water_status != LWS_UNDERWATER
        && lara_info->water_status != LWS_CHEAT && !lara_info->is_crouched
        && height - ceiling < LARA_HEIGHT) {
        lara_item->goal_anim_state = LS(LS_CROUCH_IDLE);
        Lara_Animate(lara_item);
    }

    lara_info->hit_effect_count = 0;
    lara_info->hit_effect = nullptr;
    lara_info->hit_frame = 0;
    lara_info->hit_direction = DIR_UNKNOWN;
    lara_info->air = LARA_MAX_AIR;
    lara_info->death_timer = 0;
    lara_info->mesh_effects = 0;

    if (g_Camera.type == CAM_PHOTO_MODE) {
        Lara_Hair_Control(false);
        Interpolation_CommitLara();
    } else {
        g_Camera.type = CAM_CHASE;
        Viewport_AlterFOV(-1, FOV_MODE_GAME);
        Camera_ResetPosition();
    }

    return true;
}
