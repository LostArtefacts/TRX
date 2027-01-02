#include <trx/game/paths.h>

#include <trx/core/filesystem.h>
#include <trx/core/hash.h>
#include <trx/core/log.h>
#include <trx/core/memory.h>
#include <trx/core/strings.h>
#include <trx/core/utils.h>
#include <trx/core/vector.h>
#include <trx/core/vfs.h>
#include <trx/debug.h>
#include <trx/game/mods.h>
#include <trx/game/shell/common.h>
#include <trx/game/shell/game.h>
#include <trx/version.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define M_MAX_GAME_CHAIN 8
#define M_PROBE_NAME ".trx_write_test"
#define M_FIXED_PRIORITY 1000

typedef struct {
    char *trx_dir;
    char *ship_dir;
    char *ship_dir_games;
    char *log_dir;
    char *config_dir;
    char *cache_dir;
    char *games_dir;
    char *screenshots_dir;
    char *saves_dir;
    const SHELL_ARGS *args;
    const char *extends_chain[M_MAX_GAME_CHAIN];
    int32_t extends_chain_count;
    const char *game_chain[M_MAX_GAME_CHAIN + 1];
    int32_t game_chain_count;
    bool inited;
} M_CONTEXT;

typedef struct {
    char *base_dir;
    char *pref_dir;
} M_PLATFORM_DIRS;

const char *g_GamePathFmvExtensions[] = {
    ".mp4", ".mkv", ".mpeg", ".avi", ".webm",
    ".ogv", ".rpl", ".fmv",  ".bik", nullptr,
};

const char *g_GamePathImageExtensions[] = {
    ".webp", ".png", ".jpg", ".jpeg", ".pcx", ".bmp", nullptr,
};

static M_CONTEXT m_Context = {};
static M_PLATFORM_DIRS m_Platform = {};
static VFS *m_Vfs = nullptr;

// Returns an owning joined path; caller must free.
static char *M_JoinPath(const char *const a, const char *const b)
{
    ASSERT(b != nullptr);
    if (a == nullptr) {
        return Memory_DupStr(b);
    }
    if (String_IsEmpty(b)) {
        return Memory_DupStr(a);
    }
    const bool a_has_sep = String_EndsWith(a, "/") || String_EndsWith(a, "\\");
    const bool b_has_sep = b[0] == '/' || b[0] == '\\';
    const char *const b_join = a_has_sep && b_has_sep ? b + 1 : b;
    const char *const sep = (!a_has_sep && !b_has_sep) ? "/" : "";
    return String_Format("%s%s%s", a, sep, b_join);
}

static const char *M_GetCurrentGameID(void)
{
    if (m_Context.extends_chain_count > 0) {
        return m_Context.extends_chain[0];
    }
    if (m_Context.args != nullptr && m_Context.args->startup.game != nullptr) {
        return m_Context.args->startup.game->name;
    }
    return nullptr;
}

static char *M_GetGameDir(const char *const game_id)
{
    if (game_id == nullptr || String_IsEmpty(game_id)
        || m_Context.games_dir == nullptr) {
        return nullptr;
    }
    return M_JoinPath(m_Context.games_dir, game_id);
}

static char *M_GetCurrentGameDir(void)
{
    return M_GetGameDir(M_GetCurrentGameID());
}

static const char *M_GetBaseGameID(void)
{
    if (m_Context.extends_chain_count > 1) {
        return m_Context.extends_chain[1];
    }
    if (m_Context.args != nullptr && m_Context.args->startup.game != nullptr) {
        return m_Context.args->startup.game->base_game;
    }
    return nullptr;
}

static char *M_GetBaseGameDir(void)
{
    return M_GetGameDir(M_GetBaseGameID());
}

