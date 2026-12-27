#pragma once

#include <trx/core/vfs.h>

// A mod is a folder or a zip archive in a mods folder, with a mod.txt at its
// root. mod.txt holds one call per line:
//
//   name("BFG9000")                 what the settings call the mod
//   name("BFG9000", lang="pl")      the same, in one language
//   description("...")              what the settings say about the mod; also
//                                   takes lang
//   option(enabled, default=true)   a setting of the mod, on or off
//   when(enabled)                   mounts the mod only while the options
//                                   named are all on
//   game(tr1)                       limits the mod to the games named
//
// A mod applies to every game, unless a game(...) call names the games it is
// for. A call that this build does not know is left out.

typedef struct {
    const char *key;
    bool default_value;
    bool value;
} GAME_MOD_SETTING;

// Declares the settings of the mods and fills in the value of each. The
// value starts as the default.
typedef void (*GAME_MODS_SETTINGS_FUNC)(
    GAME_MOD_SETTING *settings, int32_t count);

// Mounts the mods that apply to the game with engine_version at the root of
// vfs, one priority each, starting at first_priority. mods_dirs lists the mods
// folders from the ship root to the user data root, and a mod of a later
// folder wins over one of an earlier folder. Mods mount in name order. Logs
// each mod with the games it applies to, and warns about each entry that has
// no mod.txt. Returns the number of mods mounted.
int32_t GameMods_Mount(
    VFS *vfs, const char *const *mods_dirs, int32_t count,
    int32_t engine_version, int32_t first_priority);

// Sets the function that GameMods_Mount calls once, before it mounts
// anything, with the settings of the mods that apply to the game. Without
// one, every setting takes its default.
void GameMods_SetSettingsFunc(GAME_MODS_SETTINGS_FUNC func);

// The settings of the mods that the last GameMods_Mount found for the game,
// in mount order. A setting's key is mods.<mod>_<option>, the mod being its
// folder or archive name in lowercase.
int32_t GameMods_GetSettingCount(void);
const char *GameMods_GetSettingKey(int32_t index);

// Returns the title of a setting in the language with the code lang, for the
// caller to free: the mod's name, followed by the option's name where the mod
// has more than one option.
char *GameMods_GetSettingTitle(int32_t index, const char *lang);

// Returns the description of a setting's mod in the language with the code
// lang, or nullptr if mod.txt gives none.
const char *GameMods_GetSettingDescription(int32_t index, const char *lang);

void GameMods_Shutdown(void);
