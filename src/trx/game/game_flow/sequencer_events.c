#include <trx/game/game_flow/sequencer_events.h>

#include <trx/config.h>
#include <trx/core/log.h>
#include <trx/core/memory.h>
#include <trx/debug.h>
#include <trx/game/const.h>
#include <trx/game/fmv.h>
#include <trx/game/game.h>
#include <trx/game/game_flow/common.h>
#include <trx/game/game_flow/sequencer.h>
#include <trx/game/game_flow/util.h>
#include <trx/game/game_flow/vars.h>
#include <trx/game/gun.h>
#include <trx/game/hub.h>
#include <trx/game/lara.h>
#include <trx/game/locale/common.h>
#include <trx/game/lua.h>
#include <trx/game/lua/hooks.h>
#include <trx/game/music.h>
#include <trx/game/output.h>
#include <trx/game/paths.h>
#include <trx/game/phase.h>
#include <trx/game/phase/phase_loading_camera.h>
#include <trx/game/rooms.h>
#include <trx/game/savegame.h>
#include <trx/game/stats.h>
#include <trx/game/waypoint.h>
#include <trx/version.h>

#define M_GF_HANDLER(name)                                                     \
    static RESULT name(                                                        \
        const GF_LEVEL *const level, const GF_SEQUENCE *const sequence,        \
        const int32_t event_idx, const GF_SEQUENCE_CONTEXT seq_ctx,            \
        void *const seq_ctx_arg, GF_COMMAND *const out_cmd)

// clang-format off
#define X_EVENT_HANDLER_LIST \
    X(GFS_EXIT_TO_TITLE,     M_HandleExitToTitle)                              \
    X(GFS_LEVEL_COMPLETE,    M_HandleLevelComplete)                            \
    X(GFS_LOOP_GAME,         M_HandlePlayLevel)                                \
    X(GFS_PLAY_CUTSCENE,     M_HandlePlayCutscene)                             \
    X(GFS_PLAY_FMV,          M_HandlePlayFMV)                                  \
    X(GFS_PLAY_MUSIC,        M_HandlePlayMusic)                                \
    X(GFS_ADD_ITEM,          M_HandleInventoryModifier)                        \
    X(GFS_REMOVE_WEAPONS,    M_HandleInventoryModifier)                        \
    X(GFS_REMOVE_AMMO,       M_HandleInventoryModifier)                        \
    X(GFS_REMOVE_MEDIPACKS,  M_HandleInventoryModifier)                        \
    X(GFS_REMOVE_SCIONS,     M_HandleInventoryModifier)                        \
    X(GFS_ADD_SECRET_REWARD, M_HandleInventoryModifier)                        \
    X(GFS_REMOVE_FLARES,     M_HandleInventoryModifier)                        \
    X(GFS_REMOVE_BINOCULARS, M_HandleInventoryModifier)                        \
    X(GFS_REMOVE_ITEM,       M_HandleInventoryModifier)                        \
    X(GFS_RESET_HUB,         M_HandleInventoryModifier)                        \
    X(GFS_LOADING_SCREEN,    M_HandlePicture)                                  \
    X(GFS_LOADING_CAMERA,    M_HandleLoadingCamera)                            \
    X(GFS_DISPLAY_PICTURE,   M_HandlePicture)                                  \
    X(GFS_LEVEL_STATS,       M_HandleLevelStats)                               \
    X(GFS_TOTAL_STATS,       M_HandleTotalStats)                               \
    X(GFS_GLOBE_SELECT,      M_HandleGlobeSelect)                              \
    X(GFS_SET_START_ANIM,    M_HandleSetStartAnim)                             \
    X(GFS_ENABLE_SUNSET,     M_HandleEnableSunset)                             \
    X(GFS_SETUP_HORIZON,     M_HandleSetupHorizon)                             \
    X(GFS_SETUP_UV_ROTATE,   M_HandleSetupUVRotate)                            \
    X(GFS_ENABLE_LIGHTNING,  M_HandleEnableLightning)                          \
    X(GFS_SETUP_LENS_FLARE,  M_HandleSetupLensFlare)                          \
    X(GFS_SETUP_MIRROR,      M_HandleSetupMirror)                             \
    X(GFS_DISABLE_FLOOR,     M_HandleDisableFloor)
