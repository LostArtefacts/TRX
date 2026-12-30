#include <trx/config.h>
#include <trx/core/json/util/read_io.h>
#include <trx/core/json/util/value.h>
#include <trx/core/utils.h>
#include <trx/debug.h>
#include <trx/game/camera.h>
#include <trx/game/cutseq.h>
#include <trx/game/effects.h>
#include <trx/game/fx/common.h>
#include <trx/game/fx/weather.h>
#include <trx/game/game.h>
#include <trx/game/game_buf.h>
#include <trx/game/game_flow.h>
#include <trx/game/gun.h>
#include <trx/game/gun/registry.h>
#include <trx/game/hub.h>
#include <trx/game/inventory.h>
#include <trx/game/items/carrier.h>
#include <trx/game/lara.h>
#include <trx/game/level/settings.h>
#include <trx/game/lua/store.h>
#include <trx/game/music.h>
#include <trx/game/objects.h>
#include <trx/game/objects/families.h>
#include <trx/game/objects/general/flare_item.h>
#include <trx/game/objects/general/switch_sequence.h>
#include <trx/game/objects/links.h>
#include <trx/game/output.h>
#include <trx/game/pathing.h>
#include <trx/game/random.h>
#include <trx/game/rooms.h>
#include <trx/game/rope.h>
#include <trx/game/rules.h>
#include <trx/game/savegame.h>
#include <trx/game/savegame/file.h>
#include <trx/game/savegame/identity.h>
#include <trx/game/stats.h>
#include <trx/game/waypoint.h>
#include <trx/version.h>

#include <string.h>

static bool m_SavedItems[MAX_ITEMS];
static bool m_PlacedItems[MAX_ITEMS];
static int16_t m_EntryItems[MAX_ITEMS];
static bool m_ReadPositions[MAX_ITEMS];

static RESULT M_ReadObjectID(
    JSON_READ_IO *const io, const char *const key, OBJECT_ID *const target)
{
    CATALOG_ID id = NO_OBJECT;
    MUST(SaveGame_ReadIdentity(io, key, "object_key", CATALOG_OBJECTS, &id));
    if (id == NO_CATALOG_ID) {
        return JSON_ReadIO_Fail(io, "'%s' names no object", key);
    }
    *target = id;
    return OK;
}

// Global anim indices shift as injections append anims, so prefer the
// object-relative reference where the save carries one.
static RESULT M_ReadAnimNum(JSON_READ_IO *const io, int16_t *const anim_num)
{
    MUST(JSON_READ(io, "anim_num", anim_num));

    int32_t game_id = -1;
    int32_t anim_rel = -1;
    MUST(JSON_READ_OPT(io, "anim_obj", &game_id));
    MUST(JSON_READ_OPT(io, "anim_rel", &anim_rel));
    if (game_id >= 0 && anim_rel >= 0) {
        const OBJECT *const obj = Object_GetBySlot(game_id);
        if (obj != nullptr && obj->loaded && obj->anim_idx != NO_ANIM) {
            *anim_num = obj->anim_idx + anim_rel;
        }
    }

    return OK;
}

// Saves older than SG_VERSION_19 store a bare global anim index, which shifts
// when an object injected earlier gains anims.
// TODO: remove after 1.14
static void M_RepairItemAnim(ITEM *const item)
{
    const OBJECT *const obj = Object_Get(item->object_id);
    if (!obj->loaded || obj->anim_idx == NO_ANIM || obj->anim_count == 0) {
        return;
    }

    if (item->anim_num >= obj->anim_idx
        && item->anim_num < obj->anim_idx + obj->anim_count) {
        const ANIM *const anim = Item_GetAnim(item);
        if (item->frame_num >= anim->frame_base
            && item->frame_num <= anim->frame_end) {
            return;
        }
    }

    // The anim data itself did not move, and frame ranges are disjoint within
    // an object, so the saved frame identifies the anim and the offset into it.
    for (int16_t i = 0; i < obj->anim_count; i++) {
        const ANIM *const anim = Object_GetAnim(obj, i);
        if (item->frame_num < anim->frame_base
            || item->frame_num > anim->frame_end) {
            continue;
        }
        LOG_WARNING(
            "Item %d (object %d) has a stale anim %d; recovered anim %d from "
            "frame %d",
            Item_GetIndex(item), item->object_id, item->anim_num, i,
            item->frame_num);
        Item_SwitchToAnim(item, i, item->frame_num - anim->frame_base);
        item->current_anim_state = anim->current_anim_state;
        item->prev_frame_num = item->frame_num;
        return;
    }

    // The frame is unusable too, so fall back to the anim state.
    int16_t anim_idx = 0;
    for (int16_t i = 0; i < obj->anim_count; i++) {
        if (Object_GetAnim(obj, i)->current_anim_state
            == item->current_anim_state) {
            anim_idx = i;
            break;
        }
    }

    LOG_WARNING(
        "Item %d (object %d) has a stale anim %d and frame %d; resetting to "
        "anim %d",
        Item_GetIndex(item), item->object_id, item->anim_num, item->frame_num,
        anim_idx);
    Item_SwitchToAnim(item, anim_idx, 0);
    item->current_anim_state = Item_GetAnim(item)->current_anim_state;
    item->goal_anim_state = item->current_anim_state;
    item->prev_frame_num = item->frame_num;
}

static RESULT M_ReadArm(
    JSON_READ_IO *const io, const char *const key, LARA_ARM *const arm)
{
    ASSERT(arm != nullptr);
    MUST(JSON_PUSH(io, key));
    MUST(M_ReadAnimNum(io, &arm->anim_num));
    MUST(JSON_READ(io, "frame_num", &arm->frame_num));
    MUST(JSON_READ(io, "lock", &arm->lock));
    MUST(JSON_READ(io, "flash_gun", &arm->flash_gun));
    MUST(JSON_READ(io, "rot", &arm->rot));
    MUST(JSON_POP(io));
    return OK;
}

static RESULT M_ReadAmmo(
    JSON_READ_IO *const io, const char *const key, const LARA_GUN_TYPE gun_type)
{
    int32_t ammo = 0;
    MUST(JSON_PUSH(io, key));
    MUST(JSON_READ(io, "ammo", &ammo));
    Inv_SetKindAmmo(gun_type, Gun_GetAmmoObject(gun_type), ammo);
    MUST(JSON_POP(io));
    return OK;
}

// Introduced in TRX 1.12. The list holds every round Lara carries, by weapon
// and kind, and replaces the rounds the weapons' own keys hold.
static RESULT M_ReadAmmoList(
    JSON_READ_IO *const io, INVENTORY_STATE *const state)
{
    if (!JSON_ReadIO_HasKey(io, "ammo")) {
        return OK;
    }
    MUST(JSON_PUSH(io, "ammo"));
    const int32_t count = JSON_ARRAY_LEN(io);
    for (int32_t i = 0; i < count; i++) {
        MUST(JSON_PUSH_INDEX(io, i));
        CATALOG_ID gun_type = NO_CATALOG_ID;
        CATALOG_ID kind = NO_CATALOG_ID;
        int32_t rounds = 0;
        bool selected = false;
        MUST(SaveGame_ReadIdentity(
            io, "gun_type", "gun_key", CATALOG_WEAPONS, &gun_type));
        MUST(SaveGame_ReadIdentity(
            io, "object_id", "object_key", CATALOG_OBJECTS, &kind));
        MUST(JSON_READ(io, "rounds", &rounds));
        MUST(JSON_READ(io, "selected", &selected));
        if (gun_type == NO_CATALOG_ID || !Gun_Registry_IsValidType(gun_type)
            || (kind != Gun_GetAmmoObject(gun_type)
                && !Gun_IsAmmoKind(gun_type, kind))) {
            SaveGame_NoteDropped("ammunition");
        } else {
            Inv_State_SetKindAmmo(state, gun_type, kind, rounds);
            if (selected) {
                Inv_State_SelectAmmoKind(state, gun_type, kind);
            }
        }
        MUST(JSON_POP(io));
    }
    MUST(JSON_POP(io));
    return OK;
}

// Introduced in TRX 1.12. The list holds the weapons that carry their
// attachment, such as the laser sight, and replaces what the inventory held
// before the load.
static RESULT M_ReadAttachments(
    JSON_READ_IO *const io, INVENTORY_STATE *const state)
{
    Inv_State_ClearAttachments(state);
    if (!JSON_ReadIO_HasKey(io, "attachments")) {
        return OK;
    }
    MUST(JSON_PUSH(io, "attachments"));
    const int32_t count = JSON_ARRAY_LEN(io);
    for (int32_t i = 0; i < count; i++) {
        MUST(JSON_PUSH_INDEX(io, i));
        CATALOG_ID gun_type = NO_CATALOG_ID;
        MUST(SaveGame_ReadIdentity(
            io, "gun_type", "gun_key", CATALOG_WEAPONS, &gun_type));
        if (gun_type == NO_CATALOG_ID || !Gun_Registry_IsValidType(gun_type)
            || Gun_Registry_Get(gun_type)->attachment.object_id == NO_OBJECT) {
            SaveGame_NoteDropped("attachment");
        } else {
            Inv_State_SetAttachment(state, gun_type, true);
        }
        MUST(JSON_POP(io));
    }
    MUST(JSON_POP(io));
    return OK;
}

static RESULT M_ReadXYZ32Array(
    JSON_READ_IO *const io, const char *const key, XYZ_32 *const target,
    const int32_t count)
{
    MUST(JSON_PUSH(io, key));
    if (JSON_ARRAY_LEN(io) != count) {
        return JSON_ReadIO_Fail(
            io, "expected %d values in '%s', got %d", count, key,
            JSON_ARRAY_LEN(io));
    }

    for (int32_t i = 0; i < count; i++) {
        MUST(JSON_READ_A(io, i, &target[i]));
    }
    MUST(JSON_POP(io));
    return OK;
}

