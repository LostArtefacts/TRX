#include <trx/config.h>
#include <trx/core/enum_map.h>
#include <trx/core/log.h>
#include <trx/core/memory.h>
#include <trx/debug.h>
#include <trx/game/cutseq.h>
#include <trx/game/game.h>
#include <trx/game/game_flow.h>
#include <trx/game/gun.h>
#include <trx/game/gun/registry.h>
#include <trx/game/hub.h>
#include <trx/game/inventory.h>
#include <trx/game/lara.h>
#include <trx/game/lua/store.h>
#include <trx/game/objects.h>
#include <trx/game/rules.h>
#include <trx/game/savegame.h>
#include <trx/game/waypoint.h>
#include <trx/version.h>

#include <string.h>

// One entry per level of the main table, plus one the demos share.
static RESUME_INFO *m_ResumeInfo = nullptr;

static void M_CopyResumeInfo(
    RESUME_INFO *const target, const RESUME_INFO *const source)
{
    memcpy(target, source, sizeof(RESUME_INFO));
}

// What a level keeps for Lara's return is what the savegame names: her
// weapons and their ammunition, her supplies and her plot items. A key, a
// puzzle piece or a waterskin belongs to the level she found it in, and is
// left behind at its end. Where the inventory.keep_plot_items rule is set, as
// it is in TR4, the whole inventory travels instead, and a reset_hub event is
// what takes those items away.
static void M_PersistInventory(RESUME_INFO *const resume)
{
    const INVENTORY_STATE *const live = Inv_GetState();
    if (g_Rules.inventory.keep_plot_items) {
        resume->inv = *live;
        return;
    }

    resume->inv = (INVENTORY_STATE) {};
    Inv_State_CopyAmmo(&resume->inv, live);
    Inv_State_CopyAttachments(&resume->inv, live);

    for (int32_t i = 0; i < Gun_Registry_GetCount(); i++) {
        const WEAPON_INFO *const info = Gun_Registry_GetByIndex(i);
        if (info->save_resume_has_key == nullptr) {
            continue;
        }
        const OBJECT_ID gun_object = Gun_GetGunObject(info->gun_type);
        Inv_State_SetCount(
            &resume->inv, gun_object, Inv_HasItem(gun_object) ? 1 : 0);
    }
    for (const SAVEGAME_RESUME_ITEM *entry = g_Savegame_ResumeItems;
         entry->key != nullptr; entry++) {
        Inv_State_SetCount(
            &resume->inv, entry->object_id, Inv_GetItemCount(entry->object_id));
    }
    Inv_State_SetCount(
        &resume->inv, O_BINOCULARS_ITEM,
        Inv_HasItem(O_BINOCULARS_ITEM) ? 1 : 0);
}

static size_t M_GetSize(void)
{
    return sizeof(RESUME_INFO)
        * (GF_GetLevelTable(GFLT_MAIN)->count
           + GF_GetLevelTable(GFLT_DEMOS)->count);
}

void SG_Resume_Init(void)
{
    m_ResumeInfo = Memory_Alloc(M_GetSize());
}

void SG_Resume_Shutdown(void)
{
    Memory_FreePointer(&m_ResumeInfo);
}

RESUME_INFO *SG_Resume_Snapshot(void)
{
    RESUME_INFO *const snapshot = Memory_Alloc(M_GetSize());
    memcpy(snapshot, m_ResumeInfo, M_GetSize());
    return snapshot;
}

void SG_Resume_Restore(RESUME_INFO *const snapshot)
{
    memcpy(m_ResumeInfo, snapshot, M_GetSize());
    Memory_Free(snapshot);
}

RESUME_INFO *SG_Resume_GetEntry(const GF_LEVEL *const level)
{
    ASSERT(m_ResumeInfo != nullptr);
    if (level == nullptr) {
        return nullptr;
    }
    if (GF_GetLevelTableType(level->type) == GFLT_MAIN) {
        return &m_ResumeInfo[level->num];
    } else if (level->type == GFL_DEMO) {
        return &m_ResumeInfo[GF_GetLevelTable(GFLT_MAIN)->count];
    } else if (level->type == GFL_CUTSCENE || level->type == GFL_TITLE) {
        return nullptr;
    }
    LOG_WARNING(
        "Warning: unable to get resume info for level %d (type=%s)", level->num,
        ENUM_MAP_TO_STRING(GF_LEVEL_TYPE, level->type));
    return nullptr;
}

void SG_Resume_MirrorCurrentEntry(const GF_LEVEL *const level)
{
    const GF_LEVEL_TABLE *const level_table = GF_GetLevelTable(GFLT_MAIN);
    for (int32_t i = 0; i < level_table->count; i++) {
        if (level_table->levels[i].type == GFL_CURRENT) {
            m_ResumeInfo[i] = m_ResumeInfo[level->num];
        }
    }
}

