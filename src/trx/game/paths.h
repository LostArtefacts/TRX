#pragma once

#include <trx/core/vector.h>
#include <trx/core/vfs.h>
#include <trx/game/shell/args.h>

// Game path module.
// Finds the install, builds the game list, and mounts the game tree in the
// order of the game chain. Files in that tree are read through core/vfs.h and
// named by their tree path, such as levels/level1.phd.

// The top folders of the game tree, each a mount point. A tree path below
// one is spelled by concatenation, such as MOUNT_CFG "/shell.json5".
#define MOUNT_CFG "cfg"
#define MOUNT_LUA "lua"
#define MOUNT_CACHE "cache"
#define MOUNT_SAVES "saves"
#define MOUNT_SCREENSHOTS "screenshots"
#define MOUNT_GAMES "games"

// The folder of mods on disk, beside the games folder. Mods mount at the
// root of the tree.
#define MOUNT_MODS "mods"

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
// layer to the lowest, and sets *count to their number. A game that stands
// alone still has the layer of its base game. The array stays valid until the
// next GamePath_Init.
const char *const *GamePath_GetGameChain(int32_t *count);
