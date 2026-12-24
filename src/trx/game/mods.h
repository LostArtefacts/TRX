#pragma once

#include <trx/core/vfs.h>

// A mod is a folder or a zip archive in a mods folder, with a mod.txt at its
// root. A mod applies to every game, unless a game(...) call in mod.txt names
// the games it is for.

// Mounts the mods that apply to the game with engine_version at the root of
// vfs, one priority each, starting at first_priority. mods_dirs lists the mods
// folders from the ship root to the user data root, and a mod of a later
// folder wins over one of an earlier folder. Mods mount in name order. Logs
// each mod with the games it applies to, and warns about each entry that has
// no mod.txt. Returns the number of mods mounted.
int32_t GameMods_Mount(
    VFS *vfs, const char *const *mods_dirs, int32_t count,
    int32_t engine_version, int32_t first_priority);