static RESULT M_ReadRopeState(JSON_READ_IO *const io)
{
    LARA_INFO *const lara = Lara_GetLaraInfo();
    ROPE *const rope =
        lara->rope.index != NO_ROPE ? Rope_Get(lara->rope.index) : nullptr;
    if (rope == nullptr) {
        return JSON_ReadIO_Fail(io, "invalid rope index %d", lara->rope.index);
    }

    MUST(JSON_PUSH(io, "rope_state"));
    MUST(M_ReadXYZ32Array(io, "segments", rope->segments, ROPE_SEGMENTS));
    MUST(M_ReadXYZ32Array(io, "velocities", rope->velocities, ROPE_SEGMENTS));
    MUST(M_ReadXYZ32Array(
        io, "normalised_segments", rope->normalised_segments, ROPE_SEGMENTS));
    MUST(M_ReadXYZ32Array(
        io, "mesh_segments", rope->mesh_segments, ROPE_SEGMENTS));
    MUST(M_ReadXYZ32Array(
        io, "prev_mesh_segments", rope->prev_mesh_segments, ROPE_SEGMENTS));
    MUST(JSON_READ(io, "pos", &rope->pos));
    MUST(JSON_READ(io, "segment_length", &rope->segment_length));
    MUST(JSON_READ(io, "active", &rope->active));

    ROPE_PENDULUM *const pendulum = Rope_GetPendulum();
    MUST(JSON_PUSH(io, "pendulum"));
    MUST(JSON_READ(io, "pos", &pendulum->pos));
    MUST(JSON_READ(io, "vel", &pendulum->vel));
    MUST(JSON_READ(io, "node", &pendulum->node));
    MUST(JSON_POP(io));
    pendulum->rope = rope;

    MUST(JSON_POP(io));
    return OK;
}

static RESULT M_ReadLara(JSON_READ_IO *const io)
{
    LARA_INFO *const lara = Lara_GetLaraInfo();
    ASSERT(lara != nullptr);

    if (JSON_ReadIO_HasKey(io, "item_number")) {
        MUST(JSON_READ(io, "item_number", &lara->item_num));
    } else {
        // Introduced in TRX 1.2
        MUST(JSON_READ(io, "item_num", &lara->item_num));
    }
    MUST(JSON_READ(io, "gun_status", &lara->gun_status));
    MUST(SaveGame_ReadIdentity(
        io, "gun_type", "gun_key", CATALOG_WEAPONS, &lara->gun_type));
    MUST(SaveGame_ReadIdentity(
        io, "request_gun_type", "request_gun_key", CATALOG_WEAPONS,
        &lara->request_gun_type));

    MUST(SaveGame_ReadIdentity(
        io, "last_gun_type", "last_gun_key", CATALOG_WEAPONS,
        &lara->last_gun_type));
    MUST(JSON_READ(io, "calc_fall_speed", &lara->calc_fall_speed));
    MUST(JSON_READ(io, "water_status", &lara->water_status));
    MUST(JSON_READ(io, "climb_status", &lara->climb_status));
    SHOULD(JSON_READ_OPT(io, "corner_pos_x", &lara->corner_pos.x));
    SHOULD(JSON_READ_OPT(io, "corner_pos_z", &lara->corner_pos.z));
    SHOULD(JSON_READ_OPT(io, "is_crouched", &lara->is_crouched));
    SHOULD(JSON_READ_OPT(io, "keep_crouched", &lara->keep_crouched));
    SHOULD(JSON_READ_OPT(io, "sprinting", &lara->sprinting));
    MUST(JSON_READ(io, "pose_count", &lara->pose_count));
    MUST(JSON_READ(io, "hit_frame", &lara->hit_frame));
    MUST(JSON_READ(io, "hit_direction", &lara->hit_direction));
    MUST(JSON_READ(io, "air", &lara->air));
    MUST(JSON_READ(io, "sprint_timer", &lara->sprint_timer));
    MUST(JSON_READ(io, "exposure_timer", &lara->exposure_timer));
    SHOULD(JSON_READ_OPT(io, "poison_timer", &lara->poison.value));
    SHOULD(JSON_READ_OPT(io, "poison_target", &lara->poison.target));
    MUST(JSON_READ(io, "dive_count", &lara->dive_timer));
    MUST(JSON_READ(io, "death_count", &lara->death_timer));
    MUST(JSON_READ(io, "current_active", &lara->current.active));
    SHOULD(JSON_READ_OPT(io, "current_vel_x", &lara->current.vel.x));
    SHOULD(JSON_READ_OPT(io, "current_vel_z", &lara->current.vel.z));
    MUST(JSON_READ(io, "burn", &lara->burn));
    // Introduced in TRX 1.2
    SHOULD(JSON_READ_OPT(io, "electric", &lara->electric));

    MUST(JSON_READ(io, "mesh_effects", &lara->mesh_effects));

    // Introduced in TRX 1.10
    memset(lara->wet, 0, sizeof(lara->wet));
    if (JSON_ReadIO_HasKey(io, "wet")) {
        MUST(JSON_PUSH(io, "wet"));
        const int32_t count = MIN(JSON_ARRAY_LEN(io), LM_NUMBER_OF);
        for (int32_t i = 0; i < count; i++) {
            int32_t value = 0;
            MUST(JSON_READ_A(io, i, &value));
            lara->wet[i] = value;
        }
        MUST(JSON_POP(io));
    }
    MUST(JSON_READ(io, "extra_anim", &lara->extra_anim));
    MUST(JSON_READ(io, "water_surface_dist", &lara->water_surface_dist));

    MUST(JSON_READ(io, "hit_effect_count", &lara->hit_effect_count));
    int16_t hit_effect = NO_EFFECT;
    MUST(JSON_READ(io, "hit_effect", &hit_effect));
    lara->hit_effect =
        hit_effect != NO_EFFECT && g_Config.gameplay.enable_enhanced_saves
        ? Effect_Get(hit_effect)
        : nullptr;

    int16_t vehicle_idx = Lara_Vehicle_GetIndex();
    if (JSON_ReadIO_HasKey(io, "vehicle_item_number")) {
        MUST(JSON_READ(io, "vehicle_item_number", &vehicle_idx));
    } else {
        // Introduced in TRX 1.2
        MUST(JSON_READ(io, "vehicle_item_num", &vehicle_idx));
    }
    Lara_Vehicle_SetIndex(vehicle_idx);

    MUST(JSON_READ(io, "flare_age", &lara->flare.age));
    MUST(JSON_READ(io, "flare_frame", &lara->flare.frame_num));
    MUST(JSON_READ(io, "flare_control_left", &lara->flare.control));
    lara->lit_torch = false;
    SHOULD(JSON_READ_OPT(io, "lit_torch", &lara->lit_torch));

    // Read before the equipment, which draws the weapon in Lara's hand by
    // whether it carries its attachment.
    MUST(M_ReadAttachments(io, Inv_GetState()));

    MUST(JSON_PUSH(io, "skin"));
    LARA_SKIN_TYPE skin_type = LARA_SKIN_TYPE_DEFAULT;
    bool skin_is_default = false;
    MUST(JSON_READ(io, "skin_type", &skin_type));
    MUST(JSON_READ(io, "skin_is_default", &skin_is_default));
    if (!skin_is_default) {
        Lara_Skin_SetType(skin_type);
    }

    bool holsters_visible = true;
    MUST(JSON_READ(io, "holsters_visible", &holsters_visible));
    Lara_Skin_SetHolstersVisible(holsters_visible);

    MUST(JSON_PUSH(io, "equipment"));
    const int32_t mesh_count = JSON_ARRAY_LEN(io);
    if (mesh_count != LM_NUMBER_OF) {
        return JSON_ReadIO_Fail(
            io, "expected %d equipment meshes, got %d", LM_NUMBER_OF,
            mesh_count);
    }
    for (int32_t i = 0; i < LM_NUMBER_OF; i++) {
        LARA_SKIN_EQUIPMENT_TYPE type = EQUIPMENT_TYPE_NONE;
        int32_t data = -1;
        MUST(JSON_PUSH_INDEX(io, i));
        MUST(JSON_READ(io, "type", &type));
        MUST(JSON_READ(io, "data", &data));
        MUST(JSON_POP(io));

        if (type == EQUIPMENT_TYPE_WEAPON) {
            Lara_Skin_SetGunEquipment(i, data);
        } else if (type == EQUIPMENT_TYPE_EXTRA) {
            Lara_Skin_SetExtraEquipment(i, data);
        } else {
            Lara_Skin_ClearEquipment(i);
        }
    }
    MUST(JSON_POP(io));
    MUST(JSON_POP(io));
    Lara_Skin_ApplyOutfit();

    lara->target = nullptr;
    MUST(JSON_READ(io, "target_angle1", &lara->target_angles[0]));
    MUST(JSON_READ(io, "target_angle2", &lara->target_angles[1]));
    MUST(JSON_READ(io, "turn_rate", &lara->turn_rate));
    MUST(JSON_READ(io, "move_angle", &lara->move_angle));
    MUST(JSON_READ(io, "head_rot", &lara->head_rot));
    MUST(JSON_READ(io, "torso_rot", &lara->torso_rot));
    MUST(JSON_READ(io, "last_pos", &lara->last_pos));

    // Arms need no repair; the gun control recomputes them every frame.
    MUST(M_ReadArm(io, "left_arm", &lara->left_arm));
    MUST(M_ReadArm(io, "right_arm", &lara->right_arm));
    // Starts from no rounds, so that the save alone says what Lara carries.
    Inv_State_ClearAmmo(Inv_GetState());
    for (int32_t i = 0; i < Gun_Registry_GetCount(); i++) {
        const WEAPON_INFO *const info = Gun_Registry_GetByIndex(i);
        if (info->save_ammo_key == nullptr) {
            continue;
        }
        if (info->save_keys_required) {
            MUST(M_ReadAmmo(io, info->save_ammo_key, info->gun_type));
        } else {
            SHOULD(M_ReadAmmo(io, info->save_ammo_key, info->gun_type));
        }
    }
    MUST(M_ReadAmmoList(io, Inv_GetState()));

    if (JSON_ReadIO_HasKey(io, "weapon")) {
        MUST(JSON_PUSH(io, "weapon"));
        lara->gun_item_num = Item_Create();
        ITEM *const weapon_item = Item_Get(lara->gun_item_num);
        weapon_item->is_visible = true;
        weapon_item->room_num = NO_ROOM;
        // Introduced in TRX 1.2
        if (!SHOULD(M_ReadObjectID(io, "object_id", &weapon_item->object_id))) {
            MUST(M_ReadObjectID(io, "obj_id", &weapon_item->object_id));
        }
        MUST(M_ReadAnimNum(io, &weapon_item->anim_num));
        MUST(JSON_READ(io, "frame_num", &weapon_item->frame_num));
        MUST(JSON_READ(
            io, "current_anim_state", &weapon_item->current_anim_state));
        MUST(JSON_READ(io, "goal_anim_state", &weapon_item->goal_anim_state));
        MUST(JSON_POP(io));
        if (JSON_ReadIO_GetVersion(io) < SG_VERSION_19) {
            M_RepairItemAnim(weapon_item);
        }
    }

    MUST(JSON_PUSH(io, "interact_target"));
    MUST(JSON_READ(io, "item_num", &lara->interact_target.item_num));
    MUST(JSON_READ(io, "move_count", &lara->interact_target.move_count));
    MUST(JSON_READ(io, "is_moving", &lara->interact_target.is_moving));
    MUST(JSON_POP(io));

    // Introduced in TRX 1.14
    lara->pour.mesh = EXTRA_MESH_NONE;
    lara->pour.litres = 0;
    if (JSON_ReadIO_HasKey(io, "pour")) {
        MUST(JSON_PUSH(io, "pour"));
        int32_t mesh = EXTRA_MESH_NONE;
        MUST(JSON_READ(io, "mesh", &mesh));
        if (mesh >= 0 && mesh < NUM_EXTRA_MESHES) {
            lara->pour.mesh = mesh;
        }
        MUST(JSON_READ(io, "litres", &lara->pour.litres));
        MUST(JSON_POP(io));
    }

    // Introduced with the TR4 rope; missing in older saves.
    lara->rope.index = NO_ROPE;
    if (JSON_ReadIO_HasKey(io, "rope")) {
        MUST(JSON_PUSH(io, "rope"));
        MUST(JSON_READ(io, "index", &lara->rope.index));
        MUST(JSON_READ(io, "segment", &lara->rope.segment));
        MUST(JSON_READ(io, "direction", &lara->rope.direction));
        MUST(JSON_READ(io, "last_x_rot", &lara->rope.last_x_rot));
        MUST(JSON_READ(io, "arc_front", &lara->rope.arc_front));
        MUST(JSON_READ(io, "arc_back", &lara->rope.arc_back));
        MUST(JSON_READ(io, "max_x_forward", &lara->rope.max_x_forward));
        MUST(JSON_READ(io, "max_x_backward", &lara->rope.max_x_backward));
        MUST(JSON_READ(io, "d_frame", &lara->rope.d_frame));
        MUST(JSON_READ(io, "frame", &lara->rope.frame));
        MUST(JSON_READ(io, "frame_rate", &lara->rope.frame_rate));
        MUST(JSON_READ(io, "y_rot", &lara->rope.y_rot));
        MUST(JSON_READ(io, "offset", &lara->rope.offset));
        MUST(JSON_READ(io, "down_vel", &lara->rope.down_vel));
        MUST(JSON_READ(io, "flag", &lara->rope.flag));
        MUST(JSON_READ(io, "count", &lara->rope.count));
        MUST(JSON_POP(io));
    }
    if (JSON_ReadIO_HasKey(io, "rope_state")) {
        MUST(M_ReadRopeState(io));
    }

    // Introduced with TR4 Henchmen.
    SHOULD(JSON_READ(io, "blind_timer", &lara->blind_timer));

    return OK;
}