// clang-format on

#define X(id, name) M_GF_HANDLER(name);
X_EVENT_HANDLER_LIST
#undef X

static const GF_LOADING_CAMERA_DATA *m_PendingLoadingCamera = nullptr;
static bool m_IsLevelEnding = false;
static bool m_IsResumingLevelEnd = false;

static GF_SEQUENCE_EVENT_HANDLER m_EventHandlers[GFS_NUMBER_OF] = {
#define X(id, name) [id] = name,
    X_EVENT_HANDLER_LIST
#undef X
    // clang-format on
};

static void M_FinishLevelBasic(void)
{
    const GF_LEVEL *const current_level = Game_GetCurrentLevel();

    if (current_level == GF_GetLastLevel()) {
        CONFIG_SET(g_Config.profile.new_game_plus_unlock, true);
        Config_Update();
    }

    RESUME_INFO *const resume = SG_Resume_GetEntry(current_level);
    if (resume != nullptr) {
        resume->flags.available = true;
        resume->level_completed = true;
    }
}

// Hands what Lara carries on to the next level. A level resumed from a save
// made as it ended was never played, and hands on what the save kept.
static void M_StoreGameToNextLevel(
    const GF_LEVEL *const current_level, const GF_LEVEL *const next_level)
{
    if (m_IsResumingLevelEnd) {
        SG_Resume_CarryGameToEntry(current_level, next_level);
    } else {
        SG_Resume_StoreGameToEntry(next_level);
    }
}

// Returns whether an FMV plays between the given event and the start of play.
// A loading picture cannot hand over to the level across an FMV.
static bool M_IsBeforeFMV(
    const GF_SEQUENCE *const sequence, const int32_t event_idx)
{
    for (int32_t i = event_idx + 1; i < sequence->length; i++) {
        const GF_SEQUENCE_EVENT_TYPE type = sequence->events[i].type;
        if (type == GFS_LOOP_GAME) {
            return false;
        } else if (type == GFS_PLAY_FMV) {
            return true;
        }
    }
    return false;
}

// Returns the level whose reset_hub events apply as Lara leaves the given one.
// A level that is never played, such as the second Sacred Lake in TR4, only
// passes her on, so the events of the level before it apply.
static const GF_LEVEL *M_GetHubOrigin(const GF_LEVEL *const level)
{
    if (GF_IsLevelPlayed(level)) {
        return level;
    }
    const RESUME_INFO *const resume = SG_Resume_GetEntry(level);
    if (resume == nullptr || resume->prev_level < 0) {
        return level;
    }
    const GF_LEVEL *const prev_level =
        GF_GetLevel(GFLT_MAIN, resume->prev_level);
    return prev_level != nullptr ? prev_level : level;
}

static const GF_LEVEL *M_GetCanonicalNextLevel(const GF_LEVEL *const level)
{
    // Canonical order is still used for regular level flow; resume inheritance
    // is non-linear and tracked via RESUME_INFO.prev_level.
    return GF_GetLevelAfter(level);
}

M_GF_HANDLER(M_HandleExitToTitle)
{
    *out_cmd = (GF_COMMAND) { .action = GF_EXIT_TO_TITLE };
    return OK;
}

M_GF_HANDLER(M_HandleLevelComplete)
{
    if (seq_ctx != GFSC_NORMAL) {
        *out_cmd = (GF_COMMAND) { .action = GF_NOOP };
        return OK;
    }
    M_FinishLevelBasic();
    const GF_LEVEL *const current_level = Game_GetCurrentLevel();
    const GF_LEVEL *const next_hub_level = Hub_GetNextLevel();
    const GF_LEVEL *const next_level = next_hub_level != nullptr
        ? next_hub_level
        : M_GetCanonicalNextLevel(current_level);

    if (next_level == nullptr) {
        *out_cmd = (GF_COMMAND) { .action = GF_NOOP };
        return OK;
    }
    M_StoreGameToNextLevel(current_level, next_level);
    GF_ApplyHubReset(current_level, next_level);
    RESUME_INFO *const next_resume = SG_Resume_GetEntry(next_level);
    if (next_resume != nullptr) {
        next_resume->prev_level = current_level->num;
    }
    if (next_level->type == GFL_BONUS) {
        const bool unlocked = Stats_CheckAllSecretsCollected();
        if (!LUA_Hooks_CallBool(
                LUA_HOOK_BONUS_CHECK, 0, unlocked, LUA_ARG_LEVEL(next_level),
                LUA_ARG_BOOL(unlocked))) {
            *out_cmd = (GF_COMMAND) { .action = GF_EXIT_TO_TITLE };
            return OK;
        }
    }
    *out_cmd = (GF_COMMAND) {
        .action = GF_START_GAME,
        .param = next_level->num,
    };
    return OK;
}

