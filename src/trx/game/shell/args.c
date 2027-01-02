#include <trx/game/shell/args.h>

#include <trx/core/file.h>
#include <trx/core/filesystem.h>
#include <trx/core/memory.h>
#include <trx/core/strings.h>
#include <trx/core/utils.h>
#include <trx/core/vector.h>
#include <trx/core/vfs.h>
#include <trx/debug.h>
#include <trx/game/level/format/format.h>
#include <trx/game/paths.h>
#include <trx/game/shell/common.h>
#include <trx/version.h>

#include <stdio.h>
#include <string.h>

static const char *m_LevelFolders[] = { "levels", "cuts" };

static void M_FreeArgVector(VECTOR *const args)
{
    if (args == nullptr) {
        return;
    }

    for (int32_t i = 0; i < args->count; i++) {
        const char *const arg = *(char **)Vector_Get(args, i);
        Memory_Free((char *)arg);
    }
    Vector_Free(args);
}

static void M_ShowHelp(void)
{
    puts("Available options:");
    puts("");
    puts("-h/--help: show this help.");
    puts("   --game <GAME_ID>: launch a specific game directly.");
    puts("-e/--engine <1|2|3|4>: pick a game engine explicitly.");
    puts("-l/--level <PATH|NUM>: launch a level file or level number.");
    puts(
        "-s/--save <NUM|q[NUM]>: launch from a specific save slot, or from a "
        "quick save (starts at 1).");
    puts("   --test-record <PATH>: record gameplay events to file.");
    puts(
        "   --test-replay/--test-play <PATH>: replay gameplay events from "
        "file.");
    puts("   --headless: replay gameplay without showing a game window.");
    puts(
        "   --headless-fps <NUM>: control replay frame rate in headless mode.");
    puts("-q/--quiet: silence logs and only show errors.");
    puts("   --check-lua-api: load and seal the Lua API, then exit.");
    puts(
        "   --debug-render-performance: output diagnostic information after "
        "each "
        "frame.");
    puts("");

    puts("Available games:");
    for (int32_t i = 0; i < Shell_GetGameCount(); i++) {
        const SHELL_GAME *const game = Shell_GetGame(i);
        if (game == nullptr || !game->is_available) {
            continue;
        }
        if (game->type == GAME_TYPE_DIRECT_LEVEL) {
            continue;
        }
        if (game->title != nullptr && strcmp(game->title, game->name) != 0) {
            printf("  %s (%s)\n", game->name, game->title);
        } else {
            printf("  %s\n", game->name);
        }
    }
    puts("");

    puts("Legacy options:");
    puts("-g/--gold/-gold: launch the matching Gold expansion pack.");
    if (Shell_GetGameByName("tr1-demo-pc") != nullptr) {
        puts("   --demo-pc/-demo_pc: launch the TR1 PC demo.");
    }
    puts("These options are deprecated; please use --game instead.");
}

// Returns the disk path of the level file that path names: path itself when it
// is absolute, then path below the current directory, then the file that the
// game tree finds at path. Returns nullptr when none of them is a file. The
// caller frees the result.
static char *M_ResolveLevelArg(const char *const path)
{
    if (FS_IsAbsolute(path)) {
        return FS_Exists(path) ? Memory_DupStr(path) : nullptr;
    }

    char *const cwd = FS_GetCurrentDirectory();
    if (cwd != nullptr) {
        char *const cwd_path = String_Format("%s/%s", cwd, path);
        Memory_Free(cwd);
        if (FS_Exists(cwd_path)) {
            return cwd_path;
        }
        Memory_Free(cwd_path);
    }
    return Vfs_Locate(path);
}

static int32_t M_GuessEngineVersionFromLevelPath(const char *const path)
{
    if (path == nullptr || !FS_Exists(path)) {
        return 0;
    }

    TRX_FILE *file = nullptr;
    if (!SHOULD(File_OpenPathInMemory(path, &file))) {
        return 0;
    }

    const LEVEL_FORMAT_LOADER *const loader = Level_Format_GuessLoader(file);
    const int32_t game_version = loader != nullptr ? loader->game_version : 0;
    File_Close(file);
    return game_version;
}