static bool M_IsValidItemObject(
    const OBJECT_ID saved_obj_id, const OBJECT_ID initial_obj_id)
{
    if (saved_obj_id == initial_obj_id) {
        return true;
    }
    if (ObjectFamily_Has(initial_obj_id, OBJ_FAMILY_GUN)
        && ObjectFamily_Has(saved_obj_id, OBJ_FAMILY_GUN)) {
        return true;
    }

    // used receptacles
    if (ObjectLink_Get(initial_obj_id, OBJ_LINK_RECEPTACLE_TO_DONE)
        == saved_obj_id) {
        return true;
    }
    // ammo left behind by an already collected gun
    if (ObjectLink_GetInverse(saved_obj_id, OBJ_LINK_GUN_TO_AMMO)
        == initial_obj_id) {
        return true;
    }

    // clang-format off
    switch (saved_obj_id) {
        // dual-state animals
        case O_ALLIGATOR: return initial_obj_id == O_CROCODILE;
        case O_CROCODILE: return initial_obj_id == O_ALLIGATOR;
        case O_RAT: return initial_obj_id == O_VOLE;
        case O_VOLE: return initial_obj_id == O_RAT;
        // skidoo swaps
        case O_SKIDOO_FAST: return initial_obj_id == O_SKIDOO_ARMED;
        // default
        default: return false;
    }
    // clang-format on
}

static int16_t M_ResolveItem(JSON_READ_IO *const io, const int16_t read_index)
{
    const char *item_name = nullptr;
    if (JSON_ReadIO_HasKey(io, "name")) {
        if (!Result_Absorb(JSON_READ(io, "name", &item_name))) {
            return NO_ITEM;
        }
        const ITEM *const item = Item_GetByName(item_name);
        if (item == nullptr) {
            LOG_WARNING(
                "invalid item name '%s' (read index %d)", item_name,
                read_index);
            return NO_ITEM;
        }

        return Item_GetIndex(item);
    }

    int16_t item_num = -1;
    if (!Result_Absorb(JSON_READ_OPT(io, "index", &item_num))) {
        return NO_ITEM;
    }
    if (item_num < 0) {
        item_num = read_index; // TODO: remove after TRX 2.0
    }

    if (item_num < 0 || item_num >= Item_GetLevelCount()) {
        LOG_WARNING(
            "invalid item index %d (read index %d)", item_num, read_index);
        return NO_ITEM;
    }

    return item_num;
}

// Animated spikes reset on load unless the fix is on.
static bool M_IsResettingSpikes(const OBJECT_ID obj_id)
{
    return obj_id == O_SPIKES && !g_Config.gameplay.fix_animated_spikes;
}

// Saves before SG_VERSION_22 kept no item spawned during play, so a drop that
// had left its carrier's hands is spawned again.
static void M_RespawnLegacyDrop(
    const int16_t carrier_num, CARRIED_ITEM *const carried_item)
{
    if (carried_item->status == DS_COLLECTED
        || carried_item->spawn_num == NO_ITEM
        || carried_item->spawn_num < Item_GetLevelCount()) {
        return;
    }
    carried_item->spawn_num =
        Item_Spawn(Item_Get(carrier_num), carried_item->object_id);
}