M_GF_HANDLER(M_HandlePlayLevel)
{
    GF_COMMAND gf_cmd = { .action = GF_NOOP };

    if (seq_ctx == GFSC_STORY) {
        const int32_t savegame_level_num = (int32_t)(intptr_t)seq_ctx_arg;
        if (savegame_level_num == level->num) {
            *out_cmd = (GF_COMMAND) { .action = GF_EXIT_TO_TITLE };
            return OK;
        } else {
            *out_cmd = (GF_COMMAND) { .action = GF_NOOP };
            return OK;
        }
    }

    // Before the state of a remembered level goes back, so that its ambient
    // track plays on.
    if (level->music_track != MX_INACTIVE) {
        Music_Stop();
    }

    if (seq_ctx != GFSC_SAVED
        && (level->type == GFL_NORMAL || level->type == GFL_BONUS)) {
        SHOULD(Hub_RestoreLevel(level));
    }

    if (Lara_GetItem() != nullptr) {
        Lara_Initialise(level);
    }

    // post load
    switch (seq_ctx) {
    case GFSC_SAVED: {
        const SAVEGAME_SLOT_REF slot = SG_Manager_GetBoundSlot();
        if (!SHOULD(Savegame_Load(slot))) {
            Game_SetCurrentLevel(nullptr);
            GF_SetCurrentLevel(nullptr);
            *out_cmd = (GF_COMMAND) { .action = GF_EXIT_TO_TITLE };
            return OK;
        }
        break;
    }

    default:
        if (level->type == GFL_NORMAL || level->type == GFL_BONUS) {
            Savegame_SetInitialVersion(SG_CURRENT_VERSION);
            GF_InventoryModifier_Scan(Game_GetCurrentLevel());
            GF_InventoryModifier_Apply(Game_GetCurrentLevel(), GF_INV_REGULAR);
            const RESUME_INFO *const resume = SG_Resume_GetEntry(level);
            if (resume != nullptr && resume->burning) {
                Lara_CatchFire();
            }
            if (resume != nullptr && resume->flare_age > 0) {
                Gun_Flare_Hold(resume->flare_age);
            }
        }
        if (Lara_GetItem() != nullptr) {
            Gun_EnsureReady();
        }
        break;
    }
    GF_DisableObjectsIfNeeded();

    ASSERT(GF_GetCurrentLevel() == level);
    if (level->type == GFL_DEMO) {
        gf_cmd = GF_RunDemo(level->num);
    } else if (level->type == GFL_CUTSCENE) {
        gf_cmd = GF_RunCutscene(level->num, (bool)(intptr_t)seq_ctx_arg);
    } else {
        if (seq_ctx != GFSC_SAVED && level != GF_GetFirstLevel()) {
            Lara_RevertToDefaultGunIfNeeded();
        }
        gf_cmd = GF_RunGame(level, seq_ctx);
    }
    if (gf_cmd.action == GF_LEVEL_COMPLETE) {
        gf_cmd.action = GF_NOOP;
    }
    *out_cmd = gf_cmd;
    return OK;
}

M_GF_HANDLER(M_HandlePlayCutscene)
{
    GF_COMMAND gf_cmd = { .action = GF_NOOP };
    const GF_SEQUENCE_EVENT *const event = &sequence->events[event_idx];
    const GF_SEQUENCE_EVENT *const prev_event =
        event_idx > 0 ? &sequence->events[event_idx - 1] : nullptr;
    const int16_t cutscene_num = (int16_t)(intptr_t)event->data;
    const bool cross_fade_in =
        prev_event != nullptr && prev_event->type == GFS_LOOP_GAME;
    if (seq_ctx != GFSC_SAVED && g_Config.gameplay.enable_cutscenes) {
        MUST(GF_DoCutsceneSequence(cutscene_num, cross_fade_in, &gf_cmd));
        if (gf_cmd.action == GF_LEVEL_COMPLETE) {
            gf_cmd.action = GF_NOOP;
        }
    }
    *out_cmd = gf_cmd;
    return OK;
}

