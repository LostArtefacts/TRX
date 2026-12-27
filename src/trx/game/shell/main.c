#include <trx/core/filesystem.h>
#include <trx/core/log.h>
#include <trx/core/memory.h>
#include <trx/core/strings.h>
#include <trx/core/utils.h>
#include <trx/game/paths.h>
#include <trx/game/shell.h>
#include <trx/game/shell/common.h>
#include <trx/game/shell/game.h>
#include <trx/game/shell/tombstones.h>
#include <trx/version.h>

#include <SDL2/SDL.h>
#include <string.h>

// Names each file the engine does not read as the player expects in the log,
// and in one dialog.
// Hands the directory of the executable and the per-user folder of the
// platform to the paths. Linux keeps the user directories in the XDG
// directories, so it hands no per-user folder.
static void M_SetPlatformDirs(void)
{
    char *const base_dir = SDL_GetBasePath();
#ifdef __linux__
    char *const pref_dir = nullptr;
#else
    char *const pref_dir = SDL_GetPrefPath("LostArtefacts", "TRX");
#endif
    GamePath_SetPlatformDirs(base_dir, pref_dir);
    SDL_free(pref_dir);
    SDL_free(base_dir);
}

int main(int argc, char *argv[])
{
    VECTOR *raw_args = Vector_Create(sizeof(const char *));
    for (int32_t i = 1; i < argc; i++) {
        char *const copied_arg = Memory_DupStr(argv[i]);
        Vector_Add(raw_args, &copied_arg);
    }

    M_SetPlatformDirs();

    GamePath_Init(nullptr);
    EXIT_ON_FAIL(Shell_ScanAvailableGames(), "TRX cannot find the games");
    SHELL_ARGS *args = nullptr;
    EXIT_ON_FAIL(
        Shell_ParseArgs(raw_args, &args),
        "TRX cannot make sense of how it was started");
    if (args == nullptr) {
        return 0;
    }

    GamePath_Init(args);

    char *log_path = String_Format("%s/TRX.log", GamePath_GetLogDir());
    // A log that cannot be opened is no reason to stop.
    SHOULD(FS_EnsureParentDirectories(log_path));
    Log_Init(log_path, args->quiet ? LOG_LEVEL_WARNING : LOG_LEVEL_MAX);
    Memory_FreePointer(&log_path);

    LOG_INFO("Starting %s", g_TRXVersion);
    Shell_SweepTombstones();
    Shell_ValidateGames();
    // A game the player named is theirs to hear about, so it stays where it is
    // for the shell to report. Anything else falls back to what can be played.
    if (!args->startup.game_explicit
        && (args->startup.game == nullptr || !args->startup.game->is_valid)) {
        args->startup.game =
            Shell_SelectStartupGame(args->startup.engine_version);
        if (args->startup.game != nullptr
            && args->startup.engine_version == 0) {
            args->startup.engine_version = args->startup.game->engine_version;
        }
    }

    int32_t exit_code;
    bool restart;
    do {
        GamePath_Init(args);
        restart = false;
        exit_code = Shell_Main(args);
        // Note: on a game switch, Shell_Main has already freed args (via the
        // session) and reset m_Session to nullptr. Do not touch args after
        // this point in the restart branch.

        const char *const pending_game = Shell_GetPendingGame();
        if (pending_game != nullptr) {
            const SHELL_GAME *const game = Shell_GetGameByName(pending_game);
            Shell_ClearPendingGame();
            if (game != nullptr && game->is_available) {
                LOG_INFO("Switching game to: %s", game->name);
                SHELL_ARGS *const next_args = Memory_Alloc(sizeof(SHELL_ARGS));
                *next_args = (SHELL_ARGS) {
                    .startup = {
                        .engine_version = game->engine_version,
                        .game = game,
                        .level_request = { .num = -1 },
                        .save_to_load = -1,
                    },
                    .headless = Shell_GetPrevHeadless(),
                    .quiet = Shell_GetPrevQuiet(),
                };
                args = next_args;
                GamePath_Init(args);
                restart = true;
            }
        }
    } while (restart);

    Shell_Terminate(exit_code);
    return exit_code;
}
