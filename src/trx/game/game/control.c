#include <trx/config.h>
#include <trx/game/camera.h>
#include <trx/game/clock.h>
#include <trx/game/console.h>
#include <trx/game/creature.h>
#include <trx/game/cutseq.h>
#include <trx/game/demo.h>
#include <trx/game/effects.h>
#include <trx/game/flyby_mode.h>
#include <trx/game/fx.h>
#include <trx/game/fx/water_particles.h>
#include <trx/game/game.h>
#include <trx/game/game_flow/sequencer_events.h>
#include <trx/game/game_strings/entries.h>
#include <trx/game/gym.h>
#include <trx/game/hub.h>
#include <trx/game/input.h>
#include <trx/game/interpolation.h>
#include <trx/game/inventory.h>
#include <trx/game/lara.h>
#include <trx/game/lara/hair.h>
#include <trx/game/lua/events.h>
#include <trx/game/music.h>
#include <trx/game/output.h>
#include <trx/game/savegame.h>
#include <trx/game/shell.h>
#include <trx/game/sound.h>
#include <trx/game/sparks.h>
#include <trx/game/stats.h>
#include <trx/game/ui/common.h>
#include <trx/game/ui/menu.h>
#include <trx/version.h>

#define M_FRAME_BUFFER(key)                                                    \
    do {                                                                       \
        Shell_ProcessEvents();                                                 \
        Output_BeginScene();                                                   \
        Game_Draw(true);                                                       \
        Input_Update();                                                        \
        Output_EndScene();                                                     \
        Output_FlipScreen();                                                   \
        Clock_WaitTick();                                                      \
    } while (g_Input.key);

int32_t g_OverlayFlag = 0;

bool Game_Start(const GF_LEVEL *const level, const GF_SEQUENCE_CONTEXT seq_ctx)
{
    Game_SetCurrentLevel(level);

    LUA_FireEventBool(LUA_EVENT_GAME_START, seq_ctx == GFSC_SAVED);
    GF_ShowPendingLoadingCamera();

    const bool is_cutscene = level->type == GFL_CUTSCENE;

    g_OverlayFlag = 1;
    Camera_Initialise();
    Lara_Hair_Initialise();
    Lara_Hair_Control(is_cutscene);
    Interpolation_Remember();
    Interpolation_Interpolate();

    Sound_StopAll();
    if (level->music_track != MX_INACTIVE
        && (is_cutscene || Music_GetCurrentLoopedTrack() == MX_INACTIVE)) {
        Music_PlayBySlot(level->music_track, is_cutscene ? MPM_ONCE : MPM_LOOP);
    }

    return true;
}

void Game_End(void)
{
    SG_Resume_StoreGameToEntry(Game_GetCurrentLevel());
    Music_Stop();
}