M_GF_HANDLER(M_HandlePlayFMV)
{
    GF_COMMAND gf_cmd = { .action = GF_NOOP };
    const GF_SEQUENCE_EVENT *const event = &sequence->events[event_idx];
    const int16_t fmv_id = (int16_t)(intptr_t)event->data;
    if (seq_ctx == GFSC_SAVED) {
        *out_cmd = gf_cmd;
        return OK;
    }
    if (fmv_id < 0 || fmv_id >= g_GameFlow.fmv_count) {
        LOG_ERROR("Invalid FMV number: %d", fmv_id);
        *out_cmd = gf_cmd;
        return OK;
    }
    const GF_FMV *const fmv = &g_GameFlow.fmvs[fmv_id];
    if (fmv->is_intro && g_Config.gameplay.intro_fmv_mode == INTRO_FMV_LAUNCH) {
        *out_cmd = gf_cmd;
        return OK;
    }
    if (fmv->is_legal && !g_Config.gameplay.enable_legal) {
        *out_cmd = gf_cmd;
        return OK;
    }
    if (fmv->is_credit && !g_Config.gameplay.enable_credits) {
        *out_cmd = gf_cmd;
        return OK;
    }
    char *path = Locale_ResolvePath(
        LOCALE_ROLE_AUDIO, GAME_DYNAMIC_PATH_FMV_FILE, &fmv->localized_path);
    SHOULD(FMV_Play(path));
    Memory_FreePointer(&path);
    *out_cmd = gf_cmd;
    return OK;
}

M_GF_HANDLER(M_HandlePlayMusic)
{
    if (seq_ctx != GFSC_STORY) {
        const GF_SEQUENCE_EVENT *const event = &sequence->events[event_idx];
        Music_SetVolume(g_Config.audio.music_volume);
        Music_PlayBySlot((int32_t)(intptr_t)event->data, MPM_ONCE);
    }
    *out_cmd = (GF_COMMAND) { .action = GF_NOOP };
    return OK;
}

M_GF_HANDLER(M_HandlePicture)
{
    GF_COMMAND gf_cmd = { .action = GF_NOOP };
    const GF_SEQUENCE_EVENT *const event = &sequence->events[event_idx];
    const GF_SEQUENCE_EVENT *const prev_event =
        event_idx > 0 ? &sequence->events[event_idx - 1] : nullptr;
    const bool is_after_fmv =
        prev_event != nullptr && prev_event->type == GFS_PLAY_FMV;
    if (event->type == GFS_LOADING_SCREEN) {
        if (g_Config.gameplay.loading_screens == LOADING_SCREENS_DISABLED) {
            *out_cmd = gf_cmd;
            return OK;
        } else if (seq_ctx == GFSC_STORY) {
            *out_cmd = gf_cmd;
            return OK;
        } else if (
            g_Config.gameplay.loading_screens == LOADING_SCREENS_NEW_GAMES
            && seq_ctx != GFSC_NORMAL && seq_ctx != GFSC_SELECT) {
            *out_cmd = gf_cmd;
            return OK;
        }
        Music_Stop();
    } else if (seq_ctx == GFSC_SAVED) {
        *out_cmd = gf_cmd;
        return OK;
    }

    GF_DISPLAY_PICTURE_DATA *data = event->data;
    if (data->path == nullptr && event->type == GFS_LOADING_SCREEN) {
        *out_cmd = gf_cmd;
        return OK;
    }
    if (data->is_legal && !g_Config.gameplay.enable_legal) {
        *out_cmd = gf_cmd;
        return OK;
    }
    if (data->is_credit && !g_Config.gameplay.enable_credits) {
        *out_cmd = gf_cmd;
        return OK;
    }

    PHASE *const phase = Phase_Picture_Create((PHASE_PICTURE_ARGS) {
        .file_name = data->path,
        .display_time = data->display_time,
        .fade_in_time = data->fade_in_time,
        .fade_out_time = data->fade_out_time,
        .loading_pic = event->type == GFS_LOADING_SCREEN
            && !M_IsBeforeFMV(sequence, event_idx),
        .is_legal = data->is_legal,
        .block_cross_fade_in = is_after_fmv,
    });
    gf_cmd = PhaseExecutor_Run(phase);
    Phase_Picture_Destroy(phase);
    *out_cmd = gf_cmd;
    return OK;
}

