#pragma once

#include <trx/core/json.h>

// Works out whether the switch of a mod is on while the mods mount. current is
// what the settings file holds for the switch itself, or nullptr. settings is
// the root of the settings file and gameflow the root of the game flow, either
// of which may be nullptr. old_key names the key at the root of the settings
// file that an older release saved the switch under, or nullptr.
//
// A boolean under old_key in the enforced_config of the game flow decides.
// Otherwise a boolean in current decides, then one under old_key in the
// settings file, then default_value. Without old_key, only current and
// default_value count.
bool GameModSwitch_Resolve(
    const JSON_VALUE *current, const JSON_OBJECT *settings,
    const JSON_OBJECT *gameflow, const char *old_key, bool default_value);