GF_COMMAND Game_Control(const bool demo_mode)
{
    const LARA_INFO *const lara = Lara_GetLaraInfo();
    Interpolation_Remember();
    if (!Game_IsInGym() || Gym_TrackManager_IsTimerActive(GYM_TRACK_ASSAULT)
        || Gym_TrackManager_IsTimerActive(GYM_TRACK_QUAD)
        || !Object_Get(O_ASSAULT_DIGITS)->loaded) {
        Stats_UpdateTimer();
    }
    if (Game_IsInGym()) {
        Gym_Control();
    }
    if (g_Config.flow.cheat_keys) {
        Lara_Cheat_CheckKeys();
    }

    if (Game_IsLevelComplete()) {
        Hub_StoreLevel(Game_GetCurrentLevel());
        Sound_StopAll();
        Music_Stop();
        return (GF_COMMAND) { .action = GF_LEVEL_COMPLETE };
    }

    Input_Update();
    Shell_ProcessInput();
    if (g_InputDB.toggle_photo_mode) {
        Camera_Binoculars_Exit();
        return GF_EnterPhotoMode();
    } else if (g_InputDB.pause && lara->death_timer == 0) {
        return GF_PauseGame();
    }
    if (demo_mode) {
        if (g_InputDB.menu_skip) {
            Input_HoldOffSkip(INPUT_SKIP_TO_SCREEN);
            return (GF_COMMAND) { .action = GF_EXIT_TO_TITLE };
        }
        if (!Demo_UpdateInput()) {
            g_Input = (INPUT_STATE) {};
            g_InputDB = (INPUT_STATE) {};
            return (GF_COMMAND) { .action = GF_EXIT_TO_TITLE };
        }
    }
    FlybyMode_PreControl();
    Game_ProcessInput();
    Camera_Binoculars_Control();

    if ((g_InputDB.quick_save || g_InputDB.quick_load) && !demo_mode
        && !g_Config.flow.load_save_disabled) {
        bool quick_handled = false;
        if (g_InputDB.quick_save && !lara->extra_anim && lara->death_timer == 0
            && Savegame_IsManualSaveAllowed()) {
            const SAVEGAME_SLOT_REF slot = SG_Manager_GetNextQuickSlot();
            if (!SG_Manager_IsValidSlotRef(slot)) {
                Console_Error("%s", GS("general/osd/quick_save_fail_no_slots"));
            } else if (Savegame_Save(slot)) {
                Console_Info("%s", GS("general/osd/quick_save"));
            }
            quick_handled = true;
        } else if (g_InputDB.quick_load) {
            const SAVEGAME_SLOT_REF slot = SG_Manager_GetBoundSlot();
            if (!SG_Manager_IsValidSlotRef(slot)) {
                Console_Error(
                    "%s", GS("general/osd/quick_load_fail_no_bound_slot"));
            } else if (SG_Manager_IsSlotFree(slot)) {
                Console_Error(
                    "%s",
                    GS("general/osd/quick_load_fail_unavailable_bound_slot"));
            } else {
                if (slot.pool == SAVEGAME_SLOT_POOL_QUICK) {
                    const int32_t visual_index =
                        SG_Manager_QuickToVisualIndex(slot);
                    Console_Info(
                        GS("general/osd/quick_load"), visual_index + 1);
                } else {
                    Console_Info(GS("general/osd/load_game"), slot.index + 1);
                }
                return (GF_COMMAND) {
                    .action = GF_START_SAVED_GAME,
                    .param = SG_Manager_SlotToParam(slot),
                };
            }
            quick_handled = true;
        }

        if (quick_handled) {
            // Prevent mixed bindings (quick + normal save/load on same key)
            // from also opening the passport save/load flow.
            g_Input.save = false;
            g_Input.load = false;
            g_InputDB.save = false;
            g_InputDB.load = false;
        }
    }

    if (lara->death_timer > DEATH_WAIT
        || (lara->death_timer > DEATH_WAIT_INPUT
            && (g_InputDB.menu_confirm || g_InputDB.menu_back)
            && !g_Input.fly_cheat)
        || g_OverlayFlag == 2) {
        if (demo_mode || (g_TRVersion >= 2 && Game_IsInGym())) {
            return (GF_COMMAND) { .action = GF_EXIT_TO_TITLE };
        }
        if (g_OverlayFlag == 2) {
            g_OverlayFlag = 1;
            return GF_ShowInventory(INV_DEATH_MODE);
        } else {
            g_OverlayFlag = 2;
        }
    }

    if ((g_InputDB.option || g_InputDB.load || g_InputDB.save
         || g_OverlayFlag <= 0)
        && lara->death_timer == 0 && !lara->extra_anim && !CutSeq_IsActive()
        && Lara_IsControllable()) {
        if (g_TRVersion == 1 && g_Camera.type == CAM_CINEMATIC) {
            g_OverlayFlag = 0;
        } else if (g_OverlayFlag > 0) {
            if (g_Config.flow.lockout_option_ring
                && g_Config.flow.load_save_disabled) {
                g_OverlayFlag = 0;
            } else if (g_Input.save) {
                g_OverlayFlag = -2;
            } else if (g_Input.load) {
                g_OverlayFlag = -1;
            } else {
                g_OverlayFlag = 0;
            }
        } else {
            GF_COMMAND gf_cmd;
            if (g_OverlayFlag == -1) {
                gf_cmd = GF_ShowInventory(INV_LOAD_MODE);
            } else if (g_OverlayFlag == -2) {
                gf_cmd = GF_ShowInventory(INV_SAVE_MODE);
            } else {
                gf_cmd = GF_ShowInventory(INV_GAME_MODE);
            }
            g_OverlayFlag = 1;
            if (gf_cmd.action != GF_NOOP) {
                return gf_cmd;
            }
        }
    }

    // Lara ignores the controls while the screen fades out for a cutscene, as
    // in the original game. Action stays held while her hands are busy, so
    // that she keeps her grip on a wall or a ledge. A skip key that is down
    // during the fade-out is ignored until the player lets go of it, so that
    // the key held for the grip does not skip the scene once it starts.
    if (CutSeq_IsStarting()) {
        const bool keeps_grip =
            Lara_GetLaraInfo()->gun_status == LGS_HANDS_BUSY;
        InputState_Clear(&g_Input);
        InputState_Clear(&g_InputDB);
        g_Input.action = keeps_grip;
        Input_HoldOffRole(INPUT_ROLE_MENU_SKIP);
    }

    Game_TickBeginFrame();
    Sound_ResetAmbient();
    Game_TickWorld();

    // A cutscene poses her and steps her hair itself, so neither runs here
    // while one plays.
    if (!CutSeq_IsPlaying()) {
        Lara_Control();
        Lara_Hair_Control(false);
        if (g_TRVersion == 3) {
            Sparks_UpdateWind();
        }
    }

    Game_TickPostControl();
    Game_TickEndFrame();
    return (GF_COMMAND) { .action = GF_NOOP };
}

