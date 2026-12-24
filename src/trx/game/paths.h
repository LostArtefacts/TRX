#pragma once

#include <trx/core/result.h>
#include <trx/core/vector.h>
#include <trx/core/vfs.h>
#include <trx/game/shell/args.h>

// Game path module.
// Finds the install, builds the game list, and mounts the game tree in the
// order of the mod chain. Files in that tree are read through core/vfs.h and
// named by their tree path, such as levels/level1.phd.

// The top folders of the game tree, each a mount point. A tree path below
// one is spelled by concatenation, such as MOUNT_CFG "/shell.json5".
#define MOUNT_CFG "cfg"
#define MOUNT_LUA "lua"
#define MOUNT_CACHE "cache"
#define MOUNT_SAVES "saves"
#define MOUNT_SCREENSHOTS "screenshots"
#define MOUNT_GAMES "games"

// The extensions that Vfs_FindExt tries for videos and images, in order, in
// place of the extension of the path it is given.
extern const char *g_GamePathFmvExtensions[];
extern const char *g_GamePathImageExtensions[];

// Sets the two folders that the platform reports: the directory of the
// executable, and the per-user folder for TRX files. A pref_dir of nullptr
// puts the user directories in the XDG directories instead. The TRX_DIR
// environment variable replaces base_dir.
void GamePath_SetPlatformDirs(const char *base_dir, const char *pref_dir);

// Initialize resolver state from shell args and environment variables.
// Safe to call multiple times; later calls refresh context-derived values.
void GamePath_Init(const SHELL_ARGS *args);

// Returns the name of every game folder in the data roots, each once, as a
// vector of char *. The caller frees each string and the vector.
VECTOR *GamePath_ListGames(void);

// Rescans the game tree, so that later lookups see files added or removed on
// disk since.
void GamePath_Refresh(void);

// Returns the directory that holds TRX.log. The log opens before the game
// tree is mounted, so it is written to disk directly.
const char *GamePath_GetLogDir(void);

// Returns the ship root, the read-only directory that holds what the release
// ships.
const char *GamePath_GetShipDir(void);

// Returns the IDs of the games mounted in the game tree, from the highest
// layer to the lowest, and sets *count to their number. A mod that stands
// alone still has the layer of its base game. The array stays valid until the
// next GamePath_Init.
const char *const *GamePath_GetGameChain(int32_t *count);

// Temporary names of the old resolver, kept until every caller reads the
// game tree. Each one looks up a tree path and returns the disk path of the
// file that the tree finds there.
typedef enum {
    GAME_PATH_SHIP_DIR,
    GAME_PATH_GAMES_DIR,
    GAME_PATH_CONFIG_DIR,
    GAME_PATH_CACHE_DIR,
    GAME_PATH_SAVES_DIR,
    GAME_PATH_SCREENSHOTS_DIR,
    GAME_PATH_LOG_DIR,
} GAME_PATH;

const char *GamePath_Get(GAME_PATH path);
#define GAME_PATH_TRX_DIR GAME_PATH_SHIP_DIR
#define GAME_PATH_LEGACY_SAVES_DIR GAME_PATH_SAVES_DIR

// clang-format off
#define GAME_PATH_DIR_LIST(X)                                                  \
    X(TRX_DIR,          trx_dir,          "%trx_dir%")                         \
    X(CONFIG_DIR,       config_dir,       "%config_dir%")                      \
    X(CACHE_DIR,        cache_dir,        "%cache_dir%")                      \
    X(GAMES_DIR,        games_dir,        "%games_dir%")                       \
    X(SCREENSHOTS_DIR,  screenshots_dir,  "%screenshots_dir%")                 \
    X(SAVES_DIR,        saves_dir,        "%saves_dir%")                       \
    X(LEGACY_SAVES_DIR, legacy_saves_dir, "%legacy_saves_dir%")                                                            \
    // clang-format on