static bool M_AreLoadingScreensWanted(const GF_SEQUENCE_CONTEXT seq_ctx)
{
    if (g_Config.gameplay.loading_screens == LOADING_SCREENS_DISABLED
        || seq_ctx == GFSC_STORY) {
        return false;
    }
    return g_Config.gameplay.loading_screens != LOADING_SCREENS_NEW_GAMES
        || seq_ctx == GFSC_NORMAL || seq_ctx == GFSC_SELECT;
}

static void M_ShowLoadingCamera(const GF_LOADING_CAMERA_DATA *const data)
{
    const GF_COMMAND stashed_cmd = GF_GetOverrideCommand();
    const bool stashed_immediate = GF_IsOverrideImmediate();
    GF_OverrideCommand((GF_COMMAND) { .action = GF_NOOP }, true);

    // Pauses rather than stops the music, because a saved game has already
    // restored its music by the time the camera shows.
    Music_Pause();
    PHASE *const phase =
        Phase_LoadingCamera_Create((PHASE_LOADING_CAMERA_ARGS) {
            .source = data->source,
            .target = data->target,
            .room_num = data->room_num,
            .display_time = data->display_time,
            .fade_in_time = data->fade_in_time,
            .fade_out_time = data->fade_out_time,
        });
    const GF_COMMAND gf_cmd = PhaseExecutor_Run(phase);
    Phase_LoadingCamera_Destroy(phase);
    Music_Unpause();

    // A command raised during the camera, such as a console command, is about
    // what the player just did and wins over the stashed one. The executor
    // consumes the override when it returns one, so it is reposted here.
    if (gf_cmd.action != GF_NOOP) {
        GF_OverrideCommand(gf_cmd, true);
    } else if (GF_GetOverrideCommand().action == GF_NOOP) {
        GF_OverrideCommand(stashed_cmd, stashed_immediate);
    }
}

static void M_SetupSkyLayer(const GF_SETUP_HORIZON_DATA *const data)
{
    Output_Sky_SetLayer(data->layer, data->color, data->speed);
    Output_Sky_SetColorAdd(data->color_add);
    Output_Sky_SetFogGradient(data->fog_gradient);
}

M_GF_HANDLER(M_HandleLoadingCamera)
{
    *out_cmd = (GF_COMMAND) { .action = GF_NOOP };
    m_PendingLoadingCamera = nullptr;
    if (level == GF_GetTitleLevel() || !M_AreLoadingScreensWanted(seq_ctx)) {
        return OK;
    }
    m_PendingLoadingCamera =
        (const GF_LOADING_CAMERA_DATA *)sequence->events[event_idx].data;
    return OK;
}

static bool M_LeadsToLevel(
    const GF_SEQUENCE *const sequence, const int32_t event_idx)
{
    for (int32_t i = event_idx + 1; i < sequence->length; i++) {
        const GF_SEQUENCE_EVENT_TYPE type = sequence->events[i].type;
        if (type == GFS_LEVEL_COMPLETE || type == GFS_GLOBE_SELECT) {
            return true;
        }
    }
    return false;
}

void GF_ShowPendingLoadingCamera(void)
{
    const GF_LOADING_CAMERA_DATA *const data = m_PendingLoadingCamera;
    m_PendingLoadingCamera = nullptr;
    if (data != nullptr) {
        M_ShowLoadingCamera(data);
    }
}

void GF_SetupTitleSequences(const GF_LEVEL *const level)
{
    const GF_SEQUENCE *const sequence = &level->sequence;
    for (int32_t i = 0; i < sequence->length; i++) {
        const GF_SEQUENCE_EVENT *const event = &sequence->events[i];
        if (event->type == GFS_SETUP_HORIZON) {
            const GF_SETUP_HORIZON_DATA *const data = event->data;
            M_SetupSkyLayer(data);
        }
    }
}