static void M_TrimTrailingSeparators(char *const path)
{
    if (path == nullptr) {
        return;
    }

    size_t len = strlen(path);
    while (len > 1 && (path[len - 1] == '/' || path[len - 1] == '\\')) {
        // Keep Windows drive roots like C:\ intact.
        if (len == 3 && path[1] == ':') {
            break;
        }
        path[len - 1] = '\0';
        len--;
    }
}

static void M_BuildExtendsChain(const SHELL_ARGS *const args)
{
    m_Context.extends_chain_count = 0;
    if (args == nullptr || args->startup.game == nullptr) {
        return;
    }

    const SHELL_GAME *game = args->startup.game;
    while (game != nullptr
           && m_Context.extends_chain_count < M_MAX_GAME_CHAIN) {
        for (int32_t i = 0; i < m_Context.extends_chain_count; i++) {
            if (strcmp(m_Context.extends_chain[i], game->name) == 0) {
                LOG_WARNING(
                    "Extends chain cycle detected at '%s'; stopping traversal",
                    game->name);
                return;
            }
        }
        m_Context.extends_chain[m_Context.extends_chain_count++] = game->name;
        if (game->base_game == nullptr) {
            break;
        }
        game = Shell_GetGameByName(game->base_game);
        if (game == nullptr) {
            break;
        }
    }
    if (game != nullptr && m_Context.extends_chain_count == M_MAX_GAME_CHAIN) {
        LOG_WARNING(
            "Extends chain truncated at %d entries; remaining links will "
            "be ignored",
            M_MAX_GAME_CHAIN);
    }
}

// Lists the games of the extends chain. A game that stands alone also gets the
// base game that it names, even when the extends chain does not list that game,
// so that the game still reads the files of its base game.
static void M_BuildGameChain(void)
{
    m_Context.game_chain_count = 0;
    for (int32_t i = 0; i < m_Context.extends_chain_count; i++) {
        m_Context.game_chain[m_Context.game_chain_count++] =
            m_Context.extends_chain[i];
    }
    if (m_Context.extends_chain_count == 1 && M_GetBaseGameID() != nullptr) {
        m_Context.game_chain[m_Context.game_chain_count++] = M_GetBaseGameID();
    }
}

// Returns the games folder of the user data root, or nullptr when it is the
// games folder of the ship root, as in a portable install.
static const char *M_GetUserGamesDir(void)
{
    const char *const dir = m_Context.games_dir;
    if (dir == nullptr || strcmp(dir, m_Context.ship_dir_games) == 0) {
        return nullptr;
    }
    return dir;
}

static void M_MountGameDir(
    VFS *const vfs, const char *const games_dir, const char *const id,
    const int32_t priority)
{
    if (games_dir == nullptr) {
        return;
    }
    char *const dir = M_JoinPath(games_dir, id);
    if (FS_DirExists(dir)) {
        Result_Absorb(Vfs_MountDir(vfs, "", dir, priority));
    }
    Memory_Free(dir);
}

// Mounts the folder of the game id from the ship root and the user data root
// at one priority. Later mounts win at one priority, so the user data root
// goes last and its files win.
static void M_MountGame(
    VFS *const vfs, const char *const id, const int32_t priority)
{
    M_MountGameDir(vfs, m_Context.ship_dir_games, id, priority);
    M_MountGameDir(vfs, M_GetUserGamesDir(), id, priority);
}

static bool M_HasName(const VECTOR *const names, const char *const name)
{
    for (int32_t i = 0; i < names->count; i++) {
        if (strcmp(*(char **)Vector_Get(names, i), name) == 0) {
            return true;
        }
    }
    return false;
}

static void M_ListGamesIn(VECTOR *const result, const char *const games_dir)
{
    FS_DIR *const dir =
        games_dir != nullptr ? FS_OpenDirectory(games_dir) : nullptr;
    if (dir == nullptr) {
        return;
    }
    const char *name;
    while ((name = FS_ReadDirectory(dir)) != nullptr) {
        if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0
            || M_HasName(result, name)) {
            continue;
        }
        char *const copy = Memory_DupStr(name);
        Vector_Add(result, &copy);
    }
    FS_CloseDirectory(dir);
}