void Game_TickBeginFrame(void)
{
    Output_ResetDynamicLights();
    FX_NewFrame();
    Room_SetProbeTracking(true);
}

void Game_TickWorld(void)
{
    Item_Control();
    Effect_Control();
    Sparks_Control();
}

void Game_TickPostControl(void)
{
    FX_Control();
    FlybyMode_PostControl();
    CutSeq_Control();
    CutSeq_PostControl();
    Camera_Update();
    if (g_Config.gameplay.enable_remote_triggers) {
        Room_SetProbeTracking(true);
        FX_WaterParticles_ProbeRemoteTriggers();
    }
    Room_SetProbeTracking(false);
    ItemAction_RunActive();
    Sound_UpdateEffects();
    Music_Tick();
}

void Game_TickEndFrame(void)
{
    Room_SetProbeTracking(false);
    Output_AnimateTextures(1);
    Output_Overlay_UpdateLetterbox();
    Output_Sky_Update();
    Output_TrainFloor_Update();
    Output_Flash_Update();
}

void Game_ProcessInput(void)
{
    if (GF_GetCurrentLevel()->type == GFL_DEMO) {
        return;
    }

    if (g_InputDB.use_small_medi && Inv_HasItem(O_SMALL_MEDIPACK_OPTION)) {
        Lara_UseItem(O_SMALL_MEDIPACK_OPTION);
    }
    if (g_InputDB.use_big_medi && Inv_HasItem(O_LARGE_MEDIPACK_OPTION)) {
        Lara_UseItem(O_LARGE_MEDIPACK_OPTION);
    }

    if (g_Config.input.enable_buffering_func_keys && Game_IsPlaying()) {
        if (g_Input.toggle_bilinear_filter) {
            M_FRAME_BUFFER(toggle_bilinear_filter);
        } else if (g_Input.toggle_trapezoid_filter) {
            M_FRAME_BUFFER(toggle_trapezoid_filter);
        } else if (g_Input.toggle_fps_counter) {
            M_FRAME_BUFFER(toggle_fps_counter);
        }
    }

    if (g_InputDB.toggle_ui) {
        Shell_ToggleUI(&g_Config.ui.enable_game_ui);
    }

    if (g_InputDB.use_binoculars && Game_IsPlaying()
        && g_Config.gameplay.enable_binoculars
        && Inv_HasItem(O_BINOCULARS_ITEM)) {
        Camera_Binoculars_Request();
    }
}
