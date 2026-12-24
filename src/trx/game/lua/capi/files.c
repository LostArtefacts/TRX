#include <trx/core/file.h>
#include <trx/core/memory.h>
#include <trx/core/result.h>
#include <trx/core/vector.h>
#include <trx/core/vfs.h>
#include <trx/game/lua/registry.h>
#include <trx/game/lua/utils/module.h>

#include <lauxlib.h>
#include <string.h>

// Returns the path of arg when it names a place in the virtual filesystem:
// relative, with forward slashes and no `..` segment.
static const char *M_CheckTreePath(lua_State *const L, const int arg)
{
    const char *const path = luaL_checkstring(L, arg);
    bool bad = path[0] == '/' || strchr(path, '\\') != nullptr
        || strchr(path, ':') != nullptr;
    for (const char *p = path; !bad && *p != '\0'; p++) {
        const bool at_start = p == path || p[-1] == '/';
        bad = at_start && p[0] == '.' && p[1] == '.'
            && (p[2] == '/' || p[2] == '\0');
    }
    if (bad) {
        luaL_argerror(L, arg, "a file is named with a relative path");
    }
    return path;
}

// trxc.files.exists(path: string): boolean
static int M_L_Exists(lua_State *const L)
{
    lua_pushboolean(L, Vfs_Exists(M_CheckTreePath(L, 1)));
    return 1;
}

// trxc.files.read(path: string): string?
static int M_L_Read(lua_State *const L)
{
    const char *const path = M_CheckTreePath(L, 1);
    if (!Vfs_Exists(path)) {
        lua_pushnil(L);
        return 1;
    }
    char *data = nullptr;
    size_t size = 0;
    RESULT result = Vfs_Load(path, &data, &size);
    if (!IS_OK(result)) {
        lua_pushstring(L, result.msg != nullptr ? result.msg : "cannot read");
        IGNORE(result);
        return lua_error(L);
    }
    lua_pushlstring(L, data, size);
    Memory_FreePointer(&data);
    return 1;
}

// trxc.files.list(path: string): string[]?
static int M_L_List(lua_State *const L)
{
    VECTOR *const entries = Vfs_List(M_CheckTreePath(L, 1));
    if (entries == nullptr) {
        lua_pushnil(L);
        return 1;
    }
    lua_newtable(L);
    int32_t count = 0;
    for (int32_t i = 0; i < entries->count; i++) {
        const VFS_ENTRY *const entry = Vector_Get(entries, i);
        if (!entry->is_dir) {
            lua_pushstring(L, entry->name);
            lua_rawseti(L, -2, ++count);
        }
    }
    Vfs_FreeListing(entries);
    return 1;
}

// trxc.files.write(path: string, text: string)
static int M_L_Write(lua_State *const L)
{
    const char *const path = M_CheckTreePath(L, 1);
    size_t size = 0;
    const char *const text = luaL_checklstring(L, 2, &size);
    TRX_FILE *file = nullptr;
    RESULT result = Vfs_OpenWritable(path, FILE_OPEN_WRITE, &file);
    if (!IS_OK(result)) {
        lua_pushstring(L, result.msg != nullptr ? result.msg : "cannot write");
        IGNORE(result);
        return lua_error(L);
    }
    File_WriteData(file, text, size);
    File_Close(file);
    return 0;
}

// trxc.files.is_writable(path: string): boolean
static int M_L_IsWritable(lua_State *const L)
{
    lua_pushboolean(L, Vfs_IsWritable(M_CheckTreePath(L, 1)));
    return 1;
}

// clang-format off
static const luaL_Reg m_Module[] = {
    { "exists", M_L_Exists },
    { "read", M_L_Read },
    { "list", M_L_List },
    { "write", M_L_Write },
    { "is_writable", M_L_IsWritable },
    { nullptr, nullptr },
};
// clang-format on

static void M_Create(lua_State *const L)
{
    LUA_RegisterModule(L, "files", m_Module);
}

REGISTER_LUA_CAPI(.create = M_Create)