// Reads the parts of the item the save holds. Saves before SG_VERSION_22 hold
// only the parts each object asked for.
static RESULT M_ReadItemAt(JSON_READ_IO *const io, const int16_t item_num)
{
    const bool is_legacy = JSON_ReadIO_GetVersion(io) < SG_VERSION_22;
    ITEM *const item = Item_Get(item_num);

    OBJECT_ID object_id = NO_OBJECT;
    if (!SHOULD(M_ReadObjectID(io, "object_id", &object_id))) {
        SaveGame_NoteDropped("an item");
        return OK;
    }

    const OBJECT *const obj = Object_Get(object_id);
    if (!M_IsValidItemObject(object_id, item->object_id)) {
        LOG_WARNING(
            "Not restoring an item: the level has %s there, the save has %s",
            Object_GetName(item->object_id), Object_GetName(object_id));
        SaveGame_NoteDropped("an item");
        return OK;
    }
    item->object_id = object_id;

    {
        // Introduced in TRX 1.9
        int32_t mesh_bits = 0;
        MUST(JSON_READ_OPT(io, "mesh_bits", &mesh_bits));
        if (mesh_bits != 0) {
            item->mesh_bits = (uint32_t)mesh_bits;
        }
    }

    if (JSON_ReadIO_HasKey(io, "shade_1")) {
        MUST(JSON_READ(io, "shade_1", &item->shade.value_1));
        MUST(JSON_READ(io, "shade_2", &item->shade.value_2));
    }

    if (JSON_ReadIO_HasKey(io, "room_num")) {
        MUST(JSON_READ(io, "pos", &item->pos));
        MUST(JSON_READ(io, "rot", &item->rot));
        MUST(JSON_READ(io, "speed", &item->speed));
        MUST(JSON_READ(io, "fall_speed", &item->fall_speed));
        int16_t room_num = NO_ROOM;
        MUST(JSON_READ(io, "room_num", &room_num));
        if (room_num != NO_ROOM) {
            Item_UpdateRoom(item_num, room_num);
        } else if (!is_legacy && item->room_num != NO_ROOM) {
            Item_UpdateRoom(item_num, NO_ROOM);
        }
        if (JSON_ReadIO_HasKey(io, "floor")) {
            MUST(JSON_READ(io, "floor", &item->floor));
        } else {
            m_ReadPositions[item_num] = true;
        }
    }

    if (JSON_ReadIO_HasKey(io, "current_anim")
        && !M_IsResettingSpikes(object_id)) {
        // TRX >= 1.1 animated puzzle holes became animated
        SHOULD(JSON_READ_OPT(io, "current_anim", &item->current_anim_state));
        SHOULD(JSON_READ_OPT(io, "goal_anim", &item->goal_anim_state));
        SHOULD(JSON_READ_OPT(io, "required_anim", &item->required_anim_state));
        SHOULD(M_ReadAnimNum(io, &item->anim_num));
        SHOULD(JSON_READ_OPT(io, "frame_num", &item->frame_num));
        SHOULD(JSON_READ_OPT(io, "prev_frame_num", &item->prev_frame_num));

        // Prevent issues with pre-injection saves and Lara's enhanced
        // animation set.
        if (item->object_id == O_LARA
            && item->anim_num < LARA_ORIGINAL_ANIM_COUNT) {
            item->anim_num += obj->anim_idx;
        }

        // Lara's anim may belong to a vehicle rather than to herself.
        if (JSON_ReadIO_GetVersion(io) < SG_VERSION_19
            && item->object_id != O_LARA) {
            M_RepairItemAnim(item);
        }
    }

    if (JSON_ReadIO_HasKey(io, "hitpoints")) {
        MUST(JSON_READ(io, "hitpoints", &item->hit_points));
        // Saves before SG_VERSION_23 hold Lara's starting health as her
        // maximum, so she keeps the maximum the level gave her.
        if (JSON_ReadIO_GetVersion(io) >= SG_VERSION_23
            || object_id != O_LARA) {
            MUST(JSON_READ(io, "max_hitpoints", &item->max_hit_points));
        }
    }
    MUST(ObjectProperty_ReadItemOverrides(io, item));

    if (JSON_ReadIO_HasKey(io, "flags") && !M_IsResettingSpikes(object_id)) {
        uint16_t flags = 0;
        SHOULD(JSON_READ_OPT(io, "flags", &flags));
        item->trigger = (ITEM_TRIGGER_STATE) {
            .mask = (flags & IF_CODE_BITS) >> TRIGGER_MASK_SHIFT,
            .reversed = (flags & IF_REVERSE) != 0,
            .switch_spent = (flags & IF_ONE_SHOT_SWITCH) != 0,
            .anti_spent = (flags & IF_ONE_SHOT_ANTITRIGGER) != 0,
        };
        item->is_destroyed = (flags & IF_DESTROYED) != 0;
        item->trigger.spent = (flags & IF_ONE_SHOT) != 0;
        SHOULD(JSON_READ_OPT(io, "timer", &item->timer));
        // Unpack the released save format's status into the visibility and
        // finished axes; is_simulated comes from the separate "active" field
        // below. A missing key leaves the level-load axes untouched.
        int32_t saved_status = -1;
        SHOULD(JSON_READ_OPT(io, "status", &saved_status));
        if (saved_status >= 0) {
            item->is_visible = saved_status != IS_INVISIBLE;
            item->is_finished = saved_status == IS_DEACTIVATED;
        }
        // Written since the axes split; a hidden finished item packs to
        // IS_INVISIBLE, so the status alone would drop the marker. Released
        // saves lack the key and keep the value derived above.
        MUST(JSON_READ_OPT(io, "finished", &item->is_finished));

        if (item->is_destroyed) {
            Item_Destroy(item_num);
        } else {
            bool is_active = false;
            SHOULD(JSON_READ_OPT(io, "active", &is_active));
            if (is_active && !item->is_simulated) {
                Item_AddSimulated(item_num);
                // Item_AddSimulated skips control-less items, which cannot
                // join the simulation list; they still carry the axis, set
                // where something else simulates them (the skidoo the driver
                // puppets, in skidoo_driver.c).
                item->is_simulated = true;
            } else if (
                !is_active && saved_status == IS_ACTIVE
                && ObjectFamily_Has(item->object_id, OBJ_FAMILY_RECEPTACLE)) {
                // A released save recorded a receptacle's armed "key inserted"
                // state as IS_ACTIVE without the active bit - the keyhole was
                // control-less and never joined the active list. New saves
                // carry active=true and take the branch above. Re-arm it so
                // the pending key trigger still fires (Keyhole_Trigger reads
                // Item_IsInPlay, which needs is_simulated).
                Item_AddSimulated(item_num);
            }
            SHOULD(JSON_READ_OPT(io, "gravity", &item->gravity));
            // Introduced in TRX 1.2
            MUST(JSON_READ_OPT(io, "collidable", &item->is_collidable));
        }
        // Introduced in TRX 1.2: ai_tag not written if zero; ai_bits always
        // written beginning in TRX 1.12
        MUST(JSON_READ_OPT(io, "ai_bits", &item->ai_bits));
        MUST(JSON_READ_OPT(io, "ai_tag", &item->ai_tag));
        // Introduced in TRX 1.10, not written if zero
        MUST(JSON_READ_OPT(io, "fade", &item->fade));
        // Introduced in TRX 1.12, not written if false
        MUST(JSON_READ_OPT(io, "poisoned", &item->is_poisoned));

        bool intelligent = obj->intelligent;
        // Introduced in TRX 1.2
        SHOULD(JSON_READ_OPT(io, "intelligent", &intelligent));
        if (intelligent) {
            LOT_EnableBaddieAI(item_num, true);
            CREATURE *const creature = item->creature_data;
            if (creature != nullptr) {
                MUST(JSON_READ(io, "head_rot", &creature->head_rotation));
                MUST(JSON_READ(io, "neck_rot", &creature->neck_rotation));
                MUST(JSON_READ(io, "max_turn", &creature->maximum_turn));
                MUST(JSON_READ(io, "creature_flags", &creature->flags));
                MUST(JSON_READ(io, "creature_mood", &creature->mood));
                if (JSON_ReadIO_HasKey(io, "creature")) {
                    MUST(JSON_PUSH(io, "creature"));
                    // Introduced in TRX 1.2
                    MUST(JSON_READ(io, "alerted", &creature->alerted));
                    MUST(JSON_READ(io, "head_left", &creature->head_left));
                    MUST(JSON_READ(io, "head_right", &creature->head_right));
                    MUST(
                        JSON_READ(io, "reached_goal", &creature->reached_goal));
                    MUST(JSON_READ(io, "patrol_2", &creature->patrol_2));
                    MUST(
                        JSON_READ(io, "hurt_by_lara", &creature->hurt_by_lara));
                    MUST(JSON_READ(
                        io, "damage_from_lara", &creature->damage_from_lara));
                    // Introduced in TRX 1.11
                    int32_t enemy_num = NO_ITEM;
                    SHOULD(JSON_READ_OPT(io, "enemy", &enemy_num));
                    creature->enemy =
                        enemy_num == NO_ITEM ? nullptr : Item_Get(enemy_num);
                    // Introduced in TRX 1.12
                    SHOULD(JSON_READ_OPT(
                        io, "is_jumping", &creature->lot.is_jumping));
                    SHOULD(JSON_READ_OPT(
                        io, "is_monkeying", &creature->lot.is_monkeying));
                    MUST(JSON_PUSH(io, "joint_rotations"));
                    for (int32_t i = 0; i < 4; i++) {
                        // Introduced in TRX 1.2
                        SHOULD(
                            JSON_READ_A(io, i, &creature->joint_rotation[i]));
                    }
                    MUST(JSON_POP(io));
                    MUST(JSON_POP(io));
                }
            }
        } else if (obj->intelligent) {
            item->creature_data = nullptr;
            item->extra_rotations = nullptr;
        }
    }

    if (JSON_ReadIO_HasKey(io, "carried_items")) {
        MUST(JSON_PUSH(io, "carried_items"));
        CARRIED_ITEM *carried_item = item->carried_item;
        CARRIED_ITEM *prev_item = nullptr;
        const int32_t carried_count = JSON_ARRAY_LEN(io);
        for (int32_t j = 0; j < carried_count; j++) {
            MUST(JSON_PUSH_INDEX(io, j));
            const bool is_level_drop = carried_item != nullptr;
            if (carried_item == nullptr) {
                carried_item = GameBuf_Alloc(sizeof(CARRIED_ITEM), GBUF_ITEMS);
                carried_item->next_item = nullptr;
                carried_item->spawn_num = NO_ITEM;
                if (prev_item != nullptr) {
                    prev_item->next_item = carried_item;
                } else {
                    item->carried_item = carried_item;
                }
            }
            // Introduced in TRX 1.2. Must be read for both newly allocated and
            // pre-existing carried entries (e.g. gameflow-defined drops).
            SHOULD(JSON_READ_OPT(io, "spawn_num", &carried_item->spawn_num));

            // The level names what its drops are; TR2-style drops used to be
            // saved without one.
            OBJECT_ID drop_object_id = NO_OBJECT;
            MUST(M_ReadObjectID(io, "object_id", &drop_object_id));
            if (!is_level_drop) {
                carried_item->object_id = drop_object_id;
            }
            MUST(JSON_READ(io, "pos", &carried_item->pos));
            MUST(JSON_READ(io, "y_rot", &carried_item->rot.y));
            MUST(JSON_READ(io, "room_num", &carried_item->room_num));
            MUST(JSON_READ(io, "fall_speed", &carried_item->fall_speed));
            MUST(JSON_READ(io, "status", &carried_item->status));

            if (is_legacy) {
                M_RespawnLegacyDrop(item_num, carried_item);
            }
            Carrier_SyncItem(carried_item);

            prev_item = carried_item;
            carried_item = carried_item->next_item;
            MUST(JSON_POP(io));
        }
        MUST(JSON_POP(io));
    }

    if (obj->priv_size > 0 && obj->priv_load_func != nullptr) {
        // "priv" introduced in TRX 1.2
        const char *const priv_key = JSON_ReadIO_HasKey(io, "priv")
            ? "priv"
            : (JSON_ReadIO_HasKey(io, "data") ? "data" : nullptr);
        if (priv_key != nullptr) {
            MUST(JSON_PUSH(io, priv_key));
            MUST(
                obj->priv_load_func(item, io), "%s",
                Object_GetName(item->object_id));
            MUST(JSON_POP(io));
        }
    }

    if (g_TRVersion >= 2) {
        // TODO: make this call in both engines consistently
        if (obj->handle_save_func != nullptr) {
            obj->handle_save_func(item, SAVEGAME_STAGE_AFTER_LOAD);
        }
    }

    return OK;
}

static RESULT M_ReadItem(JSON_READ_IO *const io, const int16_t read_index)
{
    const int16_t item_num = M_ResolveItem(io, read_index);
    if (item_num == NO_ITEM) {
        // soft exit for unresolvable items
        return OK;
    }
    return M_ReadItemAt(io, item_num);
}

static int16_t M_ResolveLevelItem(
    JSON_READ_IO *const io, const int16_t index, const OBJECT_ID object_id,
    const bool is_level_changed)
{
    int16_t item_num = index;
    if (JSON_ReadIO_HasKey(io, "name")) {
        const char *name = nullptr;
        if (!Result_Absorb(JSON_READ(io, "name", &name))) {
            return NO_ITEM;
        }
        const ITEM *const item = Item_GetByName(name);
        if (item != nullptr) {
            item_num = Item_GetIndex(item);
        }
    }

    if (item_num >= Item_GetLevelCount()) {
        LOG_WARNING("Not restoring item %d: the level has no such item", index);
        return NO_ITEM;
    }
    const OBJECT_ID level_object_id = Item_Get(item_num)->object_id;
    if (is_level_changed && !M_IsValidItemObject(object_id, level_object_id)) {
        LOG_WARNING(
            "Not restoring item %d: the level has %s there, the save has %s",
            index, Object_GetName(level_object_id), Object_GetName(object_id));
        return NO_ITEM;
    }
    return item_num;
}

