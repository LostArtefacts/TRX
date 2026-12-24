// The places on disk with no disk behind them, so a test drives the real path
// surface with nothing installed.
//
// The parts of a path are worked out for real, because the surface's contract
// rests on them; the roots and the search order stand for what a game would
// hold.

#include <trx/core/memory.h>
#include <trx/core/strings.h>
#include <trx/core/vector.h>
#include <trx/game/lua/registry.h>
#include <trx/game/lua/utils/module.h>

#include <lauxlib.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

// What a file the store holds is.
typedef struct {
    char *path;
    char *text;
} M_FILE;

static const char *const m_Roots[] = {
    "trx_dir",         "config_dir", "cache_dir",        "games_dir",
    "screenshots_dir", "saves_dir",  "legacy_saves_dir", nullptr,
};

static const char *const m_Kinds[] = {
    "common_config",
    "level_file",
    nullptr,
};

// A file store with no disk behind it, keyed by the path a script names.
static VECTOR *m_Files = nullptr;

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

static bool M_IsAllowed(const char *const raw)
{
    if (M_HasParentSegment(raw)) {
        return false;
    }
    for (const char *const *it = m_Roots; *it != nullptr; it++) {
        if (M_IsUnder(raw, String_FormatStatic("/fake/%s", *it))) {
            return true;
        }
    }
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

static int M_L_IsReachable(lua_State *const L)
{
    lua_pushboolean(L, M_IsAllowed(luaL_checkstring(L, 1)));
    return 1;
}

static int M_L_ReadText(lua_State *const L)
{
    const M_FILE *const held = M_Find(M_CheckReachable(L, 1));
    if (held == nullptr) {
        lua_pushnil(L);
        return 1;
    }
    lua_pushstring(L, held->text);
    return 1;
}

static int M_L_WriteText(lua_State *const L)
{
    const char *const raw = M_CheckReachable(L, 1);
    const char *const text = luaL_checkstring(L, 2);
    M_FILE *held = M_Find(raw);
    if (held == nullptr) {
        if (m_Files == nullptr) {
            m_Files = Vector_Create(sizeof(M_FILE));
        }
        const M_FILE added = { .path = Memory_DupStr(raw), .text = nullptr };
        Vector_Add(m_Files, &added);
        held = Vector_Get(m_Files, m_Files->count - 1);
    }
    Memory_FreePointer(&held->text);
    held->text = Memory_DupStr(text);
    return 0;
}

static int M_CompareNames(const void *const a, const void *const b)
{
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

// The entries the store holds right under a directory: its files, and the
// directories that deeper files sit in, each once and in name order.
static int M_L_List(lua_State *const L)
{
    const char *const raw = M_CheckReachable(L, 1);
    const size_t len = strlen(raw);
    VECTOR *const names = Vector_Create(sizeof(char *));
    for (int32_t i = 0; m_Files != nullptr && i < m_Files->count; i++) {
        const M_FILE *const held = Vector_Get(m_Files, i);
        if (strncmp(held->path, raw, len) != 0 || held->path[len] != '/') {
            continue;
        }
        const char *const rest = held->path + len + 1;
        const char *const sep = strchr(rest, '/');
        char *const name = sep != nullptr
            ? String_Format("%.*s", (int)(sep - rest), rest)
            : Memory_DupStr(rest);
        bool seen = false;
        for (int32_t j = 0; j < names->count; j++) {
            seen = seen || strcmp(*(char **)Vector_Get(names, j), name) == 0;
        }
        if (seen) {
            Memory_Free(name);
        } else {
            Vector_Add(names, &name);
        }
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

static int M_L_Root(lua_State *const L)
{
    const char *const name = luaL_checkstring(L, 1);
    for (const char *const *it = m_Roots; *it != nullptr; it++) {
        if (strcmp(*it, name) == 0) {
            lua_pushstring(L, String_FormatStatic("/fake/%s", name));
            return 1;
        }
    }
    return luaL_argerror(
        L, 1, String_FormatStatic("there is no place '%s'", name));
}

static int M_L_Roots(lua_State *const L)
{
    lua_newtable(L);
    int32_t idx = 1;
    for (const char *const *it = m_Roots; *it != nullptr; it++) {
        lua_pushstring(L, *it);
        lua_seti(L, -2, idx++);
    }
    return 1;
}

static int M_L_Kinds(lua_State *const L)
{
    lua_newtable(L);
    int32_t idx = 1;
    for (const char *const *it = m_Kinds; *it != nullptr; it++) {
        lua_pushstring(L, *it);
        lua_seti(L, -2, idx++);
    }
    return 1;
}

// Only one name is there to be found, which is enough to tell a hit from a
// miss.
static int M_L_Resolve(lua_State *const L)
{
    const char *const kind = luaL_checkstring(L, 1);
    const char *const rel = luaL_checkstring(L, 2);
    for (const char *const *it = m_Kinds; *it != nullptr; it++) {
        if (strcmp(*it, kind) != 0) {
            continue;
        }
        if (strcmp(rel, "weapons.json5") != 0) {
            lua_pushnil(L);
            return 1;
        }
        lua_pushstring(L, String_FormatStatic("/fake/games_dir/mod/%s", rel));
        return 1;
    }
    return luaL_argerror(
        L, 1, String_FormatStatic("there is no kind of path '%s'", kind));
}

// The files the store holds right under the folder in the mod, in name order.
// The fake has the one layer, so there is nothing to merge.
static int M_L_ResolveAll(lua_State *const L)
{
    const char *const kind = luaL_checkstring(L, 1);
    const char *const dir = luaL_checkstring(L, 2);
    bool known = false;
    for (const char *const *it = m_Kinds; *it != nullptr; it++) {
        known = known || strcmp(*it, kind) == 0;
    }
    if (!known) {
        return luaL_argerror(
            L, 1, String_FormatStatic("there is no kind of path '%s'", kind));
    }
    char *const folder = String_Format("/fake/games_dir/mod/%s/", dir);
    const size_t len = strlen(folder);
    VECTOR *const paths = Vector_Create(sizeof(char *));
    for (int32_t i = 0; m_Files != nullptr && i < m_Files->count; i++) {
        const M_FILE *const held = Vector_Get(m_Files, i);
        if (strncmp(held->path, folder, len) == 0
            && strchr(held->path + len, '/') == nullptr) {
            char *const path = Memory_DupStr(held->path);
            Vector_Add(paths, &path);
        }
    }
    Memory_Free(folder);
    if (paths->count > 1) {
        qsort(
            Vector_GetData(paths), paths->count, paths->item_size,
            M_CompareNames);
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

// A token only ever opens a path here, which is how a script writes one.
static int M_L_Expand(lua_State *const L)
{
    const char *const text = luaL_checkstring(L, 1);
    if (text[0] != '%') {
        lua_pushstring(L, text);
        return 1;
    }
    const char *const close = strchr(text + 1, '%');
    if (close == nullptr) {
        lua_pushstring(L, text);
        return 1;
    }
    for (const char *const *it = m_Roots; *it != nullptr; it++) {
        if (strlen(*it) != (size_t)(close - text - 1)
            || strncmp(*it, text + 1, (size_t)(close - text - 1)) != 0) {
            continue;
        }
        lua_pushstring(L, String_FormatStatic("/fake/%s%s", *it, close + 1));
        return 1;
    }
    lua_pushstring(L, text);
    return 1;
}

// What the resolver finds is there, and so is anything a test has written.
static int M_L_Exists(lua_State *const L)
{
    const char *const raw = M_CheckReachable(L, 1);
    lua_pushboolean(
        L,
        strcmp(raw, "/fake/games_dir/mod/weapons.json5") == 0
            || M_Find(raw) != nullptr);
    return 1;
}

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

static void M_Create(lua_State *const L)
{
    LUA_RegisterModule(L, "path", m_Module);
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
