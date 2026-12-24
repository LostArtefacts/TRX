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
#include <trx/game/shell/common.h>
#include <trx/game/shell/mod.h>
#include <trx/version.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define M_MAX_MOD_CHAIN 8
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
    const char *mod_chain[M_MAX_MOD_CHAIN];
    int32_t mod_chain_count;
    const char *game_chain[M_MAX_MOD_CHAIN + 1];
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
static VECTOR *m_ShimResults = nullptr;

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

// Returns the name in dir that matches name, preferring an exact match to one
// that differs only in case, or nullptr. The caller frees the result.
static char *M_FindDirEntry(const char *const dir, const char *const name)
{
    FS_DIR *const d = FS_OpenDirectory(dir);
    if (d == nullptr) {
        return nullptr;
    }
    char *found = nullptr;
    const char *entry = nullptr;
    while ((entry = FS_ReadDirectory(d)) != nullptr) {
        if (strcmp(entry, name) == 0) {
            Memory_FreePointer(&found);
            found = Memory_DupStr(entry);
            break;
        }
        if (found == nullptr && String_Equivalent(entry, name)) {
            found = Memory_DupStr(entry);
        }
    }
    FS_CloseDirectory(d);
    return found;
}

static char *M_ResolveCasePath(const char *const path)
{
    if (path == nullptr || String_IsEmpty(path)) {
        return nullptr;
    }
    char *path_copy = Memory_DupStr(path);
    char *path_piece = path_copy;
    char *current_path = Memory_Alloc(strlen(path) + 2);

    if (path_copy[0] == '/') {
        strcpy(current_path, "/");
        path_piece++;
    } else if (strstr(path_copy, ":\\") || strstr(path_copy, ":/")) {
        strcpy(current_path, path_copy);
        char *drive_sep = strstr(current_path, ":\\");
        if (drive_sep == nullptr) {
            drive_sep = strstr(current_path, ":/");
        }
        ASSERT(drive_sep != nullptr);
        drive_sep[2] = '\0';
        path_piece += 3;
    } else {
        strcpy(current_path, ".");
    }

    while (path_piece != nullptr) {
        char *delim = strpbrk(path_piece, "/\\");
        if (delim != nullptr) {
            *delim = '\0';
        }

        if (path_piece[0] == '\0') {
            if (delim != nullptr) {
                path_piece = delim + 1;
                continue;
            }
            break;
        }

        char *const resolved_piece = M_FindDirEntry(current_path, path_piece);
        if (resolved_piece == nullptr) {
            Memory_FreePointer(&path_copy);
            Memory_FreePointer(&current_path);
            return nullptr;
        }
        char *next = M_JoinPath(current_path, resolved_piece);
        Memory_Free(resolved_piece);
        Memory_FreePointer(&current_path);
        current_path = next;

        if (delim != nullptr) {
            path_piece = delim + 1;
        } else {
            break;
        }
    }

    Memory_FreePointer(&path_copy);
    return current_path;
}

static const char *M_GetCurrentModID(void)
{
    if (m_Context.mod_chain_count > 0) {
        return m_Context.mod_chain[0];
    }
    if (m_Context.args != nullptr && m_Context.args->startup.mod != nullptr) {
        return m_Context.args->startup.mod->name;
    }
    return nullptr;
}

static char *M_GetModDir(const char *const mod_id)
{
    if (mod_id == nullptr || String_IsEmpty(mod_id)
        || m_Context.games_dir == nullptr) {
        return nullptr;
    }
    return M_JoinPath(m_Context.games_dir, mod_id);
}

static char *M_GetCurrentModDir(void)
{
    return M_GetModDir(M_GetCurrentModID());
}

static const char *M_GetBaseModID(void)
{
    if (m_Context.mod_chain_count > 1) {
        return m_Context.mod_chain[1];
    }
    if (m_Context.args != nullptr && m_Context.args->startup.mod != nullptr) {
        return m_Context.args->startup.mod->base_mod;
    }
    return nullptr;
}

