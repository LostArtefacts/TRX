// The files of the game with no game behind them, so a test drives the real
// files surface with nothing installed. A test fills the store with the
// global fake_put_file(path, text), which stays reachable once the API is
// sealed. Scripts write below the user directories of the tree only, as in
// the game.

#include <trx/core/memory.h>
#include <trx/core/utils.h>
#include <trx/core/vector.h>
#include <trx/game/lua/registry.h>
#include <trx/game/lua/utils/module.h>
#include <trx/game/paths.h>

#include <lauxlib.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char *path;
    char *text;
} M_FILE;

static const char *const m_WritableRoots[] = {
    MOUNT_CFG "/",
    MOUNT_CACHE "/",
    MOUNT_SAVES "/",
    MOUNT_SCREENSHOTS "/",
};

static VECTOR *m_Files = nullptr;

static M_FILE *M_Find(const char *const path)
{
    for (int32_t i = 0; m_Files != nullptr && i < m_Files->count; i++) {
        M_FILE *const held = Vector_Get(m_Files, i);
        if (strcmp(held->path, path) == 0) {
            return held;
        }
    }
    return nullptr;
}

static int M_CompareNames(const void *const a, const void *const b)
{
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

// Mirrors the check of the real surface: a file is named with a relative
// path, with forward slashes and no `..` segment.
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

static bool M_IsWritable(const char *const path)
{
    for (size_t i = 0; i < ARRAY_SIZE(m_WritableRoots); i++) {
        if (strncmp(path, m_WritableRoots[i], strlen(m_WritableRoots[i]))
            == 0) {
            return true;
        }
    }
    return false;
}

static void M_Put(const char *const path, const char *const text)
{
    M_FILE *held = M_Find(path);
    if (held == nullptr) {
        if (m_Files == nullptr) {
            m_Files = Vector_Create(sizeof(M_FILE));
        }
        const M_FILE added = { .path = Memory_DupStr(path), .text = nullptr };
        Vector_Add(m_Files, &added);
        held = Vector_Get(m_Files, m_Files->count - 1);
    }
    Memory_FreePointer(&held->text);
    held->text = Memory_DupStr(text);
}

static int M_L_Put(lua_State *const L)
{
    M_Put(luaL_checkstring(L, 1), luaL_checkstring(L, 2));
    return 0;
}

static int M_L_Write(lua_State *const L)
{
    const char *const path = M_CheckTreePath(L, 1);
    const char *const text = luaL_checkstring(L, 2);
    if (!M_IsWritable(path)) {
        return luaL_error(L, "%s: no writable folder is mounted there", path);
    }
    M_Put(path, text);
    return 0;
}

static int M_L_IsWritable(lua_State *const L)
{
    lua_pushboolean(L, M_IsWritable(M_CheckTreePath(L, 1)));
    return 1;
}

static int M_L_Exists(lua_State *const L)
{
    lua_pushboolean(L, M_Find(M_CheckTreePath(L, 1)) != nullptr);
    return 1;
}

static int M_L_Read(lua_State *const L)
{
    const M_FILE *const held = M_Find(M_CheckTreePath(L, 1));
    if (held == nullptr) {
        lua_pushnil(L);
    } else {
        lua_pushstring(L, held->text);
    }
    return 1;
}

// Lists the names right under the folder, or nothing where there are none.
static int M_L_List(lua_State *const L)
{
    const char *const dir = M_CheckTreePath(L, 1);
    const size_t len = strlen(dir);
    VECTOR *const names = Vector_Create(sizeof(const char *));
    for (int32_t i = 0; m_Files != nullptr && i < m_Files->count; i++) {
        const M_FILE *const held = Vector_Get(m_Files, i);
        if (strncmp(held->path, dir, len) == 0 && held->path[len] == '/'
            && strchr(held->path + len + 1, '/') == nullptr) {
            const char *const name = held->path + len + 1;
            Vector_Add(names, &name);
        }
    }
    if (names->count == 0) {
        lua_pushnil(L);
    } else {
        qsort(
            Vector_GetData(names), names->count, names->item_size,
            M_CompareNames);
        lua_createtable(L, names->count, 0);
        for (int32_t i = 0; i < names->count; i++) {
            lua_pushstring(L, *(const char **)Vector_Get(names, i));
            lua_rawseti(L, -2, i + 1);
        }
    }
    Vector_Free(names);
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
    lua_pushcfunction(L, M_L_Put);
    lua_setglobal(L, "fake_put_file");
}

static void M_Shutdown(void)
{
    for (int32_t i = 0; m_Files != nullptr && i < m_Files->count; i++) {
        M_FILE *const held = Vector_Get(m_Files, i);
        Memory_FreePointer(&held->path);
        Memory_FreePointer(&held->text);
    }
    if (m_Files != nullptr) {
        Vector_Free(m_Files);
        m_Files = nullptr;
    }
}

REGISTER_LUA_CAPI(.create = M_Create, .shutdown = M_Shutdown)