void SG_Resume_ClearEntries(void)
{
    const GF_LEVEL_TABLE *const level_table = GF_GetLevelTable(GFLT_MAIN);
    for (int32_t i = 0; i < level_table->count; i++) {
        const GF_LEVEL *const level = &level_table->levels[i];
        SG_Resume_ResetEntry(level);
        SG_Resume_ApplyRulesToEntry(level);
        RESUME_INFO *const current = SG_Resume_GetEntry(level);
        current->level_completed = false;
        current->flags.available = false;
    }

    if (GF_GetGymLevel() != nullptr) {
        SG_Resume_GetEntry(GF_GetGymLevel())->flags.available = true;
    }
    if (GF_GetFirstLevel() != nullptr) {
        SG_Resume_GetEntry(GF_GetFirstLevel())->flags.available = true;
    }
}

void SG_Resume_ResetAllEntries(void)
{
    SG_Resume_ClearEntries();

    // Lara's wetness survives level transitions; a fresh playthrough starts
    // dry.
    LARA_INFO *const lara = Lara_GetLaraInfo();
    memset(lara->wet, 0, sizeof(lara->wet));

    // The beetle's uses last as long as the playthrough too.
    lara->beetle_uses = LARA_BEETLE_USES;

    // The rules last as long as the playthrough too; a load restores the saved
    // ones over these once the file is read.
    Rules_Reset();

    // Which cutscenes have run lasts as long as the playthrough as well, so a
    // fresh one sees all of them again.
    CutSeq_SetPlayedMask(0);

    // And so does how far Lara has got along a level's own progression.
    Waypoint_Reset();

    // The game store spans a playthrough, so a fresh one starts empty.
    LUA_Store_ClearGame();

    // So does what the levels Lara has left remember.
    Hub_Reset();
}

void SG_Resume_ResetEntry(const GF_LEVEL *const level)
{
    RESUME_INFO *const current = SG_Resume_GetEntry(level);
    *current = (RESUME_INFO) { .prev_level = -1, .level_completed = false };
}

void SG_Resume_CarryEntry(
    const GF_LEVEL *const src_level, const GF_LEVEL *const dst_level)
{
    LOG_INFO(
        "Copying resume info from level #%d to level #%d", src_level->num,
        dst_level->num);
    RESUME_INFO *const src_resume = SG_Resume_GetEntry(src_level);
    RESUME_INFO *const dst_resume = SG_Resume_GetEntry(dst_level);
    if (src_resume != nullptr && dst_resume != nullptr) {
        const bool dst_level_completed = dst_resume->level_completed;
        M_CopyResumeInfo(dst_resume, src_resume);
        dst_resume->level_completed = dst_level_completed;
        dst_resume->prev_level = src_level->num;
    }
}

void SG_Resume_StoreGameToEntry(const GF_LEVEL *const level)
{
    RESUME_INFO *const resume = SG_Resume_GetEntry(level);
    if (resume == nullptr) {
        return;
    }

    resume->flags.available = true;

    LARA_INFO *const lara = Lara_GetLaraInfo();
    const ITEM *const lara_item = Lara_GetItem();

    if (lara_item != nullptr) {
        resume->lara_hitpoints = lara_item->hit_points;
    }
    resume->burning = g_TRVersion >= 4 && lara->burn;
    resume->flare_age = g_TRVersion >= 4 && Gun_IsFlareType(lara->gun_type)
            && Gun_Flare_IsMeshActive() && !Gun_Flare_HasExpired()
        ? lara->flare.age
        : 0;
    M_PersistInventory(resume);

    resume->equipped_gun_type = lara->last_gun_type;
    resume->holsters_gun_type = lara->holsters_gun_type;
    resume->back_gun_type = lara->back_gun_type;
    if (resume->back_gun_type == LGT_UNARMED
        && Gun_IsRifleType(resume->equipped_gun_type)
        && Inv_HasItem(Gun_GetGunObject(resume->equipped_gun_type))) {
        // If a rifle is currently drawn, Lara's back mesh is temporarily
        // unarmed. Preserve the preferred rifle for next-level mesh restore.
        resume->back_gun_type = resume->equipped_gun_type;
    }
    if (lara->gun_status == LGS_READY) {
        resume->gun_status = LGS_READY;
    } else {
        resume->gun_status = LGS_ARMLESS;
    }
}

void SG_Resume_CarryGameToEntry(
    const GF_LEVEL *const src_level, const GF_LEVEL *const dst_level)
{
    const RESUME_INFO *const src = SG_Resume_GetEntry(src_level);
    RESUME_INFO *const dst = SG_Resume_GetEntry(dst_level);
    if (src == nullptr || dst == nullptr) {
        return;
    }

    dst->flags.available = true;
    dst->lara_hitpoints = src->lara_hitpoints;
    dst->burning = src->burning;
    dst->flare_age = src->flare_age;
    dst->inv = src->inv;
    dst->equipped_gun_type = src->equipped_gun_type;
    dst->holsters_gun_type = src->holsters_gun_type;
    dst->back_gun_type = src->back_gun_type;
    dst->gun_status = src->gun_status;
}