bool Shell_ParseSaveSlot(
    const char *const text, STARTUP_SETTINGS *const settings)
{
    const char *number = text;
    bool is_quick = false;
    if (strncmp(text, "quick", strlen("quick")) == 0) {
        number = text + strlen("quick");
        is_quick = true;
    } else if (text[0] == 'q') {
        number = text + 1;
        is_quick = true;
    }

    int32_t slot_num = 1;
    if ((!is_quick || *number != '\0')
        && !String_ParseInteger(number, &slot_num)) {
        return false;
    }
    if (slot_num < 1) {
        return false;
    }
    settings->save_to_load = slot_num - 1;
    settings->save_is_quick = is_quick;
    return true;
}

RESULT Shell_ParseArgs(VECTOR *const args, SHELL_ARGS **const out_args)
{
    *out_args = nullptr;
    SHELL_ARGS *const result = Memory_Alloc(sizeof(SHELL_ARGS));
    bool wants_gold = false;
    bool explicit_engine_version = false;
    result->startup.save_to_load = -1;
    result->startup.level_request.num = -1;
    result->original_args = args;
    result->startup.engine_version = 0;

    // First pass: set the engine version.
    for (int32_t i = 0; args != nullptr && i < args->count; i++) {
        const char *const arg = *(char **)Vector_Get(args, i);
        const char *const next_arg =
            i + 1 < args->count ? *(char **)Vector_Get(args, i + 1) : nullptr;
        if (!strcmp(arg, "-e") || !strcmp(arg, "--engine")) {
            String_ParseInteger(next_arg, &result->startup.engine_version);
            CLAMP(result->startup.engine_version, 1, TR_VERSION_COUNT);
            explicit_engine_version = true;
            i++;
        }
    }
    if (result->startup.engine_version <= 0 && g_TRVersion > 0) {
        // Hydrate recordings using old-style directory tree to use
        // runtime engine version if they miss it.
        result->startup.engine_version = g_TRVersion;
    }

    // Second pass: remaining options.
    for (int32_t i = 0; args != nullptr && i < args->count; i++) {
        const char *const arg = *(char **)Vector_Get(args, i);
        const char *const next_arg =
            i + 1 < args->count ? *(char **)Vector_Get(args, i + 1) : nullptr;

        if (!strcmp(arg, "-e") || !strcmp(arg, "--engine")) {
            i++;
        }

        if (!strcmp(arg, "-h") || !strcmp(arg, "--help")) {
            M_ShowHelp();
            Shell_FreeArgs(result);
            return OK; // nothing to play; the caller sees no args
        }
        if (!strcmp(arg, "--check-lua-api")) {
            // Handled after LUA_Init, which loads the modules and seals them:
            // a sealing failure is fatal there, and success exits here.
            result->startup.check_lua_api = true;
            result->quiet = true;
        }
        if (!strcmp(arg, "-g") || !strcmp(arg, "--gold")
            || !strcmp(arg, "-gold")) {
            wants_gold = true;
        }

        if (!strcmp(arg, "--demo-pc") || !strcmp(arg, "-demo_pc")) {
            result->startup.game = Shell_GetGameByName("tr1-demo-pc");
            result->startup.game_request = "tr1-demo-pc";
            result->startup.game_explicit = true;
        }
        if (!strcmp(arg, "--game") && next_arg != nullptr) {
            const SHELL_GAME *const game = Shell_GetGameByName(next_arg);
            if (game != nullptr) {
                result->startup.game = game;
            }
            result->startup.game_request = next_arg;
            result->startup.game_explicit = true;
            i++;
        }

        if ((!strcmp(arg, "-l") || !strcmp(arg, "--level"))
            && next_arg != nullptr) {
            int32_t lvnum = -1;
            if (String_ParseInteger(next_arg, &lvnum)) {
                result->startup.level_request.num = lvnum;
                if (result->startup.game == nullptr
                    && result->startup.engine_version > 0) {
                    result->startup.game = Shell_GetGameByType(
                        GAME_TYPE_BASE, result->startup.engine_version);
                    result->startup.game_request = "the base game";
                    result->startup.game_explicit = true;
                }
            } else {
                char **const level_arg = Vector_Get(args, i + 1);
                ASSERT(level_arg != nullptr);

                char *resolved_level_path = M_ResolveLevelArg(next_arg);
                for (size_t folder = 0; resolved_level_path == nullptr
                     && folder < ARRAY_SIZE(m_LevelFolders);
                     folder++) {
                    char *named = String_Format(
                        "%s/%s", m_LevelFolders[folder], next_arg);
                    resolved_level_path = M_ResolveLevelArg(named);
                    Memory_FreePointer(&named);
                }
                result->startup.level_request.path = resolved_level_path;
                if (result->startup.level_request.path != nullptr) {
                    Memory_Free(*level_arg);
                    *level_arg = (char *)result->startup.level_request.path;

                    if (result->startup.engine_version == 0) {
                        result->startup.engine_version =
                            M_GuessEngineVersionFromLevelPath(
                                result->startup.level_request.path);
                    }
                    if (result->startup.engine_version == 0) {
                        Shell_FreeArgs(result);
                        return FAIL(
                            "--level does not say which engine to play it "
                            "with. Please give --engine as well.");
                    }
                    result->startup.game = Shell_GetGameByType(
                        GAME_TYPE_DIRECT_LEVEL, result->startup.engine_version);
                    if (result->startup.game == nullptr) {
                        const int32_t engine_version =
                            result->startup.engine_version;
                        Shell_FreeArgs(result);
                        return FAIL(
                            "engine %d takes no --level with a file path, "
                            "because it ships no direct-level game.",
                            engine_version);
                    }
                } else {
                    result->startup.level_request.query = next_arg;
                }
            }
            i++;
        }
        if ((!strcmp(arg, "-s") || !strcmp(arg, "--save"))
            && next_arg != nullptr) {
            Shell_ParseSaveSlot(next_arg, &result->startup);
            i++;
        }
        if (!strcmp(arg, "--test-record") && next_arg != nullptr) {
            result->test_record_path = next_arg;
            i++;
        }
        if ((!strcmp(arg, "--test-play") || !strcmp(arg, "--test-replay"))
            && next_arg != nullptr) {
            result->test_replay_path = next_arg;
            i++;
        }
        if (!strcmp(arg, "--headless")) {
            result->headless = true;
        }
        if (!strcmp(arg, "--headless-fps") && next_arg != nullptr) {
            int32_t fps = 0;
            if (String_ParseInteger(next_arg, &fps) && fps > 0) {
                result->headless_fps = fps;
            }
            i++;
        }
        if (!strcmp(arg, "--debug-render-performance")) {
            result->debug_render_performance = true;
        }
        if (!strcmp(arg, "--debug-no-mesh-batching")) {
            result->debug_no_mesh_batching = true;
        }
        if (!strcmp(arg, "--debug-no-buffer-aliasing")) {
            result->debug_no_buffer_aliasing = true;
        }
        if (!strcmp(arg, "--debug-vertex-attribute")) {
            result->debug_vertex_attribute = true;
        }
        if (!strcmp(arg, "--debug-single-instance-batches")) {
            result->debug_single_instance_batches = true;
        }
        if (!strcmp(arg, "-q") || !strcmp(arg, "--quiet")) {
            result->quiet = true;
        }
    }

    if (result->startup.game == nullptr && !result->startup.game_explicit) {
        result->startup.game =
            Shell_SelectStartupGame(result->startup.engine_version);
    }
    if (!explicit_engine_version && result->startup.game != nullptr) {
        result->startup.engine_version = result->startup.game->engine_version;
    }
    if (wants_gold) {
        const int32_t engine_version = result->startup.engine_version != 0
            ? result->startup.engine_version
            : (result->startup.game != nullptr
                   ? result->startup.game->engine_version
                   : 0);
        const SHELL_GAME *const gold_game =
            Shell_GetGameByType(GAME_TYPE_EXPANSION_PACK, engine_version);
        result->startup.game_request = "the gold expansion";
        result->startup.game_explicit = true;
        if (gold_game != nullptr) {
            result->startup.game = gold_game;
            result->startup.engine_version = gold_game->engine_version;
        }
    }

    *out_args = result;
    return OK;
}

void Shell_FreeArgs(SHELL_ARGS *const args)
{
    if (args == nullptr) {
        return;
    }

    if (args->original_args == nullptr) {
        Memory_FreePointer(&args->startup.level_request.path);
        Memory_FreePointer(&args->startup.level_request.query);
    }
    M_FreeArgVector(args->original_args);
    args->original_args = nullptr;
    Memory_Free(args);
}
