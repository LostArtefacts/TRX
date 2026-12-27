#include <trx/game/game_flow.h>
#include <trx/game/game_flow/types.h>
#include <trx/game/lua/common.h>
#include <trx/game/lua/field.h>
#include <trx/game/lua/registry.h>
#include <trx/game/lua/struct.h>
#include <trx/game/lua/utils/args.h>
#include <trx/game/lua/utils/game_flow.h>
#include <trx/game/lua/utils/module.h>
#include <trx/game/shell/common.h>
#include <trx/game/shell/game.h>

#include <lauxlib.h>

// The games are scanned once at startup and live for the whole session, so a
// handle to one never goes stale. It is addressed by its place in the list,
// which the ref carries as the handle id.

static bool M_GetCanSwitch(const void *const self, TRX_VALUE *const out)
{
    *out = (TRX_VALUE) { .type = TVT_BOOL,
                         .as_bool = Shell_CanSwitchToGame(self) };
    return true;
}

// clang-format off
static const FIELD_DESC m_Fields[] = {
    FIELD_RO(SHELL_GAME, name),
    FIELD_RO(SHELL_GAME, title),
    FIELD_RO(SHELL_GAME, type),
    FIELD_RO(SHELL_GAME, engine_version),
    FIELD_RO(SHELL_GAME, base_game),
    FIELD_RO(SHELL_GAME, is_available),
    FIELD_RO(SHELL_GAME, is_valid),
    FIELD_FN("can_switch", TVT_BOOL, M_GetCanSwitch, nullptr),
};
// clang-format on

TYPE_DEFINE(SHELL_GAME, m_Fields)

static void *M_Resolve(const LUA_STRUCT_REF *const ref)
{
    return (void *)Shell_GetGame(ref->handle.id);
}

static void M_PushGame(lua_State *const L, const int32_t index)
{
    if (Shell_GetGame(index) == nullptr) {
        lua_pushnil(L);
        return;
    }
    LUA_Struct_Push(
        L, &TYPE_SHELL_GAME, M_Resolve, (TRX_HANDLE) { .id = index });
}

// A game resolves by its place in the list, so a pointer coming from the shell
// is turned back into that index.
static void M_PushGameByPtr(lua_State *const L, const SHELL_GAME *const game)
{
    if (game == nullptr) {
        lua_pushnil(L);
        return;
    }
    for (int32_t i = 0; i < Shell_GetGameCount(); i++) {
        if (Shell_GetGame(i) == game) {
            M_PushGame(L, i);
            return;
        }
    }
    lua_pushnil(L);
}

// trxc.games.count(): integer
static int M_L_GameCount(lua_State *const L)
{
    lua_pushinteger(L, Shell_GetGameCount());
    return 1;
}

// trxc.games.get(index: integer): trx.games.Game?
// The index counts from 0.
static int M_L_GameGet(lua_State *const L)
{
    int32_t index;
    if (!LUA_CheckBoundedInt(L, 1, 0, INT32_MAX, &index)) {
        lua_pushnil(L);
        return 1;
    }
    M_PushGame(L, index);
    return 1;
}

// trxc.games.get_current(): trx.games.Game?
static int M_L_GameGetCurrent(lua_State *const L)
{
    M_PushGameByPtr(L, Shell_GetArgs()->startup.game);
    return 1;
}

static const SHELL_GAME *M_CheckGame(lua_State *const L, const int arg)
{
    if (lua_type(L, arg) == LUA_TSTRING) {
        return Shell_GetGameByName(lua_tostring(L, arg));
    }
    LUA_STRUCT_REF *const ref = LUA_Struct_CheckRef(L, arg, &TYPE_SHELL_GAME);
    return LUA_Struct_Deref(L, ref);
}

// trxc.games.can_switch(game: trx.games.Game|string): boolean
static int M_L_GameCanSwitch(lua_State *const L)
{
    lua_pushboolean(L, Shell_CanSwitchToGame(M_CheckGame(L, 1)));
    return 1;
}

// trxc.games.switch(game: trx.games.Game|string): boolean
static int M_L_GameSwitch(lua_State *const L)
{
    const SHELL_GAME *const game = M_CheckGame(L, 1);

    if (!Shell_CanSwitchToGame(game)) {
        lua_pushboolean(L, false);
        return 1;
    }

    Shell_RequestGameSwitch(game->name);
    LUA_OverrideCommand((GF_COMMAND) { .action = GF_SWITCH_GAME });
    lua_pushboolean(L, true);
    return 1;
}

static const luaL_Reg m_Module[] = {
    { "count", M_L_GameCount },
    { "get", M_L_GameGet },
    { "get_current", M_L_GameGetCurrent },
    { "can_switch", M_L_GameCanSwitch },
    { "switch", M_L_GameSwitch },
    { nullptr, nullptr },
};

static void M_Create(lua_State *const L)
{
    LUA_Struct_Register(L, &TYPE_SHELL_GAME, nullptr);
    LUA_RegisterModule(L, "games", m_Module);
}

REGISTER_LUA_CAPI(.create = M_Create)
