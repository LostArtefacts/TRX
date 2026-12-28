#pragma once

#include <trx/config/option.h>
#include <trx/core/result.h>
#include <trx/game/game_flow/types.h>

#include <lualib.h>
#include <stdint.h>

// Result of evaluating a Lua chunk.
typedef struct {
    int32_t code; // LUA_OK, LUA_ERRSYNTAX, LUA_ERRRUN, etc.
    char *message; // Error text (nullptr if code == LUA_OK).
} LUA_RESULT;

typedef enum {
    LUA_CONTEXT_GLOBAL,
    LUA_CONTEXT_LEVEL,
    LUA_CONTEXT_NUMBER_OF,
} LUA_CONTEXT;

RESULT LUA_Init(void);
void LUA_Shutdown(void);

// Set script context: level script vs global script
LUA_CONTEXT LUA_GetScriptContext(void);
void LUA_SetScriptContext(LUA_CONTEXT context);

// Evaluate a Lua code string. Caller must free the result with LUA_FreeResult.
LUA_RESULT LUA_Eval(const char *code);

// Free the LUA eval result.
void LUA_FreeResult(LUA_RESULT *result);

// Evaluate a Lua script file. Caller must free the result with LUA_FreeResult.
LUA_RESULT LUA_EvalFile(const char *path);

// Runs a script of a mod, as LUA_EvalFile does, with one argument: the Mod
// object that trx.mods.get(mod_id) returns. name labels the script in
// messages. Caller must free the result with LUA_FreeResult.
LUA_RESULT LUA_EvalModScript(
    const char *code, size_t size, const char *name, const char *mod_id);

// Gives a game's scripts a require() of their own, in place of the one the
// standard library ships, which is gone by then along with every other way a
// script could reach the filesystem. A name carries the directory it lives in,
// so a call site says which file it means and no two directories compete:
//
//     require("tr1.my_module")     modules/my_module.lua of the layer of tr1,
//                                  or of a layer above it
//     require("common.my_module")  lua/common/my_module.lua of any layer
//
// The rest of the name spells directories the way Lua does, with dots, so
// require("tr1.my_group.my_module") reaches modules/my_group/my_module.lua.
// The module runs once, every later call handed what the first one returned.
// "trx" is reserved: the engine's own modules are the global trx table. What
// the engine runs lives in scripts/ instead, out of reach of a name.
void LUA_InstallGameRequire(lua_State *L);

// Lets go of what a level's scripts required, so the next level runs them
// again. A module a level required attached its listeners as the level's, and
// those go with the level; the module has to run for them to come back.
void LUA_DropLevelModules(void);

// Pushes what a setting holds, in the shape a script reads it as: a bool as a
// bool, a number as a number, and a color, an enum or a string as text.
void LUA_Config_PushOptionValue(lua_State *L, const CONFIG_OPTION *option);

// Makes the calls a level script's watchers are still owed, now that the level
// has its objects. Level_Initialise does this once the level is read.
void LUA_Config_FlushPendingWatchers(void);

// Applies level-script flip groups after rooms are read.
void LUA_Rooms_ApplyFlipGroups(void);