void GF_ShowTitleLoadingCamera(const GF_LEVEL *const level)
{
    if (!M_AreLoadingScreensWanted(GFSC_NORMAL)) {
        return;
    }
    const GF_SEQUENCE *const sequence = &level->sequence;
    for (int32_t i = 0; i < sequence->length; i++) {
        if (sequence->events[i].type == GFS_LOADING_CAMERA) {
            M_ShowLoadingCamera(
                (const GF_LOADING_CAMERA_DATA *)sequence->events[i].data);
            return;
        }
    }
}

M_GF_HANDLER(M_HandleInventoryModifier)
{
    // handled in the GF_InventoryModifier functions
    *out_cmd = (GF_COMMAND) { .action = GF_NOOP };
    return OK;
}

M_GF_HANDLER(M_HandleLevelStats)
{
    GF_COMMAND gf_cmd = { .action = GF_NOOP };
    if (seq_ctx != GFSC_NORMAL) {
        *out_cmd = gf_cmd;
        return OK;
    }

    const bool offers_save = M_LeadsToLevel(sequence, event_idx)
        && LUA_Hooks_CallBool(LUA_HOOK_SAVE_OFFER, 0, false,
                              LUA_ARG_LEVEL(level));
    // Shows the hub totals when the move to the next level resets the hub,
    // by the same test as GF_ApplyHubReset.
    const GF_LEVEL *const peeked_level = Hub_PeekNextLevel();
    const GF_LEVEL *const next_level = peeked_level != nullptr
        ? peeked_level
        : M_GetCanonicalNextLevel(Game_GetCurrentLevel());
    m_IsLevelEnding = true;
    PHASE *const phase = Phase_Stats_Create((PHASE_STATS_ARGS) {
        .level_num = -1,
        .show_final_stats = false,
        .resets_hub =
            GF_IsHubReset(M_GetHubOrigin(Game_GetCurrentLevel()), next_level),
        .use_bare_style = g_Config.ui.stats.style == STATS_STYLE_BARE,
        .offers_save = offers_save,
    });
    gf_cmd = PhaseExecutor_Run(phase);
    Phase_Stats_Destroy(phase);
    m_IsLevelEnding = false;
    *out_cmd = gf_cmd;
    return OK;
}

M_GF_HANDLER(M_HandleTotalStats)
{
    GF_COMMAND gf_cmd = { .action = GF_EXIT_TO_TITLE };
    if (seq_ctx != GFSC_NORMAL) {
        *out_cmd = gf_cmd;
        return OK;
    }
    if (!g_Config.gameplay.enable_total_stats) {
        *out_cmd = gf_cmd;
        return OK;
    }
    const GF_SEQUENCE_EVENT *const event = &sequence->events[event_idx];
    PHASE *const phase = Phase_Stats_Create((PHASE_STATS_ARGS) {
        .background_path = event->data,
        .show_final_stats = true,
        .use_bare_style = false,
        .level_num = -1,
    });
    gf_cmd = PhaseExecutor_Run(phase);
    Phase_Stats_Destroy(phase);
    *out_cmd = gf_cmd;
    return OK;
}

M_GF_HANDLER(M_HandleGlobeSelect)
{
    if (seq_ctx != GFSC_NORMAL) {
        *out_cmd = (GF_COMMAND) { .action = GF_NOOP };
        return OK;
    }
    M_FinishLevelBasic();
    const GF_SEQUENCE_EVENT *const event = &sequence->events[event_idx];
    const GF_GLOBE_SELECT_DATA *const data = event->data;
    const GF_COMMAND gf_cmd =
        GF_RunGlobeSelect(data != nullptr ? data->image_path : nullptr);
    if (gf_cmd.action == GF_START_GAME) {
        const GF_LEVEL *const current_level = Game_GetCurrentLevel();
        const GF_LEVEL *const next_level = GF_GetLevel(GFLT_MAIN, gf_cmd.param);
        if (next_level != nullptr) {
            M_StoreGameToNextLevel(current_level, next_level);
            RESUME_INFO *const next_resume = SG_Resume_GetEntry(next_level);
            if (next_resume != nullptr) {
                next_resume->prev_level =
                    current_level != nullptr ? current_level->num : -1;
            }
        }
    }
    *out_cmd = gf_cmd;
    return OK;
}

