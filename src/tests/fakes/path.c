// The string operations of the path surface, worked out for real, because
// the surface's contract rests on them.

#include <trx/game/lua/registry.h>
#include <trx/game/lua/utils/module.h>

#include <lauxlib.h>
#include <string.h>

static int M_L_Parent(lua_State *const L)
{
    const char *const path = luaL_checkstring(L, 1);
    const char *const slash = strrchr(path, '/');
    lua_pushlstring(L, path, slash != nullptr ? (size_t)(slash - path) : 0);
    return 1;
}

static const char *M_BaseName(const char *const path)
{
    const char *const slash = strrchr(path, '/');
    return slash != nullptr ? slash + 1 : path;
}

static int M_L_Name(lua_State *const L)
{
    lua_pushstring(L, M_BaseName(luaL_checkstring(L, 1)));
    return 1;
}

static int M_L_Stem(lua_State *const L)
{
    const char *const name = M_BaseName(luaL_checkstring(L, 1));
    const char *const dot = strrchr(name, '.');
    lua_pushlstring(
        L, name, dot != nullptr ? (size_t)(dot - name) : strlen(name));
    return 1;
}

// clang-format off
static const luaL_Reg m_Module[] = {
    { "parent", M_L_Parent },
    { "name", M_L_Name },
    { "stem", M_L_Stem },
    { nullptr, nullptr },
};
// clang-format on

static void M_Create(lua_State *const L)
{
    LUA_RegisterModule(L, "path", m_Module);
}

REGISTER_LUA_CAPI(.create = M_Create)