static void M_MountDir(
    const char *const mount_at, const char *const path, const int32_t priority)
{
    if (path != nullptr && FS_DirExists(path)) {
        SHOULD(Vfs_MountDir(m_Vfs, mount_at, path, priority));
    }
}

// Mounts a user directory that the game writes to. The priority keeps the
// files of the user above the folders of the same name in a game or a mod.
static void M_MountUserDir(const char *const mount_at, const char *const path)
{
    if (path != nullptr) {
        SHOULD(Vfs_MountWritableDir(m_Vfs, mount_at, path, M_FIXED_PRIORITY));
    }
}

// Mounts a read-only directory at a fixed tree path, above the games and the
// mods.
static void M_MountFixedDir(const char *const mount_at, const char *const path)
{
    M_MountDir(mount_at, path, M_FIXED_PRIORITY);
}

// Logs each file of the directory at disk_dir that another layer replaces.
// The tree path of a file is prefix and its path below disk_dir.
static void M_ReportReplaced(
    const char *const disk_dir, const char *const prefix)
{
    FS_DIR *const dir = FS_OpenDirectory(disk_dir);
    if (dir == nullptr) {
        return;
    }
    VECTOR *const names = Vector_Create(sizeof(char *));
    const char *name = nullptr;
    while ((name = FS_ReadDirectory(dir)) != nullptr) {
        if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) {
            continue;
        }
        char *const copy = Memory_DupStr(name);
        Vector_Add(names, &copy);
    }
    FS_CloseDirectory(dir);

    for (int32_t i = 0; i < names->count; i++) {
        char *const entry = *(char **)Vector_Get(names, i);
        char *const disk = M_JoinPath(disk_dir, entry);
        char *const tree = String_Format("%s/%s", prefix, entry);
        if (FS_DirExists(disk)) {
            M_ReportReplaced(disk, tree);
        } else {
            VECTOR *const found = Vfs_LocateAllFrom(m_Vfs, tree);
            if (found != nullptr && found->count > 1) {
                LOG_INFO(
                    "%s is replaced by %s", *(char **)Vector_Get(found, 1),
                    *(char **)Vector_Get(found, 0));
            }
            for (int32_t j = 0; found != nullptr && j < found->count; j++) {
                Memory_Free(*(char **)Vector_Get(found, j));
            }
            Vector_Free(found);
        }
        Memory_Free(tree);
        Memory_Free(disk);
        Memory_Free(entry);
    }
    Vector_Free(names);
}

// Mounts the mods of the ship root, then of the user data root, over the
// games.
static void M_MountMods(void)
{
    if (m_Context.args == nullptr || m_Context.args->startup.game == nullptr) {
        return;
    }
    const char *dirs[2];
    int32_t count = 0;
    dirs[count++] = M_JoinPath(m_Context.ship_dir, MOUNT_MODS);
    char *const data_dir = m_Context.games_dir != nullptr
        ? FS_GetParentDirectory(m_Context.games_dir)
        : nullptr;
    char *const user_mods =
        data_dir != nullptr ? M_JoinPath(data_dir, MOUNT_MODS) : nullptr;
    if (user_mods != nullptr && strcmp(user_mods, dirs[0]) != 0) {
        dirs[count++] = user_mods;
    }
    GameMods_Mount(
        m_Vfs, dirs, count, m_Context.args->startup.game->engine_version,
        m_Context.game_chain_count + 1);
    Memory_Free((char *)dirs[0]);
    Memory_Free(user_mods);
    Memory_Free(data_dir);
}