M_GF_HANDLER(M_HandleSetStartAnim)
{
    GF_COMMAND gf_cmd = { .action = GF_NOOP };
    const GF_SEQUENCE_EVENT *const event = &sequence->events[event_idx];
    if (seq_ctx != GFSC_STORY) {
        Lara_SetStartAnimState((LARA_EXTRA_STATE)(intptr_t)event->data);
    }
    *out_cmd = gf_cmd;
    return OK;
}

M_GF_HANDLER(M_HandleEnableSunset)
{
    GF_COMMAND gf_cmd = { .action = GF_NOOP };
    if (seq_ctx != GFSC_STORY) {
        Output_SetSunsetEnabled(true);
    }
    *out_cmd = gf_cmd;
    return OK;
}

M_GF_HANDLER(M_HandleSetupHorizon)
{
    if (seq_ctx != GFSC_STORY) {
        const GF_SEQUENCE_EVENT *const event = &sequence->events[event_idx];
        const GF_SETUP_HORIZON_DATA *const data = event->data;
        M_SetupSkyLayer(data);
    }
    *out_cmd = (GF_COMMAND) { .action = GF_NOOP };
    return OK;
}

M_GF_HANDLER(M_HandleSetupUVRotate)
{
    if (seq_ctx != GFSC_STORY) {
        const GF_SEQUENCE_EVENT *const event = &sequence->events[event_idx];
        Output_SetUVRotateSpeed((int32_t)(intptr_t)event->data);
    }
    *out_cmd = (GF_COMMAND) { .action = GF_NOOP };
    return OK;
}

M_GF_HANDLER(M_HandleEnableLightning)
{
    if (seq_ctx != GFSC_STORY) {
        Output_Sky_SetLightningEnabled(true);
    }
    *out_cmd = (GF_COMMAND) { .action = GF_NOOP };
    return OK;
}

M_GF_HANDLER(M_HandleSetupLensFlare)
{
    if (seq_ctx != GFSC_STORY) {
        const GF_SEQUENCE_EVENT *const event = &sequence->events[event_idx];
        const GF_SETUP_LENS_FLARE_DATA *const data = event->data;
        // The script stores the sun direction point in 256-unit steps; the
        // OG additionally raises it by 4 sectors when drawing.
        const XYZ_32 pos = {
            .x = data->pos.x << 8,
            .y = (data->pos.y << 8) - 4 * WALL_L,
            .z = data->pos.z << 8,
        };
        Output_LensFlares_SetSun(pos, data->color);
    }
    *out_cmd = (GF_COMMAND) { .action = GF_NOOP };
    return OK;
}

M_GF_HANDLER(M_HandleSetupMirror)
{
    if (seq_ctx != GFSC_STORY) {
        const GF_SEQUENCE_EVENT *const event = &sequence->events[event_idx];
        const GF_SETUP_MIRROR_DATA *const data = event->data;
        Room_SetMirror(data->room_num, data->z_plane);
    }
    *out_cmd = (GF_COMMAND) { .action = GF_NOOP };
    return OK;
}

M_GF_HANDLER(M_HandleDisableFloor)
{
    GF_COMMAND gf_cmd = { .action = GF_NOOP };
    if (seq_ctx != GFSC_STORY) {
        const GF_SEQUENCE_EVENT *const event = &sequence->events[event_idx];
        Room_SetAbyssHeight((int32_t)(intptr_t)event->data);
    }
    *out_cmd = gf_cmd;
    return OK;
}

void GF_ApplyHubReset(
    const GF_LEVEL *const level, const GF_LEVEL *const next_level)
{
    const GF_LEVEL *const hub_origin = M_GetHubOrigin(level);
    GF_InventoryModifier_ApplyHubReset(hub_origin, next_level);
    if (GF_IsHubReset(hub_origin, next_level)) {
        Waypoint_Reset();
        Hub_Reset();
    }
}

bool GF_IsLevelEnding(void)
{
    return m_IsLevelEnding;
}

void GF_SetResumingLevelEnd(const bool resuming)
{
    m_IsResumingLevelEnd = resuming;
}

GF_SEQUENCE_EVENT_HANDLER GF_GetSequenceEventHandler(
    const GF_SEQUENCE_EVENT_TYPE event_type)
{
    return m_EventHandlers[event_type];
}