static char *M_GetBaseModDir(void)
{
    return M_GetModDir(M_GetBaseModID());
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

static void M_BuildModChain(const SHELL_ARGS *const args)
{
    m_Context.mod_chain_count = 0;
    if (args == nullptr || args->startup.mod == nullptr) {
        return;
    }

    const SHELL_MOD *mod = args->startup.mod;
    while (mod != nullptr && m_Context.mod_chain_count < M_MAX_MOD_CHAIN) {
        for (int32_t i = 0; i < m_Context.mod_chain_count; i++) {
            if (strcmp(m_Context.mod_chain[i], mod->name) == 0) {
                LOG_WARNING(
                    "Mod chain cycle detected at '%s'; stopping traversal",
                    mod->name);
                return;
            }
        }
        m_Context.mod_chain[m_Context.mod_chain_count++] = mod->name;
        if (mod->base_mod == nullptr) {
            break;
        }
        mod = Shell_GetModByName(mod->base_mod);
        if (mod == nullptr) {
            break;
        }
    }
    if (mod != nullptr && m_Context.mod_chain_count == M_MAX_MOD_CHAIN) {
        LOG_WARNING(
            "Mod chain truncated at %d entries; remaining base_mod links will "
            "be ignored",
            M_MAX_MOD_CHAIN);
    }
}

// Lists the games of the mod chain. A mod that stands alone also gets the base
// game that it names, even when the mod chain does not list that game, so that
// the mod still reads the files of its base game.
static void M_BuildGameChain(void)
{
    m_Context.game_chain_count = 0;
    for (int32_t i = 0; i < m_Context.mod_chain_count; i++) {
        m_Context.game_chain[m_Context.game_chain_count++] =
            m_Context.mod_chain[i];
    }
    if (m_Context.mod_chain_count == 1 && M_GetBaseModID() != nullptr) {
        m_Context.game_chain[m_Context.game_chain_count++] = M_GetBaseModID();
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

// Mounts a read-only directory at a fixed tree path, above the games.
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

// Mounts the level file that the command line names at the tree path that
// the direct-level game of its engine reads.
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
}

// Mounts the layers of the tree from the lowest to the highest: the cfg
// folder of the engine, then the mod chain with each game over the one it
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
    Vfs_ClearGameTree();
    m_Vfs = nullptr;
    m_Context.args = nullptr;
    m_Context.mod_chain_count = 0;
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

static const char *M_ShimKeep(char *const path)
{
    if (path == nullptr) {
        return nullptr;
    }
    if (m_ShimResults == nullptr) {
        m_ShimResults = Vector_Create(sizeof(char *));
    }
    for (int32_t i = 0; i < m_ShimResults->count; i++) {
        const char *const kept = *(char **)Vector_Get(m_ShimResults, i);
        if (strcmp(kept, path) == 0) {
            Memory_Free(path);
            return kept;
        }
    }
    Vector_Add(m_ShimResults, &path);
    return path;
}

static char *M_ShimLocate(
    const char *const tree_path, const char **const extensions)
{
    if (extensions == nullptr) {
        return Vfs_LocateFrom(m_Vfs, tree_path);
    }
    char *const found = Vfs_FindExtFrom(m_Vfs, tree_path, extensions);
    if (found == nullptr) {
        return nullptr;
    }
    char *const result = Vfs_LocateFrom(m_Vfs, found);
    Memory_Free(found);
    return result;
}

static char *M_ShimShipPath(const char *const dir, const char *const rel)
{
    char *const joined = rel != nullptr
        ? String_Format("%s/%s/%s", m_Context.ship_dir, dir, rel)
        : String_Format("%s/%s", m_Context.ship_dir, dir);
    char *const result = M_ResolveCasePath(joined);
    Memory_Free(joined);
    return result;
}

static void M_ShimAddDirs(VECTOR *const result, const char *const tree_dir)
{
    const char *const games_dirs[] = {
        M_GetUserGamesDir(),
        m_Context.ship_dir_games,
    };
    for (int32_t i = 0; i < m_Context.mod_chain_count; i++) {
        for (int32_t j = 0; j < 2; j++) {
            if (games_dirs[j] == nullptr) {
                continue;
            }
            char *const game_dir =
                M_JoinPath(games_dirs[j], m_Context.mod_chain[i]);
            char *const joined = M_JoinPath(game_dir, tree_dir);
            Memory_Free(game_dir);
            if (FS_DirExists(joined)) {
                Vector_Add(result, &joined);
            } else {
                Memory_Free(joined);
            }
        }
    }
}

static char *M_ShimFirstDir(const char *const tree_dir)
{
    VECTOR *const dirs = Vector_Create(sizeof(char *));
    M_ShimAddDirs(dirs, tree_dir);
    char *result = nullptr;
    for (int32_t i = 0; i < dirs->count; i++) {
        char *const dir = *(char **)Vector_Get(dirs, i);
        if (result == nullptr) {
            result = dir;
        } else {
            Memory_Free(dir);
        }
    }
    Vector_Free(dirs);
    return result;
}

static char *M_ShimFind(const GAME_DYNAMIC_PATH path, const char *const rel)
{
    const char *patterns[3] = {};
    const char **extensions = nullptr;
    switch (path) {
    case GAME_DYNAMIC_PATH_COMMON_CONFIG:
    case GAME_DYNAMIC_PATH_CATALOG:
        patterns[0] = "%s";
        patterns[1] = MOUNT_CFG "/%s";
        break;
    case GAME_DYNAMIC_PATH_GAMEFLOW_FILE:
        patterns[0] = MOUNT_GAMES "/%s/gameflow.json5";
        break;
    case GAME_DYNAMIC_PATH_SHADER_FILE:
        patterns[0] = "shaders/%s";
        patterns[1] = MOUNT_CFG "/shaders/%s";
        break;
    case GAME_DYNAMIC_PATH_FMV_FILE:
        patterns[0] = "fmv/%s";
        patterns[1] = "%s";
        extensions = g_GamePathFmvExtensions;
        break;
    case GAME_DYNAMIC_PATH_LEVEL_FILE:
        patterns[0] = "levels/%s";
        patterns[1] = "cuts/%s";
        break;
    case GAME_DYNAMIC_PATH_SHARED_LEVEL_FILE:
        patterns[0] = "levels/%s";
        break;
    case GAME_DYNAMIC_PATH_IMAGE_FILE:
        patterns[0] = "images/%s";
        patterns[1] = "%s";
        extensions = g_GamePathImageExtensions;
        break;
    case GAME_DYNAMIC_PATH_INJECTION_FILE:
        patterns[0] = "injections/%s";
        patterns[1] = "%s";
        break;
    case GAME_DYNAMIC_PATH_LEVEL_SCRIPT_FILE:
    case GAME_DYNAMIC_PATH_GAME_SCRIPT_FILE:
        patterns[0] = "scripts/%s";
        break;
    case GAME_DYNAMIC_PATH_GAME_MODULE_FILE:
        patterns[0] = MOUNT_GAMES "/%s";
        break;
    case GAME_DYNAMIC_PATH_COMMON_MODULE_FILE:
        return M_ShimShipPath("modules", rel);
    case GAME_DYNAMIC_PATH_STARTUP_SCRIPT_DIR:
        return M_ShimShipPath("scripts", nullptr);
    case GAME_DYNAMIC_PATH_SFX_FILE:
        patterns[0] = "%s";
        break;
    case GAME_DYNAMIC_PATH_CDAUDIO_FILE:
        patterns[0] = "music/%s";
        patterns[1] = "audio/%s";
        break;
    case GAME_DYNAMIC_PATH_MUSIC_DIR:
        patterns[0] = "music";
        break;
    case GAME_DYNAMIC_PATH_SCREENSHOT_WRITE_FILE:
        return String_Format("%s/%s", m_Context.screenshots_dir, rel);
    default:
        return nullptr;
    }
    for (int32_t i = 0; patterns[i] != nullptr; i++) {
        char *const tree_path = String_Format(patterns[i], rel);
        char *const result = path == GAME_DYNAMIC_PATH_MUSIC_DIR
            ? M_ShimFirstDir(tree_path)
            : M_ShimLocate(tree_path, extensions);
        Memory_Free(tree_path);
        if (result != nullptr) {
            return result;
        }
    }
    return nullptr;
}

static char *M_ShimReplace(
    const char *const in, const char *const token, const char *const value)
{
    char *result = Memory_DupStr("");
    const char *scan = in;
    const char *hit = nullptr;
    while ((hit = strstr(scan, token)) != nullptr) {
        char *const next =
            String_Format("%s%.*s%s", result, (int)(hit - scan), scan, value);
        Memory_Free(result);
        result = next;
        scan = hit + strlen(token);
    }
    char *const next = String_Format("%s%s", result, scan);
    Memory_Free(result);
    return next;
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

    M_BuildModChain(args);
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

const char *GamePath_Get(const GAME_PATH path)
{
    if (!m_Context.inited) {
        GamePath_Init(m_Context.args);
    }

    switch (path) {
    case GAME_PATH_SHIP_DIR:
        return m_Context.ship_dir;
    case GAME_PATH_GAMES_DIR:
        return m_Context.games_dir;
    case GAME_PATH_LOG_DIR:
        return m_Context.log_dir;
    case GAME_PATH_CONFIG_DIR:
        return m_Context.config_dir;
    case GAME_PATH_CACHE_DIR:
        return m_Context.cache_dir;
    case GAME_PATH_SAVES_DIR:
        return m_Context.saves_dir;
    case GAME_PATH_SCREENSHOTS_DIR:
        return m_Context.screenshots_dir;
    default:
        ASSERT_FAIL_FMT("Unknown GAME_PATH %d", path);
        return nullptr;
    }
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

char *GamePath_ExpandVars(const char *const in)
{
    if (in == nullptr) {
        return nullptr;
    }
    if (!m_Context.inited) {
        GamePath_Init(m_Context.args);
    }
    char *const mod_dir = M_GetCurrentModDir();
    char *const base_mod_dir = M_GetBaseModDir();
    const char *const mod = M_GetCurrentModID();
    const char *const base_mod = M_GetBaseModID();
    const char *const tokens[][2] = {
        { "%trx_dir%", m_Context.ship_dir },
        { "%config_dir%", m_Context.config_dir },
        { "%cache_dir%", m_Context.cache_dir },
        { "%games_dir%", m_Context.games_dir },
        { "%screenshots_dir%", m_Context.screenshots_dir },
        { "%saves_dir%", m_Context.saves_dir },
        { "%mod_dir%", mod_dir },
        { "%mod%", mod != nullptr ? mod : "" },
        { "%base_mod_dir%", base_mod_dir },
        { "%base_mod%", base_mod != nullptr ? base_mod : "" },
    };
    char *result = Memory_DupStr(in);
    for (size_t i = 0; i < ARRAY_SIZE(tokens); i++) {
        if (tokens[i][1] == nullptr) {
            continue;
        }
        char *const replaced =
            M_ShimReplace(result, tokens[i][0], tokens[i][1]);
        Memory_Free(result);
        result = replaced;
    }
    Memory_Free(base_mod_dir);
    Memory_Free(mod_dir);
    return result;
}

char *GamePath_Join(const GAME_PATH path, const char *const rel)
{
    return M_JoinPath(GamePath_Get(path), rel);
}

const char *GamePath_PeekResolve(
    const GAME_DYNAMIC_PATH path, const char *const rel)
{
    if (!m_Context.inited) {
        GamePath_Init(m_Context.args);
    }
    if (rel != nullptr && FS_IsAbsolute(rel)) {
        return rel;
    }
    return M_ShimKeep(M_ShimFind(path, rel));
}

const char *GamePath_TryResolve(
    const GAME_DYNAMIC_PATH path, const char *const rel)
{
    const char *const result = GamePath_PeekResolve(path, rel);
    if (result == nullptr) {
        LOG_ERROR("Cannot find %s", rel);
    }
    return result;
}

RESULT GamePath_Resolve(
    const GAME_DYNAMIC_PATH path, const char *const rel,
    const char **const out_path)
{
    *out_path = GamePath_PeekResolve(path, rel);
    if (*out_path == nullptr) {
        return FAIL("Cannot find %s", rel);
    }
    return OK;
}

bool GamePath_Exists(const GAME_DYNAMIC_PATH path, const char *const rel)
{
    return GamePath_PeekResolve(path, rel) != nullptr;
}

VECTOR *GamePath_GetSearchDirs(const GAME_DYNAMIC_PATH path)
{
    if (!m_Context.inited) {
        GamePath_Init(m_Context.args);
    }
    VECTOR *const result = Vector_Create(sizeof(char *));
    switch (path) {
    case GAME_DYNAMIC_PATH_FMV_FILE:
        M_ShimAddDirs(result, "fmv");
        break;
    case GAME_DYNAMIC_PATH_CDAUDIO_FILE:
        M_ShimAddDirs(result, "music");
        M_ShimAddDirs(result, "audio");
        break;
    case GAME_DYNAMIC_PATH_MUSIC_DIR:
        M_ShimAddDirs(result, "music");
        break;
    default:
        break;
    }
    return result;
}

VECTOR *GamePath_ResolveAll(const GAME_DYNAMIC_PATH path, const char *const dir)
{
    if (!m_Context.inited) {
        GamePath_Init(m_Context.args);
    }
    if (path != GAME_DYNAMIC_PATH_COMMON_CONFIG
        && path != GAME_DYNAMIC_PATH_CATALOG) {
        return nullptr;
    }
    VECTOR *const result = Vector_Create(sizeof(char *));
    VECTOR *const entries = Vfs_ListFrom(m_Vfs, dir);
    if (entries == nullptr) {
        return result;
    }
    for (int32_t i = 0; i < entries->count; i++) {
        const VFS_ENTRY *const entry = Vector_Get(entries, i);
        if (entry->is_dir) {
            continue;
        }
        char *const tree_path = String_Format("%s/%s", dir, entry->name);
        char *const located = Vfs_LocateFrom(m_Vfs, tree_path);
        Memory_Free(tree_path);
        if (located != nullptr) {
            Vector_Add(result, &located);
        }
    }
    Vfs_FreeListing(entries);
    return result;
}

char *GamePath_GuessExtension(const char *const path, const char **extensions)
{
    char *const resolved = M_ResolveCasePath(path);
    if (resolved != nullptr) {
        return resolved;
    }
    const char *const dot = strrchr(path, '.');
    const size_t stem = dot != nullptr ? (size_t)(dot - path) : strlen(path);
    for (int32_t i = 0; extensions[i] != nullptr; i++) {
        char *const candidate =
            String_Format("%.*s%s", (int)stem, path, extensions[i]);
        char *const found = M_ResolveCasePath(candidate);
        Memory_Free(candidate);
        if (found != nullptr) {
            return found;
        }
    }
    return nullptr;
}

char *GamePath_ResolveCase(const char *const path)
{
    return M_ResolveCasePath(path);
}
