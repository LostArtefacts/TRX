#include <trx/core/filesystem.h>
#include <trx/core/memory.h>
#include <trx/game/lua/registry.h>
#include <trx/game/lua/utils/module.h>

#include <lauxlib.h>

// trxc.path.parent(raw: string): string
static int M_L_Parent(lua_State *const L)
{
    char *const out = FS_GetParentDirectory(luaL_checkstring(L, 1));
    lua_pushstring(L, out != nullptr ? out : "");
    Memory_Free(out);
    return 1;
}

// trxc.path.name(raw: string): string
static int M_L_Name(lua_State *const L)
{
    const char *const out = FS_GetBaseName(luaL_checkstring(L, 1));
    lua_pushstring(L, out != nullptr ? out : "");
    return 1;
}

// trxc.path.stem(raw: string): string
static int M_L_Stem(lua_State *const L)
{
    char *const out = FS_GetStem(luaL_checkstring(L, 1));
    lua_pushstring(L, out != nullptr ? out : "");
    Memory_Free(out);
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