// An item with a creator waits for the creator to make it again. Any other is
// placed in its slot, to be initialised by the save.
static int16_t M_ReserveSpawnedItem(
    JSON_READ_IO *const io, const int16_t index, const OBJECT_ID object_id,
    const int16_t creator_num)
{
    if (!Object_Get(object_id)->loaded) {
        LOG_WARNING(
            "Not restoring item %d: %s is not loaded", index,
            Object_GetName(object_id));
        return NO_ITEM;
    }
    int16_t room_num = NO_ROOM;
    if (!Result_Absorb(JSON_READ(io, "room_num", &room_num))) {
        return NO_ITEM;
    }
    // An item out of the world, carried or held, is still set up in a room
    // before it leaves it.
    if (room_num == NO_ROOM) {
        room_num = 0;
    }
    if (Room_Get(room_num) == nullptr) {
        LOG_WARNING(
            "Not restoring item %d: the level has no room %d", index, room_num);
        return NO_ITEM;
    }
    XYZ_32 pos = {};
    XYZ_16 rot = {};
    if (!Result_Absorb(JSON_READ(io, "pos", &pos))
        || !Result_Absorb(JSON_READ(io, "rot", &rot))) {
        return NO_ITEM;
    }
    if (!Item_Reserve(index, creator_num)) {
        LOG_WARNING("Not restoring item %d: the slot is taken", index);
        return NO_ITEM;
    }
    if (creator_num != NO_ITEM) {
        return index;
    }

    ITEM *const item = Item_Get(index);
    item->object_id = object_id;
    item->room_num = room_num;
    item->pos = pos;
    item->rot = rot;
    m_PlacedItems[index] = true;
    return index;
}

// Level items are matched by name where they have one, so a level whose items
// moved since the save still finds them. A changed level also has its items
// checked against the save's objects, and an item spawned during play never
// takes a slot the level now fills.
static int16_t M_ReserveItem(
    JSON_READ_IO *const io, const int32_t saved_level_count,
    const bool is_level_changed)
{
    int16_t index = NO_ITEM;
    if (!Result_Absorb(JSON_READ(io, "index", &index))) {
        return NO_ITEM;
    }
    if (index < 0 || index >= MAX_ITEMS) {
        LOG_WARNING("invalid item index %d", index);
        return NO_ITEM;
    }
    OBJECT_ID object_id = NO_OBJECT;
    if (!SHOULD(M_ReadObjectID(io, "object_id", &object_id))) {
        SaveGame_NoteDropped("an item");
        return NO_ITEM;
    }

    int16_t creator_num = NO_ITEM;
    if (!Result_Absorb(JSON_READ_OPT(io, "creator", &creator_num))) {
        return NO_ITEM;
    }
    if (creator_num < saved_level_count) {
        creator_num = NO_ITEM;
    }

    if (index >= saved_level_count && m_SavedItems[index]) {
        LOG_WARNING("Not restoring item %d: the save holds it twice", index);
        return NO_ITEM;
    }
    const int16_t item_num = index < saved_level_count
        ? M_ResolveLevelItem(io, index, object_id, is_level_changed)
        : M_ReserveSpawnedItem(io, index, object_id, creator_num);
    if (item_num == NO_ITEM) {
        return NO_ITEM;
    }
    if (m_SavedItems[item_num]) {
        LOG_WARNING("Not restoring item %d: the save holds it twice", index);
        return NO_ITEM;
    }
    m_SavedItems[item_num] = true;
    return item_num;
}

static RESULT M_ReadSavedItem(JSON_READ_IO *const io, const int16_t item_num)
{
    if (JSON_ReadIO_HasKey(io, "name")) {
        const char *name = nullptr;
        MUST(JSON_READ(io, "name", &name));
        if (!Item_SetName(item_num, name)) {
            LOG_WARNING("Item %d cannot take the name '%s'", item_num, name);
        }
    }
    return M_ReadItemAt(io, item_num);
}

// Every slot the level owns is in the save, and every other live item, in its
// slot. The level has set up its own items again. The save reserves the slots
// of the others before any is set up, those an item makes as it is
// initialised for that item to make again, then reads them all. An item whose
// creator did not make it again is set up on its own.
static RESULT M_LoadItems(JSON_READ_IO *const io)
{
    int32_t saved_level_count = Item_GetLevelCount();
    MUST(JSON_READ_OPT(io, "level_item_count", &saved_level_count));
    const bool is_level_changed = saved_level_count != Item_GetLevelCount();
    if (is_level_changed) {
        LOG_WARNING(
            "The level had %d items when saved and has %d now",
            saved_level_count, Item_GetLevelCount());
    }

    memset(m_SavedItems, 0, sizeof(m_SavedItems));
    memset(m_PlacedItems, 0, sizeof(m_PlacedItems));
    MUST(JSON_PUSH(io, "items"));
    const int32_t count = MIN(JSON_ARRAY_LEN(io), MAX_ITEMS);
    for (int32_t i = 0; i < count; i++) {
        MUST(JSON_PUSH_INDEX(io, i));
        m_EntryItems[i] =
            M_ReserveItem(io, saved_level_count, is_level_changed);
        MUST(JSON_POP(io));
    }

    for (int16_t i = 0; i < Item_GetTotalCount(); i++) {
        if (m_PlacedItems[i]) {
            Item_Initialise(i);
        }
    }

    for (int32_t i = 0; i < count; i++) {
        const int16_t item_num = m_EntryItems[i];
        if (item_num < saved_level_count || m_PlacedItems[item_num]
            || !Item_Get(item_num)->is_destroyed) {
            continue;
        }
        MUST(JSON_PUSH_INDEX(io, i));
        OBJECT_ID object_id = NO_OBJECT;
        MUST(M_ReadObjectID(io, "object_id", &object_id));
        m_EntryItems[i] =
            M_ReserveSpawnedItem(io, item_num, object_id, NO_ITEM);
        MUST(JSON_POP(io));
        if (m_EntryItems[i] != NO_ITEM) {
            Item_Initialise(m_EntryItems[i]);
        }
    }

    Savegame_ProcessItemsBeforeLoad();
    for (int32_t i = 0; i < count; i++) {
        if (m_EntryItems[i] == NO_ITEM) {
            continue;
        }
        MUST(JSON_PUSH_INDEX(io, i));
        MUST(M_ReadSavedItem(io, m_EntryItems[i]));
        MUST(JSON_POP(io));
    }
    MUST(JSON_POP(io));
    return OK;
}

static RESULT M_LoadLegacyItems(JSON_READ_IO *const io)
{
    memset(m_ReadPositions, 0, sizeof(m_ReadPositions));
    MUST(JSON_PUSH(io, "items"));
    const int32_t count = JSON_ARRAY_LEN(io);
    Savegame_ProcessItemsBeforeLoad();
    for (int32_t i = 0; i < count; i++) {
        MUST(JSON_PUSH_INDEX(io, i));
        MUST(M_ReadItem(io, i));
        MUST(JSON_POP(io));
    }
    MUST(JSON_POP(io));

    // These saves hold no floor heights, so those of the items that moved are
    // worked out again once every item is in place.
    for (int16_t i = 0; i < Item_GetTotalCount(); i++) {
        ITEM *const item = Item_Get(i);
        const OBJECT *const obj = Object_Get(item->object_id);
        if (!m_ReadPositions[i]
            || (obj->shadow_size == 0 && !obj->load_floor)) {
            continue;
        }
        int16_t room_num = item->room_num;
        const SECTOR *const sector = Room_GetSector(item->pos, &room_num);
        item->floor = Room_GetHeight(sector, item->pos);
    }
    Room_ResetProbeTracking();
    return OK;
}

static RESULT M_ReadEffect(JSON_READ_IO *const io)
{
    int32_t room_num = NO_ROOM;
    if (JSON_ReadIO_HasKey(io, "room_number")) {
        MUST(JSON_READ(io, "room_number", &room_num));
    } else {
        // Introduced in TRX 1.2
        MUST(JSON_READ(io, "room_num", &room_num));
    }

    OBJECT_ID object_id = NO_OBJECT;
    if (JSON_ReadIO_HasKey(io, "object_number")) {
        MUST(M_ReadObjectID(io, "object_number", &object_id));
    } else {
        // Introduced in TRX 1.2
        MUST(M_ReadObjectID(io, "object_id", &object_id));
    }

    const int16_t effect_num = Effect_Create(object_id, room_num);
    if (effect_num == NO_EFFECT) {
        return OK;
    }

    EFFECT *const effect = Effect_Get(effect_num);
    MUST(JSON_READ(io, "pos", &effect->pos));
    MUST(JSON_READ(io, "rot", &effect->rot));
    MUST(JSON_READ(io, "speed", &effect->speed));
    MUST(JSON_READ(io, "fall_speed", &effect->fall_speed));
    if (JSON_ReadIO_HasKey(io, "frame_number")) {
        MUST(JSON_READ(io, "frame_number", &effect->frame_num));
    } else {
        // Introduced in TRX 1.2
        MUST(JSON_READ(io, "frame_num", &effect->frame_num));
    }
    MUST(JSON_READ(io, "counter", &effect->counter));
    MUST(JSON_READ(io, "shade", &effect->shade));
    SHOULD(JSON_READ_OPT(io, "flag1", &effect->flag1));
    SHOULD(JSON_READ_OPT(io, "flag2", &effect->flag2));

    const OBJECT *const obj = Object_Get(object_id);
    if (obj->effect_priv_load_func != nullptr
        && JSON_ReadIO_HasKey(io, "priv")) {
        MUST(JSON_PUSH(io, "priv"));
        MUST(
            obj->effect_priv_load_func(effect, io), "%s",
            Object_GetName(object_id));
        MUST(JSON_POP(io));
    }
    return OK;
}

static RESULT M_ReadFlare(JSON_READ_IO *const io)
{
    const int16_t item_num = Item_Create();
    ITEM *const item = Item_Get(item_num);
    item->object_id = O_FLARE_ITEM;
    MUST(JSON_READ(io, "pos", &item->pos));
    MUST(JSON_READ(io, "rot", &item->rot));
    MUST(JSON_READ(io, "room_num", &item->room_num));
    Item_Initialise(item_num);
    item->shade.value_1 = -1;
    MUST(JSON_READ(io, "speed", &item->speed));
    MUST(JSON_READ(io, "fall_speed", &item->fall_speed));
    int32_t flare_age;
    MUST(JSON_READ(io, "age", &flare_age));
    FlareItem_SetAge(item, flare_age & 0x7FFF, (flare_age & 0x8000) != 0);
    Item_AddSimulated(item_num);
    return OK;
}

