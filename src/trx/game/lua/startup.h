#pragma once

#include <trx/core/result.h>

// Runs the loose scripts of lua/startup in name order, then the init.lua of
// each subdirectory. The folder is merged over every layer, so a layer adds
// scripts to it, and one that has a script of the same name replaces it. Then
// runs the same scripts of each mod that is switched on, mod by mod, from the
// mod alone and with the Mod object as the one argument, so that two mods can
// hold a script of the same name. A mod's script does not run a second time
// from the merged folder. The first script that fails stops the rest and
// reports failure.
RESULT LUA_RunStartupScripts(void);

// Return the directory of the running script, or null for a loose script. The
// string remains valid until the script returns.
const char *LUA_GetStartupScriptDir(void);
