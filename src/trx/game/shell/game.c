#include <trx/game/shell/game.h>

#include <trx/core/filesystem.h>
#include <trx/core/log.h>
#include <trx/core/memory.h>
#include <trx/core/strings.h>
#include <trx/core/utils.h>
#include <trx/core/vector.h>
#include <trx/core/vfs.h>
#include <trx/debug.h>
#include <trx/game/game_flow/reader.h>
#include <trx/game/paths.h>
#include <trx/game/shell/common.h>
#include <trx/game/shell/state.h>
#include <trx/version.h>

#include <string.h>

typedef struct {
    GF_GAME_META meta;
    SHELL_GAME_TYPE type;
} M_KNOWN_GAME;

typedef struct {
    char *game_name;
    char *text;
} M_REJECTION;

static const M_KNOWN_GAME m_KnownGameSeeds[] = {
    { .meta = { .name = "tr1", .engine = 1 }, .type = GAME_TYPE_BASE },
    { .meta = { .name = "tr1-ub", .engine = 1, .extends = "tr1" },
      .type = GAME_TYPE_EXPANSION_PACK },
    { .meta = { .name = "tr1-demo-pc", .engine = 1, .extends = "tr1" },
      .type = GAME_TYPE_MISC },
    { .meta = { .name = "tr1-level", .engine = 1, .extends = "tr1" },
      .type = GAME_TYPE_DIRECT_LEVEL },
    { .meta = { .name = "tr2", .engine = 2 }, .type = GAME_TYPE_BASE },
    { .meta = { .name = "tr2-gm", .engine = 2, .extends = "tr2" },
      .type = GAME_TYPE_EXPANSION_PACK },
    { .meta = { .name = "tr2-level", .engine = 2, .extends = "tr2" },
      .type = GAME_TYPE_DIRECT_LEVEL },
    { .meta = { .name = "tr3", .engine = 3 }, .type = GAME_TYPE_BASE },
    { .meta = { .name = "tr3-la", .engine = 3, .extends = "tr3" },
      .type = GAME_TYPE_EXPANSION_PACK },
    { .meta = { .name = "tr3-level", .engine = 3, .extends = "tr3" },
      .type = GAME_TYPE_DIRECT_LEVEL },
    { .meta = { .name = "tr4", .engine = 4 }, .type = GAME_TYPE_BASE },
    { .meta = { .name = "tr4-level", .engine = 4, .extends = "tr4" },
      .type = GAME_TYPE_DIRECT_LEVEL },
};

static VECTOR *m_Games = nullptr;

// Why a game was passed over, kept so that a startup can say what went wrong
// with the game the player asked for, or with every one of them where there is
// nothing left to play.
static VECTOR *m_Rejections = nullptr;
static char *m_RejectionSummary = nullptr;

static void M_Reject(const char *const game_name, const char *const reason)
{
    if (m_Rejections == nullptr) {
        m_Rejections = Vector_Create(sizeof(M_REJECTION));
    }
    const M_REJECTION rejection = {
        .game_name = Memory_DupStr(game_name),
        .text = Memory_DupStr(reason),
    };
    Vector_Add(m_Rejections, &rejection);
}

static SHELL_GAME *M_FindGame(const char *const name)
{
    if (m_Games == nullptr || name == nullptr) {
        return nullptr;
    }
    for (int32_t i = 0; i < m_Games->count; i++) {
        SHELL_GAME *const game = Vector_Get(m_Games, i);
        if (strcmp(game->name, name) == 0) {
            return game;
        }
    }
    return nullptr;
}

static void M_AddGame(
    const char *const name, const char *const title, const SHELL_GAME_TYPE type,
    const int32_t engine_version, const char *const base_game)
{
    const SHELL_GAME game = {
        .name = Memory_DupStr(name),
        .title = title != nullptr ? Memory_DupStr(title) : nullptr,
        .type = type,
        .engine_version = engine_version,
        .base_game = base_game != nullptr ? Memory_DupStr(base_game) : nullptr,
        .is_available = false,
        .is_valid = false,
    };
    Vector_Add(m_Games, &game);
}