typedef enum {
    GAME_DYNAMIC_PATH_COMMON_CONFIG,
    GAME_DYNAMIC_PATH_CATALOG,
    GAME_DYNAMIC_PATH_GAMEFLOW_FILE,
    GAME_DYNAMIC_PATH_SHADER_FILE,
    GAME_DYNAMIC_PATH_FMV_FILE,
    GAME_DYNAMIC_PATH_LEVEL_FILE,
    GAME_DYNAMIC_PATH_SHARED_LEVEL_FILE,
    GAME_DYNAMIC_PATH_IMAGE_FILE,
    GAME_DYNAMIC_PATH_INJECTION_FILE,
    // A level's script, in the scripts/ of the game the level belongs to and
    // nowhere else. A game that extends another brings its own: a level of the
    // base game is not the same level once an expansion has changed what is in
    // it.
    GAME_DYNAMIC_PATH_LEVEL_SCRIPT_FILE,
    // A game's _game.lua, falling back to the game it extends: an expansion
    // with nothing of its own to set up runs the script of the game it sits on
    // top of.
    GAME_DYNAMIC_PATH_GAME_SCRIPT_FILE,
    // The two a script is required from, each naming one modules/ directory
    // and falling back nowhere. A required name carries the directory it lives
    // in, so there is nothing to choose between: a game named as it sits in
    // games/, or the pool beside the engine. Neither reaches scripts/, which
    // holds what the engine runs.
    GAME_DYNAMIC_PATH_GAME_MODULE_FILE,
    GAME_DYNAMIC_PATH_COMMON_MODULE_FILE,
    GAME_DYNAMIC_PATH_STARTUP_SCRIPT_DIR,
    GAME_DYNAMIC_PATH_SFX_FILE,
    GAME_DYNAMIC_PATH_CDAUDIO_FILE,
    GAME_DYNAMIC_PATH_MUSIC_DIR,
    GAME_DYNAMIC_PATH_SCREENSHOT_WRITE_FILE,
    GAME_DYNAMIC_PATH_NUMBER_OF,
} GAME_DYNAMIC_PATH;

// Expand `%token%` variables in an arbitrary string.
// Returns an owning string; caller must free.
char *GamePath_ExpandVars(const char *in);

// Join static root and relative path.
// Returns an owning string; caller must free.
char *GamePath_Join(GAME_PATH path, const char *rel);

// Resolve with policy fallback and existence checks.
// Returns nullptr on miss; does not log.
const char *GamePath_PeekResolve(GAME_DYNAMIC_PATH path, const char *rel);
// Same as GamePath_PeekResolve, but logs an error on miss.
const char *GamePath_TryResolve(GAME_DYNAMIC_PATH path, const char *rel);
// Same as GamePath_PeekResolve, but terminates the game on miss.
// Works out where a path names a file, reporting one that names nothing.
RESULT GamePath_Resolve(
    GAME_DYNAMIC_PATH path, const char *rel, const char **out_path);

// Resolve and check whether the file exists.
bool GamePath_Exists(GAME_DYNAMIC_PATH path, const char *rel);

// The directories a dynamic path looks in that exist, most preferred first, as
// a vector of owning strings. The caller frees each string and the vector.
VECTOR *GamePath_GetSearchDirs(GAME_DYNAMIC_PATH path);

// Returns the disk path of every file in the folder dir that a resolve of path
// finds, sorted by name, with each name once. The folder is merged over every
// place the resolve searches, and a name in several of them takes the file the
// resolve returns. Returns nullptr for a kind that the VFS does not read. The
// caller frees each string and the vector.
VECTOR *GamePath_ResolveAll(GAME_DYNAMIC_PATH path, const char *dir);

// Guess file extension (e.g. ".mp4" vs ".rpl") with case-aware resolver cache.
// Returns an owning canonical path or nullptr if no candidate exists; caller
// must free.
char *GamePath_GuessExtension(const char *path, const char **extensions);

// Resolve every path component without regard to case. Return an owning path,
// or nullptr if the path does not exist. The caller must free the result.
char *GamePath_ResolveCase(const char *path);