// Returns the timestamp to resume the track at, or -1.0 to play it from the
// start.
static double M_GetMusicSeekTimestamp(
    const MUSIC_SLOT track_id, const MUSIC_PLAY_MODE mode,
    const MUSIC_SLOT ambient_track, const double timestamp)
{
    const bool is_ambient = mode == MPM_LOOP && track_id == ambient_track;
    if (is_ambient
        && g_Config.audio.music_load_condition != MUSIC_LOAD_CONDITION_ALWAYS) {
        return -1.0;
    }
    return timestamp;
}

static RESULT M_ReadMusicTracks(JSON_READ_IO *const io)
{
    MUSIC_SLOT ambient_track = MX_INACTIVE;
    MUST(JSON_READ(io, "current_ambient", &ambient_track));

    Music_Stop();
    if (ambient_track != MX_INACTIVE) {
        // Always restart the ambient as it may have changed based on the
        // current position in the level.
        Music_PlayBySlot(ambient_track, MPM_LOOP);
    }

    if (g_Config.audio.music_load_condition == MUSIC_LOAD_CONDITION_NEVER) {
        return OK;
    }

    if (JSON_ReadIO_HasKey(io, "streams")) {
        MUST(JSON_PUSH(io, "streams"));
        // TRX 1.2
        const int32_t stream_count = JSON_ARRAY_LEN(io);
        for (int32_t i = 0; i < stream_count; i++) {
            MUSIC_SLOT track_id = MX_INACTIVE;
            MUSIC_PLAY_MODE mode = MPM_ONCE;
            double timestamp = -1.0;
            MUST(JSON_PUSH_INDEX(io, i));
            MUST(JSON_READ(io, "track", &track_id));
            MUST(JSON_READ(io, "mode", &mode));
            MUST(JSON_READ(io, "timestamp", &timestamp));
            MUST(JSON_POP(io));

            if (track_id == MX_INACTIVE) {
                continue;
            }
            const double seek_to = M_GetMusicSeekTimestamp(
                track_id, mode, ambient_track, timestamp);
            if (Music_PlayAtBySlot(track_id, mode, seek_to) < 0) {
                LOG_WARNING(
                    "Could not load stream track %d at timestamp %lf.",
                    track_id, timestamp);
            }
        }
        MUST(JSON_POP(io));
    } else {
        MUSIC_SLOT current_track = MX_INACTIVE;
        double timestamp = -1.0;
        MUST(JSON_READ(io, "current_track", &current_track));
        MUST(JSON_READ(io, "timestamp", &timestamp));

        const bool is_ambient = current_track == ambient_track;
        const MUSIC_PLAY_MODE mode = is_ambient ? MPM_LOOP : MPM_ONCE;
        const double seek_to = M_GetMusicSeekTimestamp(
            current_track, mode, ambient_track, timestamp);
        if (current_track != MX_INACTIVE
            && Music_PlayAtBySlot(current_track, mode, seek_to) < 0) {
            LOG_WARNING(
                "Could not load current track %d at timestamp %lf.",
                current_track, timestamp);
        }
    }

    return OK;
}

static void M_ApplyMusicTrackFlags(const MUSIC_SLOT slot, const uint32_t flags)
{
    MUSIC_TRACK_STATE *const track = Music_GetTrackState(slot);
    track->mask = (flags & MTF_CODE_BITS) >> TRIGGER_MASK_SHIFT;
    track->is_one_shot = (flags & MTF_ONE_SHOT) != 0;
    track->delay = flags & 0xFF;
}

static RESULT M_ReadMusicTrackFlagsByTrack(JSON_READ_IO *const io)
{
    if (!g_Config.audio.load_music_triggers) {
        return OK;
    }

    const int32_t count = JSON_ARRAY_LEN(io);
    for (int32_t i = 0; i < count; i++) {
        MUST(JSON_PUSH_INDEX(io, i));
        CATALOG_ID id = NO_CATALOG_ID;
        MUST(SaveGame_ReadIdentity(io, "slot", "key", CATALOG_MUSIC, &id));
        const MUSIC_SLOT slot = Catalog_IDToSlot(CATALOG_MUSIC, id, -1);
        uint32_t flags = 0;
        MUST(JSON_READ(io, "flags", &flags));
        if (slot >= 0 && slot < MAX_MUSIC_TRACKS) {
            M_ApplyMusicTrackFlags(slot, flags);
        }
        MUST(JSON_POP(io));
    }
    return OK;
}

static RESULT M_ReadMusicTrackFlags(JSON_READ_IO *const io)
{
    if (!g_Config.audio.load_music_triggers) {
        return OK;
    }

    const int32_t count = JSON_ARRAY_LEN(io);
    if (count > MAX_MUSIC_TRACKS) {
        return JSON_ReadIO_Fail(
            io, "expected at most %d music track flags, got %d",
            MAX_MUSIC_TRACKS, count);
    }

    for (int32_t i = 0; i < count; i++) {
        uint32_t flags;
        MUST(JSON_READ_A(io, i, &flags));
        M_ApplyMusicTrackFlags(i, flags);
    }

    return OK;
}

static RESULT M_ReadLevelStats(JSON_READ_IO *const io, LEVEL_STATS *const stats)
{
    MUST(JSON_READ(io, "timer", &stats->timer));
    MUST(JSON_READ(io, "ammo_hits", &stats->ammo_hits));
    MUST(JSON_READ(io, "ammo_used", &stats->ammo_used));
    MUST(JSON_READ(io, "medipacks_used", &stats->medipacks_used));
    int32_t distance;
    MUST(JSON_READ(io, "distance_travelled", &distance));
    stats->distance_travelled = (uint32_t)distance;
    MUST(JSON_READ(io, "kills", &stats->counts[STATS_CAT_KILLS]));
    SHOULD(JSON_READ(io, "crystals", &stats->counts[STATS_CAT_CRYSTALS]));
    MUST(JSON_READ(io, "pickups", &stats->counts[STATS_CAT_PICKUPS]));
    MUST(JSON_READ(io, "secrets", &stats->secret_flags));
    return OK;
}

static RESULT M_ReadResumeInfo(
    JSON_READ_IO *const io, RESUME_INFO *const resume)
{
    resume->lara_hitpoints = g_Config.gameplay.start_lara_hitpoints;
    MUST(JSON_READ(io, "lara_hitpoints", &resume->lara_hitpoints));
    MUST(JSON_READ(io, "gun_status", &resume->gun_status)); // LGS_ARMLESS
    MUST(SaveGame_ReadIdentity(
        io, "gun_type", "gun_key", CATALOG_WEAPONS,
        &resume->equipped_gun_type)); // LGT_UNARMED
    MUST(SaveGame_ReadIdentity(
        io, "holsters_gun_type", "holsters_gun_key", CATALOG_WEAPONS,
        &resume->holsters_gun_type)); // LGT_UNKNOWN

    MUST(SaveGame_ReadIdentity(
        io, "back_gun_type", "back_gun_key", CATALOG_WEAPONS,
        &resume->back_gun_type)); // LGT_UNKNOWN
    MUST(JSON_READ(io, "costume", &resume->flags.costume));

    Inv_State_ClearAmmo(&resume->inv);
    for (int32_t i = 0; i < Gun_Registry_GetCount(); i++) {
        const WEAPON_INFO *const info = Gun_Registry_GetByIndex(i);
        if (info->save_resume_has_key == nullptr) {
            continue;
        }
        int32_t ammo = 0;
        bool has_weapon = false;
        if (info->save_keys_required) {
            MUST(JSON_READ(io, info->save_resume_ammo_key, &ammo));
            MUST(JSON_READ(io, info->save_resume_has_key, &has_weapon));
        } else {
            SHOULD(JSON_READ_OPT(io, info->save_resume_ammo_key, &ammo));
            SHOULD(JSON_READ_OPT(io, info->save_resume_has_key, &has_weapon));
        }
        Inv_State_SetKindAmmo(
            &resume->inv, info->gun_type, Gun_GetAmmoObject(info->gun_type),
            ammo);
        Inv_State_SetCount(
            &resume->inv, Gun_GetGunObject(info->gun_type), has_weapon ? 1 : 0);
    }
    MUST(M_ReadAmmoList(io, &resume->inv));
    MUST(M_ReadAttachments(io, &resume->inv));

    // Introduced in TRX 1.9
    bool has_binoculars = false;
    SHOULD(JSON_READ_OPT(io, "has_binoculars", &has_binoculars));
    Inv_State_SetCount(&resume->inv, O_BINOCULARS_ITEM, has_binoculars ? 1 : 0);

    for (const SAVEGAME_RESUME_ITEM *entry = g_Savegame_ResumeItems;
         entry->key != nullptr; entry++) {
        int32_t qty = 0;
        if (entry->required) {
            MUST(JSON_READ(io, entry->key, &qty));
        } else {
            SHOULD(JSON_READ_OPT(io, entry->key, &qty));
        }
        Inv_State_SetCount(&resume->inv, entry->object_id, qty);
    }

    MUST(JSON_READ(io, "available", &resume->flags.available));

    // Introduced in TRX 1.2
    resume->level_completed = false;
    resume->prev_level = -1;
    resume->hurt_allies = false;
    SHOULD(JSON_READ_OPT(io, "level_completed", &resume->level_completed));
    SHOULD(JSON_READ_OPT(io, "prev_level", &resume->prev_level));
    SHOULD(JSON_READ_OPT(io, "hurt_allies", &resume->hurt_allies));

    // Introduced in TRX 1.10
    resume->burning = false;
    SHOULD(JSON_READ_OPT(io, "burning", &resume->burning));

    // Introduced in TRX 1.12
    resume->flare_age = 0;
    SHOULD(JSON_READ_OPT(io, "flare_age", &resume->flare_age));

    MUST(M_ReadLevelStats(io, &resume->stats));
    SHOULD(JSON_READ_OPT(io, "death_count", &resume->stats.death_count));
    Stats_UpdateSecrets(&resume->stats);
    return OK;
}

static void M_SetInventoryCount(const OBJECT_ID object_id, const int32_t qty)
{
    Inv_ClearItem(object_id);
    Inv_AddItemNTimes(object_id, qty);
}