void SG_Resume_ApplyRulesToEntry(const GF_LEVEL *const level)
{
    RESUME_INFO *const resume = SG_Resume_GetEntry(level);
    if (resume == nullptr) {
        return;
    }

    if (level->type == GFL_DEMO) {
        resume->flags.available = true;
        resume->lara_hitpoints = LARA_MAX_HITPOINTS;

        // A demo starts with the default weapon and nothing else.
        const LARA_GUN_TYPE default_gun = Gun_GetDefaultType();
        resume->inv = (INVENTORY_STATE) {};
        Inv_State_SetCount(&resume->inv, Gun_GetGunObject(default_gun), 1);
        Inv_State_SetAmmo(
            &resume->inv, default_gun, Gun_GetInitialRounds(default_gun));

        resume->equipped_gun_type = default_gun;
        resume->holsters_gun_type = default_gun;
        resume->back_gun_type = LGT_UNARMED;
        resume->gun_status = LGS_ARMLESS;
    }

    if (!g_Config.gameplay.disable_healing_between_levels
        || level == GF_GetGymLevel() || level == GF_GetFirstLevel()) {
        resume->lara_hitpoints = g_Config.gameplay.start_lara_hitpoints;
    }

    if (level == GF_GetGymLevel()) {
        resume->flags.available = true;
        resume->flags.costume = g_TRVersion == 1;

        // The gym is a house tour: she arrives with nothing.
        resume->inv = (INVENTORY_STATE) {};

        resume->equipped_gun_type = LGT_UNARMED;
        resume->holsters_gun_type = LGT_UNARMED;
        resume->back_gun_type = LGT_UNARMED;
        resume->gun_status = LGS_ARMLESS;
    }

    if (level == GF_GetFirstLevel()) {
        resume->flags.available = true;
        resume->flags.costume = false;

        // She starts the game with the default weapon and nothing else.
        const LARA_GUN_TYPE default_gun = Gun_GetDefaultType();
        resume->inv = (INVENTORY_STATE) {};
        Inv_State_SetCount(&resume->inv, Gun_GetGunObject(default_gun), 1);
        Inv_State_SetAmmo(
            &resume->inv, default_gun, Gun_GetInitialRounds(default_gun));

        resume->equipped_gun_type = default_gun;
        resume->holsters_gun_type = default_gun;
        resume->back_gun_type = LGT_UNARMED;
        resume->gun_status = LGS_ARMLESS;
    }

    if (Game_IsBonusFlagSet(GBF_NGPLUS) && level != GF_GetGymLevel()) {
        // A bonus game hands her every weapon that says it is given, loaded.
        for (int32_t i = 0; i < Gun_Registry_GetCount(); i++) {
            const WEAPON_INFO *const weapon = Gun_Registry_GetByIndex(i);
            const LARA_GUN_TYPE gun_type = weapon->gun_type;
            const OBJECT_ID gun_object = Gun_GetGunObject(gun_type);
            if (gun_object == NO_OBJECT || !weapon->is_available
                || !weapon->given_in_ngplus || weapon->is_held_item) {
                continue;
            }
            Inv_State_SetCount(&resume->inv, gun_object, 1);
            Inv_State_FillAmmo(
                &resume->inv, gun_type,
                Gun_GetDefaultType() == gun_type
                    ? Gun_GetInitialRounds(gun_type)
                    : 10000);
        }
        if (g_TRVersion > 1) {
            Inv_State_SetCount(&resume->inv, O_FLARE_ITEM, MAX_QTY);
        }

        const bool should_force_ngplus_gun_setup =
            !g_Config.gameplay.remember_gun_status || resume->prev_level == -1;
        if (should_force_ngplus_gun_setup) {
            switch (g_TRVersion) {
            case 1:
                resume->equipped_gun_type = LGT_UZIS;
                resume->back_gun_type = LGT_SHOTGUN;
                resume->holsters_gun_type = LGT_UZIS;
                break;
            case 2:
                resume->equipped_gun_type = LGT_GRENADE;
                resume->back_gun_type = LGT_GRENADE;
                resume->holsters_gun_type = LGT_PISTOLS;
                break;
            case 3:
            default:
                resume->equipped_gun_type = LGT_ROCKET;
                resume->back_gun_type = LGT_ROCKET;
                resume->holsters_gun_type = LGT_PISTOLS;
                break;
            }
        }
    }

    resume->stats.secret_flags = 0;
}

int32_t SG_Resume_CountCompletedLevels(void)
{
    int32_t count = 0;
    const GF_LEVEL_TABLE *const level_table = GF_GetLevelTable(GFLT_MAIN);
    for (int32_t i = 0; i < level_table->count; i++) {
        const GF_LEVEL *const level = &level_table->levels[i];
        const RESUME_INFO *const current = SG_Resume_GetEntry(level);
        if (current != nullptr && current->level_completed) {
            count++;
        }
    }
    return count;
}