// Mounts the level file that the command line names at the tree path that
// the direct-level game of its engine reads, and the Lua script of the same
// name beside it as the script of that level.
static void M_MountDirectLevel(void)
{
    const char *const level = m_Context.args != nullptr
        ? m_Context.args->startup.level_request.path
        : nullptr;
    if (level == nullptr) {
        return;
    }
    const char *tree_path = nullptr;
    switch (m_Context.args->startup.engine_version) {
    case 1:
        tree_path = "levels/direct.phd";
        break;
    case 2:
    case 3:
        tree_path = "levels/direct.tr2";
        break;
    case 4:
        tree_path = "levels/direct.tr4";
        break;
    default:
        return;
    }
    SHOULD(Vfs_MountFile(m_Vfs, tree_path, level, M_FIXED_PRIORITY));

    const char *const base_name = FS_GetBaseName(level);
    const char *const extension = strrchr(base_name, '.');
    if (extension == nullptr) {
        return;
    }
    char *const script =
        String_Format("%.*s.lua", (int)(extension - level), level);
    if (FS_Exists(script)) {
        SHOULD(Vfs_MountFile(
            m_Vfs, "scripts/direct.lua", script, M_FIXED_PRIORITY));
    }
    Memory_Free(script);
}

// Mounts the layers of the tree from the lowest to the highest: the cfg
// folder of the engine, then the game chain with each game over the one it
// extends, all at the root. The user directories, including the
// configuration folder at cfg/, every game folder below games/ and the
// level file that the command line names go above all of them.
static void M_MountLayers(void)
{
    m_Vfs = Vfs_GetGameTree();
    char *const engine_cfg_dir = M_JoinPath(m_Context.ship_dir, MOUNT_CFG);
    if (m_Context.config_dir != nullptr
        && strcmp(m_Context.config_dir, engine_cfg_dir) == 0) {
        // Keeps a portable cfg folder at the lowest priority, so that a game
        // still replaces the files that the engine ships.
        SHOULD(Vfs_MountWritableDir(m_Vfs, MOUNT_CFG, engine_cfg_dir, 0));
    } else {
        M_MountDir(MOUNT_CFG, engine_cfg_dir, 0);
        M_MountUserDir(MOUNT_CFG, m_Context.config_dir);
    }
    char *const engine_lua_dir = M_JoinPath(m_Context.ship_dir, MOUNT_LUA);
    M_MountDir(MOUNT_LUA, engine_lua_dir, 0);
    Memory_Free(engine_lua_dir);
    M_MountUserDir(MOUNT_CACHE, m_Context.cache_dir);
    M_MountUserDir(MOUNT_SAVES, m_Context.saves_dir);
    M_MountUserDir(MOUNT_SCREENSHOTS, m_Context.screenshots_dir);
    M_MountFixedDir(MOUNT_GAMES, m_Context.ship_dir_games);
    M_MountFixedDir(MOUNT_GAMES, M_GetUserGamesDir());
    M_MountDirectLevel();

    for (int32_t i = m_Context.game_chain_count - 1; i >= 0; i--) {
        M_MountGame(
            m_Vfs, m_Context.game_chain[i], m_Context.game_chain_count - i);
    }

    M_MountMods();

    M_ReportReplaced(engine_cfg_dir, MOUNT_CFG);
    Memory_Free(engine_cfg_dir);
    Vfs_LogMounts(m_Vfs);
}

__attribute__((destructor)) static void M_Shutdown(void)
{
    Memory_FreePointer(&m_Context.trx_dir);
    Memory_FreePointer(&m_Context.ship_dir);
    Memory_FreePointer(&m_Context.ship_dir_games);
    Memory_FreePointer(&m_Context.log_dir);
    Memory_FreePointer(&m_Context.config_dir);
    Memory_FreePointer(&m_Context.cache_dir);
    Memory_FreePointer(&m_Context.games_dir);
    Memory_FreePointer(&m_Context.screenshots_dir);
    Memory_FreePointer(&m_Context.saves_dir);
    GameMods_Shutdown();
    Vfs_ClearGameTree();
    m_Vfs = nullptr;
    m_Context.args = nullptr;
    m_Context.extends_chain_count = 0;
    m_Context.game_chain_count = 0;
    m_Context.inited = false;
}