static RESULT M_LoadBonusFlag(JSON_READ_IO *const io)
{
    int32_t bonus_flag = false;
    MUST(JSON_READ(io, "bonus_flag", &bonus_flag));
    // saves made before Japanese mode was retired may carry its bit
    Game_SetBonusFlag(bonus_flag & GBF_NGPLUS);
    return OK;
}

static RESULT M_LoadCutscenesPlayed(JSON_READ_IO *const io)
{
    // Introduced in TRX 1.10
    uint64_t cutscenes_played = 0;
    if (JSON_ReadIO_HasKey(io, "cutscenes_played")) {
        MUST(JSON_READ(io, "cutscenes_played", &cutscenes_played));
        CutSeq_SetPlayedMask(cutscenes_played);
    }
    return OK;
}

static RESULT M_LoadWaypoints(JSON_READ_IO *const io)
{
    // Introduced in TRX 1.11
    int32_t waypoint = WAYPOINT_NONE;
    if (JSON_ReadIO_HasKey(io, "waypoint")) {
        MUST(JSON_READ(io, "waypoint", &waypoint));
        Waypoint_Set(waypoint);
    }
    int32_t waypoint_highest = WAYPOINT_NONE;
    if (JSON_ReadIO_HasKey(io, "waypoint_highest")) {
        MUST(JSON_READ(io, "waypoint_highest", &waypoint_highest));
        Waypoint_SetHighest(waypoint_highest);
    }
    return OK;
}

static RESULT M_LoadSwitchSequence(JSON_READ_IO *const io)
{
    // Introduced in TRX 1.13
    SwitchSequence_Reset();
    if (!JSON_ReadIO_HasKey(io, "switch_sequence")) {
        return OK;
    }

    SWITCH_SEQUENCE_STATE state = {};
    MUST(JSON_PUSH(io, "switch_sequence"));
    MUST(JSON_READ_OPT(io, "step", &state.step));
    MUST(JSON_READ_OPT(io, "used_mask", &state.used_mask));
    if (JSON_ReadIO_HasKey(io, "entries")) {
        MUST(JSON_PUSH(io, "entries"));
        const int32_t count = MIN(JSON_ARRAY_LEN(io), SWITCH_SEQUENCE_LENGTH);
        for (int32_t i = 0; i < count; i++) {
            MUST(JSON_READ_A(io, i, &state.entries[i]));
        }
        MUST(JSON_POP(io));
    }
    MUST(JSON_POP(io));

    SwitchSequence_SetState(&state);
    return OK;
}

static RESULT M_ReadMusicFlags(JSON_READ_IO *const io)
{
    // Prefer named music flags when present. Positional flags remain for saves
    // that do not carry names.
    if (JSON_ReadIO_HasKey(io, "track_flags")) {
        MUST(JSON_PUSH(io, "track_flags"));
        MUST(M_ReadMusicTrackFlagsByTrack(io));
        MUST(JSON_POP(io));
    } else {
        MUST(JSON_PUSH(io, "flags"));
        MUST(M_ReadMusicTrackFlags(io));
        MUST(JSON_POP(io));
    }
    return OK;
}

static RESULT M_ReadSpentAIMarkers(JSON_READ_IO *const io)
{
    // Introduced in TRX 1.11
    if (!JSON_ReadIO_HasKey(io, "spent_ai_markers")) {
        return OK;
    }
    MUST(JSON_PUSH(io, "spent_ai_markers"));
    const size_t count = JSON_ARRAY_LEN(io);
    for (size_t i = 0; i < count; i++) {
        int32_t item_num = NO_ITEM;
        MUST(JSON_READ_A(io, i, &item_num));
        Creature_SetAIObjectSpent(Item_Get(item_num));
    }
    MUST(JSON_POP(io));
    return OK;
}

RESULT SG_File_LoadInventory(JSON_READ_IO *const io)
{
    MUST(JSON_PUSH(io, "inventory"));
    const GF_LEVEL *const current_level = Game_GetCurrentLevel();

    Lara_InitialiseInventory(current_level);
    if (JSON_ReadIO_HasKey(io, "items")) {
        MUST(JSON_PUSH(io, "items"));
        const int32_t count = JSON_ARRAY_LEN(io);
        for (int32_t i = 0; i < count; i++) {
            MUST(JSON_PUSH_INDEX(io, i));
            CATALOG_ID object_id = NO_OBJECT;
            int32_t qty = 0;
            if (SHOULD(
                    SaveGame_ReadIdentity(
                        io, "object_id", "object_key", CATALOG_OBJECTS,
                        &object_id),
                    "that pickup is left behind")
                && object_id != NO_CATALOG_ID) {
                MUST(JSON_READ(io, "qty", &qty));
                M_SetInventoryCount(object_id, qty);
                // Introduced in TRX 1.14
                int32_t litres = 0;
                if (JSON_ReadIO_HasKey(io, "litres")) {
                    MUST(JSON_READ(io, "litres", &litres));
                }
                Inv_SetLitres(object_id, litres);
            }
            MUST(JSON_POP(io));
        }
        MUST(JSON_POP(io));
        MUST(JSON_POP(io));
        return OK;
    }

    // Store released-build pickups by name because this save format has no
    // names for catalogue-minted objects.
    // TODO: remove after 1.15.
    for (int32_t i = 0; g_Savegame_InventoryItems[i].key != nullptr; i++) {
        int16_t qty;
        if (Result_Absorb(
                JSON_READ(io, g_Savegame_InventoryItems[i].key, &qty))) {
            M_SetInventoryCount(g_Savegame_InventoryItems[i].object_id, qty);
        }
    }

    MUST(JSON_POP(io));
    return OK;
}

RESULT SG_File_LoadFlipmaps(JSON_READ_IO *const io)
{
    MUST(JSON_PUSH(io, "flipmap"));

    bool status;
    MUST(JSON_READ(io, "status", &status));

    // "groups" introduced in TRX 1.10, when a flip stopped moving every pair
    // in the level at once. A save from before it holds the one status, which
    // is the first group's.
    if (JSON_ReadIO_HasKey(io, "groups")) {
        MUST(JSON_PUSH(io, "groups"));
        const size_t group_count = JSON_ARRAY_LEN(io);
        for (size_t i = 0; i < group_count && i < MAX_FLIP_MAPS; i++) {
            bool group_status = false;
            MUST(JSON_READ_A(io, i, &group_status));
            if (group_status != Room_GetFlipGroupStatus(i)) {
                Room_FlipMap(i);
            }
        }
        MUST(JSON_POP(io));

        // Which group moved last is not in the groups themselves, and that is
        // what the pathing zones and the ambient sound sources read.
        Room_SetFlipStatus(status);
    } else if (status) {
        Room_FlipMap(0);
    }

    int32_t flip_effect;
    int32_t flip_timer;
    MUST(JSON_READ(io, "effect", &flip_effect));
    MUST(JSON_READ(io, "timer", &flip_timer));
    Room_SetFlipEffect(flip_effect);
    Room_SetFlipTimer(flip_timer);

    MUST(JSON_PUSH(io, "table"));
    const size_t count = JSON_ARRAY_LEN(io);
    if (count != MAX_FLIP_MAPS) {
        return JSON_ReadIO_Fail(
            io, "expected %d flipmap elements, got %zu", MAX_FLIP_MAPS, count);
    }
    for (size_t i = 0; i < count; i++) {
        uint32_t flags;
        MUST(JSON_READ_A(io, i, &flags));
        FLIP_SLOT *const slot = Room_GetFlipSlot(i);
        slot->mask = ((flags << 8) & FSF_CODE_BITS) >> TRIGGER_MASK_SHIFT;
        slot->is_one_shot = ((flags << 8) & FSF_ONE_SHOT) != 0;
    }
    MUST(JSON_POP(io));

    MUST(JSON_POP(io));
    return OK;
}

RESULT SG_File_LoadCameras(JSON_READ_IO *const io)
{
    {
        MUST(JSON_PUSH(io, "cameras"));
        const size_t count = JSON_ARRAY_LEN(io);
        if (count != (size_t)Camera_GetFixedObjectCount()) {
            return JSON_ReadIO_Fail(
                io, "expected %d cameras, got %zu",
                Camera_GetFixedObjectCount(), count);
        }
        for (size_t i = 0; i < count; i++) {
            OBJECT_VECTOR *const object = Camera_GetFixedObject(i);
            MUST(JSON_READ_A(io, i, &object->flags));
        }
        MUST(JSON_POP(io));
    }

    if (JSON_ReadIO_HasKey(io, "flyby_sequences")) {
        MUST(JSON_PUSH(io, "flyby_sequences"));
        const size_t count = JSON_ARRAY_LEN(io);
        const int32_t expected_count = Camera_GetSequenceCount();
        if (count != (size_t)expected_count) {
            return JSON_ReadIO_Fail(
                io, "expected %d flyby sequences, got %zu", expected_count,
                count);
        }
        for (size_t i = 0; i < count; i++) {
            FLYBY_SEQUENCE *const sequence = Camera_GetSequence(i);
            MUST(JSON_READ_A(io, i, &sequence->one_shot));
        }
        MUST(JSON_POP(io));
    }

    return OK;
}

RESULT SG_File_LoadLara(JSON_READ_IO *const io)
{
    MUST(JSON_PUSH(io, "lara"));
    MUST(M_ReadLara(io));
    MUST(JSON_POP(io));
    return OK;
}

RESULT SG_File_LoadItems(JSON_READ_IO *const io)
{
    if (JSON_ReadIO_GetVersion(io) < SG_VERSION_22) {
        return M_LoadLegacyItems(io);
    }
    return M_LoadItems(io);
}

RESULT SG_File_LoadEffects(JSON_READ_IO *const io)
{
    if (!g_Config.gameplay.enable_enhanced_saves) {
        return OK;
    }

    // Introduced in TRX 1.4
    if (JSON_ReadIO_HasKey(io, "effects")) {
        MUST(JSON_PUSH(io, "effects"));
    } else {
        MUST(JSON_PUSH(io, "fx"));
    }
    const int32_t count = JSON_ARRAY_LEN(io);
    if (count > MAX_EFFECTS) {
        LOG_WARNING(
            "Malformed save: expected a max of %d effects, got %d. Extra "
            "effects will be ignored.",
            MAX_EFFECTS, count);
    }
    for (int32_t i = 0; i < MIN(count, MAX_EFFECTS); i++) {
        MUST(JSON_PUSH_INDEX(io, i));
        MUST(M_ReadEffect(io));
        MUST(JSON_POP(io));
    }
    MUST(JSON_POP(io));
    return OK;
}