static void M_SeedKnownGames(void)
{
    for (size_t i = 0; i < ARRAY_SIZE(m_KnownGameSeeds); i++) {
        const M_KNOWN_GAME *const seed = &m_KnownGameSeeds[i];
        M_AddGame(
            seed->meta.name, nullptr, seed->type, seed->meta.engine,
            seed->meta.extends);
    }
}

static void M_ScanForCustomGames(void)
{
    VECTOR *const games = GamePath_ListGames();
    for (int32_t i = 0; i < games->count; i++) {
        const char *const entry = *(char **)Vector_Get(games, i);
        if (M_FindGame(entry) != nullptr) {
            continue;
        }

        const char *const gameflow_path =
            String_FormatStatic(MOUNT_GAMES "/%s/gameflow.json5", entry);

        GF_GAME_META meta = {};
        char *error = nullptr;
        if (!GF_ReadGameMeta(gameflow_path, &meta, &error)) {
            LOG_WARNING(
                "Failed to read game metadata from '%s'", gameflow_path);
            M_Reject(
                entry,
                error != nullptr ? error
                                 : String_FormatStatic(
                                       "%s could not be read", gameflow_path));
            Memory_FreePointer(&error);
            continue;
        }
        Memory_FreePointer(&error);

        if (meta.engine <= 0) {
            LOG_WARNING(
                "Custom game '%s' has no 'engine' field in gameflow; skipping",
                entry);
            M_Reject(
                entry,
                String_FormatStatic("%s has no 'engine' field", gameflow_path));
            Memory_FreePointer(&meta.name);
            Memory_FreePointer(&meta.extends);
            continue;
        }

        M_AddGame(
            entry, meta.name, GAME_TYPE_CUSTOM, meta.engine, meta.extends);
        Memory_FreePointer(&meta.name);
        Memory_FreePointer(&meta.extends);
    }

    for (int32_t i = 0; i < games->count; i++) {
        Memory_Free(*(char **)Vector_Get(games, i));
    }
    Vector_Free(games);
}

// Returns the tree path of the gameflow.json5 of the game name, or nullptr
// when the tree does not have it. The string stays valid until the next call.
static const char *M_GetGameflowPath(const char *const name)
{
    const char *const path =
        String_FormatStatic(MOUNT_GAMES "/%s/gameflow.json5", name);
    return Vfs_Exists(path) ? path : nullptr;
}

static void M_ReadGameMetaForKnownGames(void)
{
    for (int32_t i = 0; i < m_Games->count; i++) {
        SHELL_GAME *const game = Vector_Get(m_Games, i);
        if (!game->is_available || game->type == GAME_TYPE_CUSTOM) {
            continue;
        }

        const char *const gameflow_path = M_GetGameflowPath(game->name);
        if (gameflow_path == nullptr) {
            continue;
        }

        GF_GAME_META meta = {};
        char *error = nullptr;
        if (!GF_ReadGameMeta(gameflow_path, &meta, &error)) {
            M_Reject(
                game->name,
                error != nullptr ? error
                                 : String_FormatStatic(
                                       "%s could not be read", gameflow_path));
            Memory_FreePointer(&error);
            continue;
        }
        Memory_FreePointer(&error);

        if (meta.name != nullptr) {
            Memory_FreePointer(&game->title);
            game->title = meta.name;
            meta.name = nullptr;
        }

        if (meta.engine > 0) {
            game->engine_version = meta.engine;
        }

        if (meta.extends != nullptr) {
            Memory_FreePointer(&game->base_game);
            game->base_game = meta.extends;
            meta.extends = nullptr;
        }

        Memory_FreePointer(&meta.name);
        Memory_FreePointer(&meta.extends);
    }
}

