#pragma once

#include <trx/core/vfs.h>

// A mod is a folder or a zip archive in a mods folder, with a mod.txt at its
// root. mod.txt holds one call per line:
//
//   game(tr1)                       limits the mod to the games named
//   setting(tab=sound_misc,         places the switch on a settings tab,
//           after=audio.some_key,   below a setting of that tab
//           old=some_key)           and names the key that an older release
//                                   saved the setting under
//   setting(switch=no)              gives the mod no switch
//   requires(other_mod)             applies the mod only with the mods named
//   hidden()                        gives the mod no switch and keeps its
//                                   name out of the settings
//
// A mod applies to every game, unless a game(...) call names the games it is
// for. A call that this build does not know is left out.
//
// Each mod has one setting, mods.<id>.enabled, that switches it on or off and
// is on by default. A mod that is switched off is not mounted. The title and
// the description of the switch come from the strings files of the mod, as
// settings/mods.<id>.enabled/title and description. The switch sits in the
// gameplay_mods tab, unless a setting(...) call names another tab and the
// setting to sit below. With setting(switch=no), the mod has no switch and is
// mounted while each mod it requires applies.
//
// A mod that requires(...) another mod applies only while that mod applies.
// The log says which mod it needs and why that mod does not apply.
//
// A hidden mod has no switch. The descriptions of the switches never name
// it: a mod that requires a hidden mod which lacks a requirement names the
// mod that the hidden mod lacks instead. hidden() with a setting(...) call
// that places the switch keeps the mod hidden and leaves out the placement,
// with a warning.

// The index that functions which look up a mod return where no mod matches.
#define GAME_MOD_NONE (-1)

// Why a mod does not apply, or why a mod that another mod requires is missing.
typedef enum {
    GAME_MOD_REASON_NONE = 0,
    // No mod of the game has the id. Applies only to a missing mod.
    GAME_MOD_REASON_NOT_INSTALLED,
    // The player switched the mod off.
    GAME_MOD_REASON_SWITCHED_OFF,
    // A mod that the mod requires does not apply.
    GAME_MOD_REASON_LACKS_REQUIREMENT,
    // The mod requires itself, directly or through other mods.
    GAME_MOD_REASON_CYCLE,
    // The folder or the archive of the mod failed to mount.
    GAME_MOD_REASON_MOUNT_FAILED,
    // A startup script of the mod failed.
    GAME_MOD_REASON_SCRIPT_FAILED,
} GAME_MOD_REASON;

// A mod that another mod requires and that does not apply.
typedef struct {
    const char *id;
    // The position of the mod, or GAME_MOD_NONE where it is not installed.
    int32_t index;
    GAME_MOD_REASON reason;
} GAME_MOD_MISSING;

typedef struct {
    const char *key;
    // The key at the root of the settings file that an older release saved the
    // setting under, or nullptr.
    const char *old_key;
    bool value;
} GAME_MOD_SETTING;

// Fills in the value of the switch of each mod. The value starts as on.
typedef void (*GAME_MODS_SETTINGS_FUNC)(
    GAME_MOD_SETTING *settings, int32_t count);

// Mounts the mods that apply to the game with engine_version at the root of
// vfs, one priority each, starting at first_priority. mods_dirs lists the mods
// folders from the ship root to the user data root. Of two mods with the same
// id, the mod of the later folder wins and the other is left out, with a
// warning, even where game(...) limits the winner to another game. In one mods
// folder, the mod whose name comes later in byte order wins, so a lowercase
// letter wins over an uppercase one, and a folder wins over a zip archive of
// the same name. Mods mount in name order, each after the mods it requires.
// Logs each mod with the games it applies to, and warns about each entry that
// has no mod.txt. Returns the number of mods mounted.
int32_t GameMods_Mount(
    VFS *vfs, const char *const *mods_dirs, int32_t count,
    int32_t engine_version, int32_t first_priority);

// Sets the function that GameMods_Mount calls once, before it mounts
// anything, with the switches of the mods that apply to the game. Without
// one, every mod is on.
void GameMods_SetSettingsFunc(GAME_MODS_SETTINGS_FUNC func);

// The mods that the last GameMods_Mount found for the game, in name order,
// whether or not they are switched on. A mod's id is its folder or archive
// name in lowercase, with an underscore for each character that is not a
// letter or a digit. GameMods_GetSettingKey returns the key of the switch,
// mods.<id>.enabled, or nullptr for a mod with no switch, and
// GameMods_IsEnabled returns whether the mod is mounted.
int32_t GameMods_GetCount(void);
// Returns the index of the mod that mounts at the position, counted from 0,
// or GAME_MOD_NONE for a position past the last mod. A mod mounts after the
// mods it requires.
int32_t GameMods_GetMountIndex(int32_t order);
const char *GameMods_GetId(int32_t index);
const char *GameMods_GetSettingKey(int32_t index);
bool GameMods_IsEnabled(int32_t index);
bool GameMods_HasSwitch(int32_t index);
// Returns whether mod.txt of the mod calls hidden().
bool GameMods_IsHidden(int32_t index);

// Returns why the mod does not apply, or GAME_MOD_REASON_NONE where it
// applies. A mod in a cycle of requirements gives GAME_MOD_REASON_CYCLE, even
// where it is switched off. Any other mod that is switched off gives
// GAME_MOD_REASON_SWITCHED_OFF, even where it lacks a requirement too.
GAME_MOD_REASON GameMods_GetReason(int32_t index);

// Returns the first mod that a mod requires and that does not apply, or
// nullptr where every mod it requires applies. Where that mod is hidden and
// lacks a requirement itself, returns the mod that the hidden mod lacks in
// turn. A mod that is switched off gives its missing mod as well.
const GAME_MOD_MISSING *GameMods_GetMissing(int32_t index);

// Records that a startup script of the mod failed. GameMods_HasScriptFailed
// then returns true, and GameMods_GetReason returns
// GAME_MOD_REASON_SCRIPT_FAILED. Every mod that requires it, directly or
// through other mods, gets GAME_MOD_REASON_LACKS_REQUIREMENT, and a mod that
// is switched off and requires it names it as missing, unless an earlier
// requirement is missing already. A mod that did not apply for another reason
// keeps its reason and its missing mod. The files of these mods stay mounted.
void GameMods_MarkScriptFailed(int32_t index);
bool GameMods_HasScriptFailed(int32_t index);

// Returns the settings tab of the switch of a mod, gameplay_mods by default,
// and the setting that the switch sits below, or nullptr for none.
const char *GameMods_GetTab(int32_t index);
const char *GameMods_GetAfter(int32_t index);

// Returns a VFS that holds only the files of the mod, or nullptr while the mod
// is switched off.
VFS *GameMods_GetVfs(int32_t index);

// Returns the name of a mod in the language with the code lang, for the
// caller to free: the title of its switch, or the id where the strings files
// of the mod give none. Reads the files of the mod, whether or not it is
// switched on.
char *GameMods_GetName(int32_t index, const char *lang);

// Returns the description of the switch of a mod in the language with the
// code lang, for the caller to free, or nullptr if the strings files of the
// mod give none.
char *GameMods_GetDescription(int32_t index, const char *lang);

void GameMods_Shutdown(void);