RESULT SG_File_LoadFX(JSON_READ_IO *const io)
{
    if (!JSON_ReadIO_HasKey(io, "vfx")) {
        return OK;
    }
    MUST(JSON_PUSH(io, "vfx"));
    MUST(FX_Load(io));
    MUST(JSON_POP(io));
    return OK;
}

RESULT SG_File_LoadFlares(JSON_READ_IO *const io)
{
    // Saves since SG_VERSION_22 keep flares with the other items.
    if (!JSON_ReadIO_HasKey(io, "flares")) {
        return OK;
    }
    MUST(JSON_PUSH(io, "flares"));
    const int32_t count = JSON_ARRAY_LEN(io);
    for (int32_t i = 0; i < count; i++) {
        MUST(JSON_PUSH_INDEX(io, i));
        MUST(M_ReadFlare(io));
        MUST(JSON_POP(io));
    }
    MUST(JSON_POP(io));
    return OK;
}

RESULT SG_File_LoadMusic(JSON_READ_IO *const io)
{
    MUST(JSON_PUSH(io, "music"));
    MUST(JSON_PUSH(io, "current"));
    MUST(M_ReadMusicTracks(io));
    MUST(JSON_POP(io));
    MUST(M_ReadMusicFlags(io));
    MUST(JSON_POP(io));
    return OK;
}

RESULT SG_File_LoadResumeInfoList(JSON_READ_IO *const io)
{
    MUST(JSON_PUSH(io, "resume_info"));
    const int32_t length = JSON_ARRAY_LEN(io);
    const int32_t expected_length = GF_GetLevelTable(GFLT_MAIN)->count;
    if (length != expected_length) {
        return JSON_ReadIO_Fail(
            io, "expected %d resume info elements, got %d", expected_length,
            length);
    }
    for (int32_t i = 0; i < length; i++) {
        const GF_LEVEL *const level = GF_GetLevel(GFLT_MAIN, i);
        RESUME_INFO *const resume = SG_Resume_GetEntry(level);
        MUST(JSON_PUSH_INDEX(io, i));
        const bool has_prev_level = JSON_ReadIO_HasKey(io, "prev_level");
        MUST(M_ReadResumeInfo(io, resume));
        MUST(JSON_POP(io));

        // TRX 1.0/1.1 did not store prev_level for resume entries. Infer the
        // canonical predecessor so "Play previous levels" can carry loadout.
        if (!has_prev_level && resume->prev_level == -1) {
            const GF_LEVEL *const prev_level = GF_GetLevelBefore(level);
            if (prev_level != nullptr) {
                resume->prev_level = prev_level->num;
            }
        }
    }
    MUST(JSON_POP(io));
    return OK;
}

RESULT SG_File_LoadRules(JSON_READ_IO *const io)
{
    // Introduced in TRX 1.10, only carrying the rules that are off their
    // defaults. Keyed by name over the rules this build has, so a block that
    // names one it dropped, omits one it gained, or is absent entirely still
    // loads. What the save does not carry stays where SG_Resume_ResetAllEntries
    // left it.
    if (!JSON_ReadIO_HasKey(io, "rules")) {
        return OK;
    }
    MUST(JSON_PUSH(io, "rules"));

    const JSON_OBJECT *const rules = JSON_ReadIO_GetCurrentObject(io);
    for (const RULE *rule = Rules_GetMap(); rule->name != nullptr; rule++) {
        if (!JSON_ReadIO_HasKey(io, rule->name)) {
            continue;
        }
        TRX_VALUE value;
        MUST(JSONValue_Read(rules, rule->name, rule->type, nullptr, &value));
        const char *const err =
            Value_WritePtr(rule->type, rule->target, &value);
        if (err != nullptr) {
            LOG_WARNING("%s: %s", rule->name, err);
        }
    }

    MUST(JSON_POP(io));
    return OK;
}

RESULT SG_File_LoadMisc(JSON_READ_IO *const io)
{
    MUST(JSON_PUSH(io, "misc"));

    MUST(M_LoadBonusFlag(io));

    {
        bool allies_hostile = false;
        MUST(JSON_READ(io, "are_monks_angry", &allies_hostile));
        Creature_SetAlliesHostile(allies_hostile);
    }

    {
        int32_t sunset_timer;
        MUST(JSON_READ(io, "sunset_timer", &sunset_timer));
        Output_SetTimeInGame(sunset_timer);
    }

    if (JSON_ReadIO_HasKey(io, "sky_layer_pos")) {
        MUST(JSON_PUSH(io, "sky_layer_pos"));
        const size_t count = JSON_ARRAY_LEN(io);
        for (size_t i = 0; i < count && i < OUTPUT_SKY_LAYER_COUNT; i++) {
            int32_t pos = 0;
            MUST(JSON_READ_A(io, i, &pos));
            Output_Sky_SetLayerPos(i, pos);
        }
        MUST(JSON_POP(io));
    }

    if (JSON_ReadIO_HasKey(io, "train_floor_pos")) {
        int32_t train_floor_pos = 0;
        MUST(JSON_READ(io, "train_floor_pos", &train_floor_pos));
        Output_TrainFloor_SetMapPos(train_floor_pos);
    }

    {
        // Introduced in TRX 1.4
        int32_t rng_control_seed = 0;
        if (JSON_ReadIO_HasKey(io, "rng_control_seed")) {
            MUST(JSON_READ(io, "rng_control_seed", &rng_control_seed));
            Random_SeedControl(rng_control_seed);
        }
    }

    {
        // Introduced in TRX 1.4
        int32_t rng_draw_seed = 0;
        if (JSON_ReadIO_HasKey(io, "rng_draw_seed")) {
            MUST(JSON_READ(io, "rng_draw_seed", &rng_draw_seed));
            Random_SeedDraw(rng_draw_seed);
        }
    }

    MUST(M_LoadCutscenesPlayed(io));

    MUST(M_LoadWaypoints(io));

    MUST(M_LoadSwitchSequence(io));
    MUST(M_ReadSpentAIMarkers(io));

    {
        int32_t hub_entry_start = 0;
        MUST(JSON_READ_OPT(io, "hub_entry_start", &hub_entry_start));
        Hub_SetEntryStartIndex(Game_GetCurrentLevel(), hub_entry_start);
    }

    {
        const GF_LEVEL *const current_level = Game_GetCurrentLevel();
        RESUME_INFO *const resume = SG_Resume_GetEntry(current_level);
        resume->stats.death_count = -1;
        MUST(JSON_READ(io, "death_count", &resume->stats.death_count));
    }

    {
        int32_t weather_type = (int32_t)WEATHER_NONE;
        if (JSON_ReadIO_HasKey(io, "weather_type")) {
            MUST(JSON_READ(io, "weather_type", &weather_type));
            if (weather_type >= (int32_t)WEATHER_NONE
                && weather_type <= (int32_t)WEATHER_SNOW) {
                FX_Weather_SetWeather((WEATHER_TYPE)weather_type);
            } else {
                FX_Weather_SetWeather(WEATHER_NONE);
            }
        }
    }

    {
        Level_ResetSettingOverride(LEVEL_SETTING_FOG_COLOR);
        if (JSON_ReadIO_HasKey(io, "fog_color")) {
            RGB_888 fog_color;
            MUST(JSON_READ(io, "fog_color", &fog_color));
            SHOULD(Level_SetSettingOverride(
                LEVEL_SETTING_FOG_COLOR,
                &(TRX_VALUE) { .type = TVT_RGB_888, .as_rgb = fog_color }));
        }
    }

    MUST(JSON_POP(io));
    return OK;
}

RESULT SG_File_LoadLevelEndMisc(JSON_READ_IO *const io)
{
    MUST(JSON_PUSH(io, "misc"));
    MUST(M_LoadBonusFlag(io));
    MUST(M_LoadCutscenesPlayed(io));
    MUST(M_LoadWaypoints(io));

    int32_t hub_next_level = 0;
    MUST(JSON_READ(io, "hub_next_level", &hub_next_level));
    Hub_SetNextLevelIndex(hub_next_level);

    int32_t hub_lara_start = 0;
    MUST(JSON_READ(io, "hub_lara_start", &hub_lara_start));
    Hub_SetLaraStartIndex(hub_lara_start);

    OBJECT_ID hub_vehicle = NO_OBJECT;
    if (JSON_ReadIO_HasKey(io, "hub_vehicle")) {
        MUST(SaveGame_ReadIdentity(
            io, "hub_vehicle", "hub_vehicle_key", CATALOG_OBJECTS,
            &hub_vehicle));
    }
    Hub_SetVehicle(hub_vehicle);

    MUST(JSON_POP(io));
    return OK;
}

RESULT SG_File_LoadLevelState(
    JSON_READ_IO *const io, const GF_LEVEL *const level)
{
    MUST(SG_File_LoadFlipmaps(io));
    MUST(Room_LoadShatteredStatics(io));
    MUST(SG_File_LoadCameras(io));
    MUST(SG_File_LoadItems(io));

    MUST(JSON_PUSH(io, "music"));
    MUST(M_ReadMusicFlags(io));
    MUSIC_SLOT ambient_track = MX_INACTIVE;
    MUST(JSON_READ_OPT(io, "ambient", &ambient_track));
    if (ambient_track != MX_INACTIVE) {
        Music_PlayBySlot(ambient_track, MPM_LOOP);
    }
    MUST(JSON_POP(io));

    MUST(M_ReadSpentAIMarkers(io));
    MUST(M_LoadSwitchSequence(io));

    // The level's statistics are those Lara left it with. A death since then
    // still counts.
    RESUME_INFO *const resume = SG_Resume_GetEntry(level);
    if (resume != nullptr && JSON_ReadIO_HasKey(io, "stats")) {
        const int32_t death_count = resume->stats.death_count;
        MUST(JSON_PUSH(io, "stats"));
        MUST(M_ReadLevelStats(io, &resume->stats));
        MUST(JSON_POP(io));
        resume->stats.death_count = death_count;
        Stats_UpdateSecrets(&resume->stats);
    }

    MUST(LUA_Store_LoadLevel(io));
    return OK;
}