static void M_ValidateEngineVersions(void)
{
    for (int32_t i = 0; i < m_Games->count; i++) {
        SHELL_GAME *const game = Vector_Get(m_Games, i);
        if (game->engine_version <= 0 && game->is_available) {
            LOG_WARNING(
                "Game '%s' has no valid engine version; disabling", game->name);
            game->is_available = false;
            game->is_valid = false;
        }
    }
}

static void M_ClearRejections(void)
{
    Memory_FreePointer(&m_RejectionSummary);
    if (m_Rejections == nullptr) {
        return;
    }
    for (int32_t i = 0; i < m_Rejections->count; i++) {
        M_REJECTION *const rejection = Vector_Get(m_Rejections, i);
        Memory_FreePointer(&rejection->game_name);
        Memory_FreePointer(&rejection->text);
    }
    Vector_Free(m_Rejections);
    m_Rejections = nullptr;
}

__attribute__((destructor)) static void M_Shutdown(void)
{
    M_ClearRejections();
    if (m_Games == nullptr) {
        return;
    }
    for (int32_t i = 0; i < m_Games->count; i++) {
        SHELL_GAME *const game = Vector_Get(m_Games, i);
        Memory_FreePointer(&game->name);
        Memory_FreePointer(&game->title);
        Memory_FreePointer(&game->base_game);
    }
    Vector_Free(m_Games);
    m_Games = nullptr;
}

static bool M_MatchesEngineVersion(
    const SHELL_GAME *const game, const int32_t engine_version)
{
    return engine_version == 0 || game->engine_version == engine_version;
}

static const SHELL_GAME *M_GetFirstAvailableGame(const int32_t engine_version)
{
    for (int32_t i = 0; i < m_Games->count; i++) {
        const SHELL_GAME *const game = Vector_Get(m_Games, i);
        if (!Shell_CanSwitchToGame(game)
            || !M_MatchesEngineVersion(game, engine_version)) {
            continue;
        }
        return game;
    }
    return nullptr;
}

const char *Shell_GetGameRejection(const char *const game_name)
{
    if (m_Rejections == nullptr || game_name == nullptr) {
        return nullptr;
    }
    for (int32_t i = 0; i < m_Rejections->count; i++) {
        const M_REJECTION *const rejection = Vector_Get(m_Rejections, i);
        if (strcmp(rejection->game_name, game_name) == 0) {
            return rejection->text;
        }
    }
    return nullptr;
}

const char *Shell_GetGameRejections(void)
{
    if (m_Rejections == nullptr || m_Rejections->count == 0) {
        return nullptr;
    }

    Memory_FreePointer(&m_RejectionSummary);
    m_RejectionSummary = Memory_DupStr("");
    for (int32_t i = 0; i < m_Rejections->count; i++) {
        const M_REJECTION *const rejection = Vector_Get(m_Rejections, i);
        char *const merged = String_Format(
            "%s%s%s: %s", m_RejectionSummary, i > 0 ? "\n" : "",
            rejection->game_name, rejection->text);
        Memory_FreePointer(&m_RejectionSummary);
        m_RejectionSummary = merged;
    }
    return m_RejectionSummary;
}

RESULT Shell_ScanAvailableGames(void)
{
    if (m_Games != nullptr) {
        M_Shutdown();
    }
    M_ClearRejections();
    m_Games = Vector_Create(sizeof(SHELL_GAME));

    M_SeedKnownGames();

    // Mark availability for all seeded games.
    for (int32_t i = 0; i < m_Games->count; i++) {
        SHELL_GAME *const game = Vector_Get(m_Games, i);
        game->is_available = M_GetGameflowPath(game->name) != nullptr;
        game->is_valid = game->is_available;
    }

    M_ScanForCustomGames();

    // Mark availability for newly added custom games.
    for (int32_t i = 0; i < m_Games->count; i++) {
        SHELL_GAME *const game = Vector_Get(m_Games, i);
        if (game->type == GAME_TYPE_CUSTOM) {
            game->is_available = M_GetGameflowPath(game->name) != nullptr;
            game->is_valid = game->is_available;
        }
    }

    M_ReadGameMetaForKnownGames();
    M_ValidateEngineVersions();
    return OK;
}

