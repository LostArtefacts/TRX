#include <trx/core/enum_map.h>
#include <trx/core/file.h>
#include <trx/core/filesystem.h>
#include <trx/core/memory.h>
#include <trx/core/strings.h>
#include <trx/core/vector.h>
#include <trx/game/lua/registry.h>
#include <trx/game/lua/utils/module.h>
#include <trx/game/paths.h>

#include <ctype.h>
#include <lauxlib.h>
#include <stdlib.h>
#include <string.h>

static GAME_PATH M_CheckRoot(lua_State *const L, const int arg)
{
    const char *const name = luaL_checkstring(L, arg);
    const int32_t found = ENUM_MAP_GET(GAME_PATH, name, -1);
    if (found < 0) {
        luaL_argerror(
            L, arg, String_FormatStatic("there is no place '%s'", name));
    }
    return (GAME_PATH)found;
}

// trxc.path.root(name: string): string?
static int M_L_Root(lua_State *const L)
{
    const char *const dir = GamePath_Get(M_CheckRoot(L, 1));
    if (dir == nullptr) {
        lua_pushnil(L);
        return 1;
    }
    lua_pushstring(L, dir);
    return 1;
}

// trxc.path.roots(): string[]
static int M_L_Roots(lua_State *const L)
{
    lua_newtable(L);
    int32_t idx = 1;
#define M_DIR_NAME(name, field, token)                                         \
    lua_pushstring(L, #field);                                                 \
    lua_seti(L, -2, idx++);
    GAME_PATH_DIR_LIST(M_DIR_NAME)
#undef M_DIR_NAME
    return 1;
}

// trxc.path.kinds(): string[]
static int M_L_Kinds(lua_State *const L)
{
    VECTOR *const names = EnumMap_ListValues(ENUM_MAP_NAME(GAME_DYNAMIC_PATH));
    lua_newtable(L);
    for (int32_t i = 0; names != nullptr && i < names->count; i++) {
        lua_pushstring(L, *(const char **)Vector_Get(names, i));
        lua_seti(L, -2, i + 1);
    }
    if (names != nullptr) {
        Vector_Free(names);
    }
    return 1;
}

// trxc.path.resolve(kind: string, rel: string): string?
static int M_L_Resolve(lua_State *const L)
{
    const char *const name = luaL_checkstring(L, 1);
    const char *const rel = luaL_checkstring(L, 2);
    const int32_t kind = ENUM_MAP_GET(GAME_DYNAMIC_PATH, name, -1);
    if (kind < 0) {
        return luaL_argerror(
            L, 1, String_FormatStatic("there is no kind of path '%s'", name));
    }
    const char *const path = GamePath_PeekResolve((GAME_DYNAMIC_PATH)kind, rel);
    if (path == nullptr) {
        lua_pushnil(L);
        return 1;
    }
    lua_pushstring(L, path);
    return 1;
}

// trxc.path.expand(text: string): string
static int M_L_Expand(lua_State *const L)
{
    char *const out = GamePath_ExpandVars(luaL_checkstring(L, 1));
    lua_pushstring(L, out != nullptr ? out : "");
    Memory_Free(out);
    return 1;
}

static bool M_HasParentSegment(const char *const raw)
{
    for (const char *start = raw; start != nullptr;) {
        if (start[0] == '.' && start[1] == '.'
            && (start[2] == '\0' || start[2] == '/' || start[2] == '\\')) {
            return true;
        }
        const char *const sep = strpbrk(start, "/\\");
        start = sep != nullptr ? sep + 1 : nullptr;
    }
    return false;
}

static bool M_SamePathChar(const char a, const char b)
{
    const bool a_sep = a == '/' || a == '\\';
    const bool b_sep = b == '/' || b == '\\';
    if (a_sep || b_sep) {
        return a_sep && b_sep;
    }
    return tolower((unsigned char)a) == tolower((unsigned char)b);
}

static bool M_IsUnder(const char *const raw, const char *const dir)
{
    size_t len = strlen(dir);
    while (len > 0 && (dir[len - 1] == '/' || dir[len - 1] == '\\')) {
        len--;
    }
    if (len == 0) {
        return false;
    }
    for (size_t i = 0; i < len; i++) {
        if (raw[i] == '\0' || !M_SamePathChar(raw[i], dir[i])) {
            return false;
        }
    }
    return raw[len] == '\0' || raw[len] == '/' || raw[len] == '\\';
}

// Whether a script may reach the path at all. Scripts reach the game's own
// directories and nothing else, so a mod cannot read or write the rest of the
// player's disk. A path that walks upwards is refused rather than resolved,
// because the final target is not known here.
static bool M_IsAllowed(const char *const raw)
{
    if (M_HasParentSegment(raw)) {
        return false;
    }
#define M_UNDER_ROOT(name, field, token)                                       \
    {                                                                          \
        const char *const dir_ = GamePath_Get(GAME_PATH_##name);               \
        if (dir_ != nullptr && M_IsUnder(raw, dir_)) {                         \
            return true;                                                       \
        }                                                                      \
    }
    GAME_PATH_DIR_LIST(M_UNDER_ROOT)
#undef M_UNDER_ROOT
    return false;
}

static const char *M_CheckReachable(lua_State *const L, const int arg)
{
    const char *const raw = luaL_checkstring(L, arg);
    if (!M_IsAllowed(raw)) {
        luaL_argerror(
            L, arg,
            String_FormatStatic(
                "'%s' is outside the places a script may reach", raw));
    }
    return raw;
}

// trxc.path.resolve_all(kind: string, dir: string): string[]
static int M_L_ResolveAll(lua_State *const L)
{
    const char *const name = luaL_checkstring(L, 1);
    const char *const dir = luaL_checkstring(L, 2);
    const int32_t kind = ENUM_MAP_GET(GAME_DYNAMIC_PATH, name, -1);
    if (kind < 0) {
        return luaL_argerror(
            L, 1, String_FormatStatic("there is no kind of path '%s'", name));
    }
    if (FS_IsAbsolute(dir) || M_HasParentSegment(dir)) {
        return luaL_argerror(
            L, 2, String_FormatStatic("'%s' is not a folder of the game", dir));
    }
    VECTOR *const paths = GamePath_ResolveAll((GAME_DYNAMIC_PATH)kind, dir);
    if (paths == nullptr) {
        return luaL_argerror(
            L, 1,
            String_FormatStatic("files of kind '%s' cannot be listed", name));
    }
    lua_createtable(L, paths->count, 0);
    for (int32_t i = 0; i < paths->count; i++) {
        char *const path = *(char **)Vector_Get(paths, i);
        lua_pushstring(L, path);
        lua_rawseti(L, -2, i + 1);
        Memory_Free(path);
    }
    Vector_Free(paths);
    return 1;
}

// trxc.path.exists(raw: string): boolean
static int M_L_Exists(lua_State *const L)
{
    lua_pushboolean(L, FS_Exists(M_CheckReachable(L, 1)));
    return 1;
}

static int M_CompareNames(const void *const a, const void *const b)
{
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

// trxc.path.list(raw: string): string[]
static int M_L_List(lua_State *const L)
{
    const char *const raw = M_CheckReachable(L, 1);
    VECTOR *const names = Vector_Create(sizeof(char *));
    FS_DIR *const dir = FS_OpenDirectory(raw);
    if (dir != nullptr) {
        const char *name;
        while ((name = FS_ReadDirectory(dir)) != nullptr) {
            if (strcmp(name, ".") != 0 && strcmp(name, "..") != 0) {
                char *const copy = Memory_DupStr(name);
                Vector_Add(names, &copy);
            }
        }
        FS_CloseDirectory(dir);
    }
    if (names->count > 1) {
        qsort(
            Vector_GetData(names), names->count, names->item_size,
            M_CompareNames);
    }
    lua_createtable(L, names->count, 0);
    for (int32_t i = 0; i < names->count; i++) {
        char *const name = *(char **)Vector_Get(names, i);
        lua_pushstring(L, name);
        lua_rawseti(L, -2, i + 1);
        Memory_Free(name);
    }
    Vector_Free(names);
    return 1;
}

// trxc.path.read_text(raw: string): string?
static int M_L_ReadText(lua_State *const L)
{
    const char *const raw = M_CheckReachable(L, 1);
    if (!FS_Exists(raw)) {
        lua_pushnil(L);
        return 1;
    }
    char *data = nullptr;
    size_t size = 0;
    RESULT result = FS_Load(raw, &data, &size);
    if (!IS_OK(result)) {
        lua_pushstring(L, result.msg != nullptr ? result.msg : "cannot read");
        IGNORE(result);
        return lua_error(L);
    }
    lua_pushlstring(L, data, size);
    Memory_FreePointer(&data);
    return 1;
}

// trxc.path.write_text(raw: string, text: string)
static int M_L_WriteText(lua_State *const L)
{
    const char *const raw = M_CheckReachable(L, 1);
    size_t size = 0;
    const char *const text = luaL_checklstring(L, 2, &size);

    RESULT result = FS_EnsureParentDirectories(raw);
    TRX_FILE *file = nullptr;
    if (IS_OK(result)) {
        result = File_OpenPath(raw, FILE_OPEN_WRITE, &file);
    }
    if (!IS_OK(result)) {
        lua_pushstring(L, result.msg != nullptr ? result.msg : "cannot write");
        IGNORE(result);
        return lua_error(L);
    }
    File_WriteData(file, text, size);
    File_Close(file);
    return 0;
}

// trxc.path.is_reachable(raw: string): boolean
static int M_L_IsReachable(lua_State *const L)
{
    lua_pushboolean(L, M_IsAllowed(luaL_checkstring(L, 1)));
    return 1;
}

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
    { "root", M_L_Root },
    { "roots", M_L_Roots },
    { "kinds", M_L_Kinds },
    { "resolve", M_L_Resolve },
    { "resolve_all", M_L_ResolveAll },
    { "expand", M_L_Expand },
    { "exists", M_L_Exists },
    { "list", M_L_List },
    { "is_reachable", M_L_IsReachable },
    { "read_text", M_L_ReadText },
    { "write_text", M_L_WriteText },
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