static void M_ReplaceDir(char **const target, const char *const env_name)
{
    const char *const env = getenv(env_name);
    if (env != nullptr && !String_IsEmpty(env)) {
        Memory_FreePointer(target);
        *target = Memory_DupStr(env);
        M_TrimTrailingSeparators(*target);
    }
}

static const char *M_EnvOrNull(const char *const name)
{
    const char *const env = getenv(name);
    return env != nullptr && !String_IsEmpty(env) ? env : nullptr;
}

static bool M_CanCreateFile(const char *const dir)
{
    char *const path = M_JoinPath(dir, M_PROBE_NAME);
    FILE *const fp = fopen(path, "wb");
    const bool result = fp != nullptr;
    if (fp != nullptr) {
        fclose(fp);
        remove(path);
    }
    Memory_Free(path);
    return result;
}

// Returns <variable>/trx, or <home>/<default_below_home>/trx when the
// variable is unset or relative, or nullptr when neither is usable.
static char *M_GetXdgDir(
    const char *const variable, const char *const home,
    const char *const default_below_home)
{
    const char *const value = M_EnvOrNull(variable);
    if (value != nullptr && FS_IsAbsolute(value)) {
        return String_Format("%s/trx", value);
    }
    if (home != nullptr && FS_IsAbsolute(home)) {
        return String_Format("%s/%s/trx", home, default_below_home);
    }
    return nullptr;
}

static void M_SetPortableDirs(const char *const base_dir, char **const data_dir)
{
    *data_dir = Memory_DupStr(base_dir);
    m_Context.config_dir = M_JoinPath(base_dir, MOUNT_CFG);
    m_Context.cache_dir = M_JoinPath(base_dir, MOUNT_CACHE);
    m_Context.log_dir = Memory_DupStr(base_dir);
}

// Puts the user directories in the per-user folder of the platform, or in the
// XDG directories when the platform has none. Returns false and sets nothing
// when there is no home directory to use.
static bool M_SetUserDirs(char **const data_dir)
{
    const char *const pref_dir = m_Platform.pref_dir;
    if (pref_dir != nullptr) {
        *data_dir = Memory_DupStr(pref_dir);
        m_Context.config_dir = M_JoinPath(pref_dir, MOUNT_CFG);
        m_Context.cache_dir = M_JoinPath(pref_dir, MOUNT_CACHE);
        m_Context.log_dir = Memory_DupStr(pref_dir);
        return true;
    }

    const char *const home = M_EnvOrNull("HOME");
    *data_dir = M_GetXdgDir("XDG_DATA_HOME", home, ".local/share");
    m_Context.config_dir = M_GetXdgDir("XDG_CONFIG_HOME", home, ".config");
    m_Context.cache_dir = M_GetXdgDir("XDG_CACHE_HOME", home, ".cache");
    m_Context.log_dir = M_GetXdgDir("XDG_STATE_HOME", home, ".local/state");
    if (*data_dir != nullptr && m_Context.config_dir != nullptr
        && m_Context.cache_dir != nullptr && m_Context.log_dir != nullptr) {
        return true;
    }
    Memory_FreePointer(data_dir);
    Memory_FreePointer(&m_Context.config_dir);
    Memory_FreePointer(&m_Context.cache_dir);
    Memory_FreePointer(&m_Context.log_dir);
    return false;
}

