#include <trx/core/memory.h>
#include <trx/game/locale/common.h>
#include <trx/game/lua/common.h>
#include <trx/game/lua/registry.h>
#include <trx/game/lua/utils/args.h>
#include <trx/game/lua/utils/module.h>
#include <trx/game/mods.h>

#include <lauxlib.h>

static bool M_CheckIndex(lua_State *const L, int32_t *const index)
{
    return LUA_CheckBoundedInt(L, 1, 0, GameMods_GetCount() - 1, index);
}

static int M_PushOwnedString(lua_State *const L, char *const text)
{
    if (text == nullptr) {
        lua_pushnil(L);
    } else {
        lua_pushstring(L, text);
        Memory_Free(text);
    }
    return 1;
}

// trxc.mods.count(): integer
static int M_L_ModCount(lua_State *const L)
{
    lua_pushinteger(L, GameMods_GetCount());
    return 1;
}

// trxc.mods.get(index: integer): { id: string, enabled: boolean, has_switch: boolean, tab: string, after: string? }?
// The index counts from 0.
static int M_L_ModGet(lua_State *const L)
{
    int32_t index;
    if (!M_CheckIndex(L, &index)) {
        lua_pushnil(L);
        return 1;
    }
    lua_createtable(L, 0, 5);
    lua_pushstring(L, GameMods_GetId(index));
    lua_setfield(L, -2, "id");
    lua_pushboolean(L, GameMods_IsEnabled(index));
    lua_setfield(L, -2, "enabled");
    lua_pushboolean(L, GameMods_HasSwitch(index));
    lua_setfield(L, -2, "has_switch");
    lua_pushstring(L, GameMods_GetTab(index));
    lua_setfield(L, -2, "tab");
    const char *const after = GameMods_GetAfter(index);
    if (after != nullptr) {
        lua_pushstring(L, after);
        lua_setfield(L, -2, "after");
    }
    return 1;
}

// trxc.mods.script_failed(index: integer): boolean?
// The index counts from 0.
static int M_L_ModScriptFailed(lua_State *const L)
{
    int32_t index;
    if (!M_CheckIndex(L, &index)) {
        lua_pushnil(L);
        return 1;
    }
    lua_pushboolean(L, GameMods_HasScriptFailed(index));
    return 1;
}

// trxc.mods.name(index: integer): string?
static int M_L_ModName(lua_State *const L)
{
    int32_t index;
    if (!M_CheckIndex(L, &index)) {
        lua_pushnil(L);
        return 1;
    }
    return M_PushOwnedString(
        L, GameMods_GetName(index, Locale_GetCode(LOCALE_ROLE_TEXT)));
}

// trxc.mods.description(index: integer): string?
static int M_L_ModDescription(lua_State *const L)
{
    int32_t index;
    if (!M_CheckIndex(L, &index)) {
        lua_pushnil(L);
        return 1;
    }
    return M_PushOwnedString(
        L, GameMods_GetDescription(index, Locale_GetCode(LOCALE_ROLE_TEXT)));
}

static const luaL_Reg m_Module[] = {
    { "count", M_L_ModCount },
    { "get", M_L_ModGet },
    { "script_failed", M_L_ModScriptFailed },
    { "name", M_L_ModName },
    { "description", M_L_ModDescription },
    { nullptr, nullptr },
};

static void M_Create(lua_State *const L)
{
    LUA_RegisterModule(L, "mods", m_Module);
}

REGISTER_LUA_CAPI(.create = M_Create)