void Shell_ValidateGames(void)
{
    const int32_t original_tr_version = g_TRVersion;

    for (int32_t i = 0; i < m_Games->count; i++) {
        SHELL_GAME *const game = Vector_Get(m_Games, i);
        if (!game->is_available) {
            game->is_valid = false;
            continue;
        }

        // Direct-level games need the command-line level mounted before their
        // gameflow can be read. Validate them when loading the selected game.
        if (game->type == GAME_TYPE_DIRECT_LEVEL) {
            continue;
        }

        const SHELL_ARGS args = {
                .startup = {
                    .engine_version = game->engine_version,
                    .game = game,
                    .level_request = { .num = -1 },
                    .save_to_load = -1,
                },
        };
        g_TRVersion = game->engine_version;
        GamePath_Init(&args);

        const char *const gameflow_path = Shell_GetGameFlowPath(game);
        char *error = nullptr;
        game->is_valid = GF_ValidateGame(game->name, gameflow_path, &error);
        if (!game->is_valid && Shell_GetGameRejection(game->name) == nullptr) {
            M_Reject(
                game->name,
                error != nullptr ? error
                                 : String_FormatStatic(
                                       "%s could not be read", gameflow_path));
        }
        Memory_FreePointer(&error);
    }

    g_TRVersion = original_tr_version;
}

int32_t Shell_GetGameCount(void)
{
    return m_Games != nullptr ? m_Games->count : 0;
}

const SHELL_GAME *Shell_GetGame(const int32_t index)
{
    if (index < 0 || index >= Shell_GetGameCount()) {
        return nullptr;
    }
    return Vector_Get(m_Games, index);
}

const SHELL_GAME *Shell_GetGameByName(const char *const name)
{
    if (m_Games == nullptr || name == nullptr) {
        return nullptr;
    }
    for (int32_t i = 0; i < m_Games->count; i++) {
        const SHELL_GAME *const game = Vector_Get(m_Games, i);
        if (game->is_available && strcmp(game->name, name) == 0) {
            return game;
        }
    }
    return nullptr;
}

const SHELL_GAME *Shell_SelectStartupGame(const int32_t engine_version)
{
    const char *const last_played_game = ShellState_GetLastPlayedGame();
    if (last_played_game != nullptr) {
        const SHELL_GAME *const game = Shell_GetGameByName(last_played_game);
        if (game != nullptr && Shell_CanSwitchToGame(game)
            && M_MatchesEngineVersion(game, engine_version)) {
            return game;
        }
    }

    return M_GetFirstAvailableGame(engine_version);
}

const SHELL_GAME *Shell_GetGameByType(
    const SHELL_GAME_TYPE type, const int32_t engine_version)
{
    const SHELL_GAME *found = nullptr;

    for (int32_t i = 0; i < Shell_GetGameCount(); i++) {
        const SHELL_GAME *const game = Vector_Get(m_Games, i);
        if (!game->is_available || game->type != type
            || (engine_version > 0 && game->engine_version != engine_version)) {
            continue;
        }

        // match
        if (engine_version == 0) {
            if (found) {
                // more than one game matches this engine version, abort
                return nullptr;
            }
            found = game;
        } else {
            // exact version match
            return game;
        }
    }

    return found;
}

bool Shell_CanSwitchToGame(const SHELL_GAME *const game)
{
    return game != nullptr && game->is_available && game->is_valid
        && game->type != GAME_TYPE_DIRECT_LEVEL;
}

bool Shell_IsCurrentGame(const char *const name)
{
    if (name == nullptr) {
        return false;
    }

    const SHELL_ARGS *const args = Shell_GetArgs();
    if (args == nullptr || args->startup.game == nullptr
        || args->startup.game->name == nullptr) {
        return false;
    }

    return strcmp(args->startup.game->name, name) == 0;
}

const char *Shell_GetGameFlowPath(const SHELL_GAME *const game)
{
    return M_GetGameflowPath(game->name);
}