// Works out the directories of the install. The ship root is the base
// directory. The install is portable when the game can create a file in
// <base>/cfg. A portable install keeps every directory in the base directory;
// any other install keeps them in the user directories. The TRX_*_DIR
// environment variables then replace single directories.
static void M_DetectInstall(void)
{
    const char *const base_dir = m_Context.trx_dir;
    char *const base_cfg = M_JoinPath(base_dir, MOUNT_CFG);
    const bool portable = FS_DirExists(base_cfg) && M_CanCreateFile(base_cfg);
    Memory_Free(base_cfg);

    m_Context.ship_dir = Memory_DupStr(base_dir);
    m_Context.ship_dir_games = M_JoinPath(m_Context.ship_dir, MOUNT_GAMES);

    char *data_dir = nullptr;
    if (portable || !M_SetUserDirs(&data_dir)) {
        M_SetPortableDirs(base_dir, &data_dir);
    }
    m_Context.games_dir = M_JoinPath(data_dir, MOUNT_GAMES);
    m_Context.saves_dir = M_JoinPath(data_dir, MOUNT_SAVES);
    m_Context.screenshots_dir = M_JoinPath(data_dir, MOUNT_SCREENSHOTS);
    Memory_Free(data_dir);

    M_ReplaceDir(&m_Context.config_dir, "TRX_CONFIG_DIR");
    M_ReplaceDir(&m_Context.cache_dir, "TRX_CACHE_DIR");
    M_ReplaceDir(&m_Context.games_dir, "TRX_GAMES_DIR");
    M_ReplaceDir(&m_Context.screenshots_dir, "TRX_SCREENSHOTS_DIR");
    M_ReplaceDir(&m_Context.saves_dir, "TRX_SAVES_DIR");
    M_ReplaceDir(&m_Context.log_dir, "TRX_LOG_DIR");

    LOG_INFO(
        "Install: %s, ship root %s", portable ? "portable" : "platform",
        m_Context.ship_dir);
}

static char *M_DupDir(const char *const dir)
{
    if (dir == nullptr || String_IsEmpty(dir)) {
        return nullptr;
    }
    char *const result = Memory_DupStr(dir);
    M_TrimTrailingSeparators(result);
    return result;
}

__attribute__((destructor)) static void M_FreePlatformDirs(void)
{
    Memory_FreePointer(&m_Platform.base_dir);
    Memory_FreePointer(&m_Platform.pref_dir);
}

void GamePath_SetPlatformDirs(
    const char *const base_dir, const char *const pref_dir)
{
    M_FreePlatformDirs();
    m_Platform.base_dir = M_DupDir(base_dir);
    m_Platform.pref_dir = M_DupDir(pref_dir);
    m_Context.inited = false;
}

void GamePath_Init(const SHELL_ARGS *const args)
{
    M_Shutdown();

    m_Context.args = args;

    const char *trx_dir = M_EnvOrNull("TRX_DIR");
    if (trx_dir == nullptr) {
        trx_dir = m_Platform.base_dir != nullptr ? m_Platform.base_dir : ".";
    }
    m_Context.trx_dir = M_DupDir(trx_dir);

    M_DetectInstall();

    M_BuildExtendsChain(args);
    M_BuildGameChain();
    M_MountLayers();
    m_Context.inited = true;
}

VECTOR *GamePath_ListGames(void)
{
    if (!m_Context.inited) {
        GamePath_Init(m_Context.args);
    }
    VECTOR *const result = Vector_Create(sizeof(char *));
    M_ListGamesIn(result, M_GetUserGamesDir());
    M_ListGamesIn(result, m_Context.ship_dir_games);
    return result;
}

void GamePath_Refresh(void)
{
    if (!m_Context.inited) {
        return;
    }
    Vfs_Refresh(m_Vfs);
}

const char *GamePath_GetLogDir(void)
{
    if (!m_Context.inited) {
        GamePath_Init(m_Context.args);
    }
    return m_Context.log_dir;
}

const char *GamePath_GetShipDir(void)
{
    if (!m_Context.inited) {
        GamePath_Init(m_Context.args);
    }
    return m_Context.ship_dir;
}

const char *const *GamePath_GetGameChain(int32_t *const count)
{
    if (!m_Context.inited) {
        GamePath_Init(m_Context.args);
    }
    *count = m_Context.game_chain_count;
    return m_Context.game_chain;
}
