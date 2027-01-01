#include <trx/game/lua/common.h>

#include <trx/core/file.h>
#include <trx/core/filesystem.h>
#include <trx/core/log.h>
#include <trx/core/memory.h>
#include <trx/core/shell.h>
#include <trx/core/strings.h>
#include <trx/core/vector.h>
#include <trx/core/vfs.h>
#include <trx/debug.h>
#include <trx/game/console/common.h>
#include <trx/game/game_flow/common.h>
#include <trx/game/lua/api.h>
#include <trx/game/lua/embedded_scripts.h>
#include <trx/game/lua/events.h>
#include <trx/game/lua/guard.h>
#include <trx/game/lua/registry.h>
#include <trx/game/lua/sandbox.h>
#include <trx/game/lua/startup.h>
#include <trx/game/lua/utils/caller.h>
#include <trx/game/paths.h>

#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The pool beside the engine, and the root a script may not require: the
// engine's own modules are reached as the global trx table.
#define M_COMMON_ROOT "common"
#define M_ENGINE_ROOT "trx"

typedef struct {
    lua_State *state;
    LUA_CONTEXT context;
    // Whether a level's script run is outstanding. Level_Unload runs at the top
    // of every level load, the first one included, where there is nothing to
    // let go of and nobody to tell about it. A probe run counts as one, because
    // it leaves the same state behind as a level being played.
} M_PRIV;

static M_PRIV m_Priv = {
    .context = LUA_CONTEXT_GLOBAL,
};

// What a game's scripts have required so far, one table per context. They live
// in the registry rather than in globals, so a script can neither read them nor
// plant an entry in one. A level's table goes with the level, in
// LUA_DropLevelModules.
static const char m_RequiredKeys[LUA_CONTEXT_NUMBER_OF] = {};

// Marks a script that is running, so one requiring itself is told rather than
// left to recurse. It is a lightuserdata of an address the engine owns, which
// no script can produce and no script can return, so a returned value is never
// mistaken for the mark - `false` is a value a module may well return.
static const char m_RunningMark = 0;

// Text only: a binary chunk goes through a loader that validates nothing,
// which is why LUA_HardenGlobals takes load() and string.dump away.
static int M_LoadFile(lua_State *const L, const char *const path)
{
    TRX_FILE *file = nullptr;
    const RESULT result = Vfs_OpenInMemory(path, &file);
    if (!IS_OK(result)) {
        lua_pushfstring(L, "cannot open %s", path);
        return LUA_ERRFILE;
    }
    size_t size = 0;
    const char *const data = File_PeekBytes(file, &size);
    const char *const chunk_name = lua_pushfstring(L, "@%s", path);
    const int status = luaL_loadbufferx(L, data, size, chunk_name, "t");
    lua_remove(L, -2);
    File_Close(file);
    return status;
}

// Shared loader+pcall helper for Eval/EvalFile to capture errors with source
static LUA_RESULT M_LuaLoadAndRun(
    lua_State *const L, int (*const loader)(lua_State *, const char *),
    const char *const src)
{
    LUA_RESULT result = { .code = LUA_OK, .message = nullptr };
    // This is the state's main stack, and it outlives the call.
    const int32_t base = lua_gettop(L);
    int status = loader(L, src);
    if (status != LUA_OK) {
        result.code = status;
        result.message = Memory_DupStr(lua_tostring(L, -1));
        lua_settop(L, base);
        return result;
    }
    status = lua_pcall(L, 0, LUA_MULTRET, 0);
    if (status != LUA_OK) {
        result.code = status;
        result.message = Memory_DupStr(lua_tostring(L, -1));
    }
    lua_settop(L, base);
    return result;
}

// Loader closure for embedded TRX modules, invoked via package.preload.
static int M_TRXEmbeddedModuleLoader(lua_State *const L)
{
    const uint8_t *const data = lua_touserdata(L, lua_upvalueindex(1));
    const size_t size = (size_t)lua_tointeger(L, lua_upvalueindex(2));
    const char *const chunk_name = lua_tostring(L, lua_upvalueindex(3));
    // require() calls a preload loader with the module name and ":preload:".
    // Those are still on the stack, and they are not the module.
    const int32_t base = lua_gettop(L);
    int status = luaL_loadbuffer(L, (const char *)data, size, chunk_name);
    if (status != LUA_OK) {
        lua_error(L);
    }
    status = lua_pcall(L, 0, LUA_MULTRET, 0);
    if (status != LUA_OK) {
        lua_error(L);
    }
    return lua_gettop(L) - base;
}

// The module name a script is required under: "objects/door.lua" becomes
// "trx.objects.door". Caller frees the result.
static char *M_DeriveTRXModuleName(const char *const path)
{
    char *stem = Memory_DupStr(path);
    const size_t stem_len = strlen(stem);
    if (stem_len > 4 && strcmp(stem + stem_len - 4, ".lua") == 0) {
        stem[stem_len - 4] = '\0';
    }
    for (char *c = stem; *c != '\0'; c++) {
        if (*c == '/') {
            *c = '.';
        }
    }
    char *const name = String_Format("trx.%s", stem);
    Memory_FreePointer(&stem);
    return name;
}

static void M_RegisterTRXPreloadEmbedded(
    lua_State *const L, const uint8_t *const data, const size_t size,
    const char *const chunk_name, const char *const name)
{
    lua_getglobal(L, "package");
    lua_getfield(L, -1, "preload");
    lua_pushlightuserdata(L, (void *)data);
    lua_pushinteger(L, (lua_Integer)size);
    lua_pushstring(L, chunk_name);
    lua_pushcclosure(L, M_TRXEmbeddedModuleLoader, 3);
    lua_setfield(L, -2, name);
    lua_pop(L, 2);
}

static RESULT M_RequireTRXModule(lua_State *const L, const char *name)
{
    lua_getglobal(L, "require");
    lua_pushstring(L, name);
    FAIL_IF(
        lua_pcall(L, 1, LUA_MULTRET, 0) != LUA_OK, "%s: %s", name,
        lua_tostring(L, -1));
    lua_settop(L, 0);
    return OK;
}

// Sealing audits the API too, and only engine scripts declare, so a failure
// here says TRX's own data is wrong.
static RESULT M_SealPublicAPI(lua_State *const L)
{
    FAIL_IF(
        !LUA_API_PushEntrypoint(L, "seal"), "api.lua handed over no sealer");
    FAIL_IF(
        lua_pcall(L, 0, 0, 0) != LUA_OK, "the Lua API would not seal: %s",
        lua_tostring(L, -1));
    lua_pushnil(L);
    lua_setglobal(L, "trxc");
    return OK;
}

static RESULT M_ReadFile(
    const char *const path, char **const out_data, size_t *const out_size)
{
    TRX_FILE *file = nullptr;
    MUST(Vfs_OpenInMemory(path, &file));
    const size_t size = File_Size(file);
    char *const data = Memory_Alloc(size + 1);
    File_ReadData(file, data, size);
    File_Close(file);
    *out_data = data;
    *out_size = size;
    return OK;
}

static RESULT M_RegisterTRXPreloadFile(
    lua_State *const L, const char *const path, const char *const rel)
{
    char *data = nullptr;
    size_t size = 0;
    MUST(M_ReadFile(path, &data, &size));
    char *const name = M_DeriveTRXModuleName(rel);
    const char *const chunk_name =
        String_FormatStatic(LUA_API_CHUNK_PREFIX "%s", rel);
    const int status = luaL_loadbuffer(L, data, size, chunk_name);
    Memory_Free(data);
    if (status != LUA_OK) {
        const RESULT result = FAIL("%s: %s", path, lua_tostring(L, -1));
        lua_pop(L, 1);
        Memory_Free(name);
        return result;
    }
    lua_getglobal(L, "package");
    lua_getfield(L, -1, "preload");
    lua_pushvalue(L, -3);
    lua_setfield(L, -2, name);
    lua_pop(L, 3);
    Memory_Free(name);
    return OK;
}

// Registers every .lua file of dir, and of the folders below it, as a TRX
// module. rel is the part of the path below the API folder.
static RESULT M_RegisterTRXPreloadDir(
    lua_State *const L, const char *const dir, const char *const rel,
    VECTOR *const names)
{
    VECTOR *const entries = Vfs_List(dir);
    FAIL_IF(entries == nullptr, "%s: cannot read the folder", dir);
    RESULT result = OK;
    for (int32_t i = 0; IS_OK(result) && i < entries->count; i++) {
        const VFS_ENTRY *const listed = Vector_Get(entries, i);
        const char *const entry = listed->name;
        if (entry[0] == '.') {
            continue;
        }
        char *const path = String_Format("%s/%s", dir, entry);
        char *entry_rel = rel[0] != '\0' ? String_Format("%s/%s", rel, entry)
                                         : Memory_DupStr(entry);
        if (listed->is_dir) {
            result = M_RegisterTRXPreloadDir(L, path, entry_rel, names);
        } else if (String_EndsWith(entry, ".lua")) {
            result = M_RegisterTRXPreloadFile(L, path, entry_rel);
            if (IS_OK(result)) {
                Vector_Add(names, &entry_rel);
                entry_rel = nullptr;
            }
        }
        Memory_Free(entry_rel);
        Memory_Free(path);
    }
    Vfs_FreeListing(entries);
    return result;
}

static RESULT M_LoadTRXModules(lua_State *const L)
{
    char *const api_dir = Memory_DupStr(MOUNT_LUA "/trx");

    // Register every module's preload entry before requiring any of them.
    // Doing both in one pass would mean a module could only ever require one
    // that happens to appear earlier in the list.
    VECTOR *const names = Vector_Create(sizeof(char *));
    RESULT result = M_RegisterTRXPreloadDir(L, api_dir, "", names);
    Memory_Free(api_dir);

    for (const LUA_EMBEDDED_SCRIPT *script = g_LUA_EmbeddedModules;
         IS_OK(result) && script->path != nullptr; script++) {
        char *name = M_DeriveTRXModuleName(script->path);
        const char *const chunk_name =
            String_FormatStatic(LUA_API_CHUNK_PREFIX "%s", script->path);
        M_RegisterTRXPreloadEmbedded(
            L, script->data, script->size, chunk_name, name);
        Memory_FreePointer(&name);
        char *const rel = Memory_DupStr(script->path);
        Vector_Add(names, &rel);
    }

    for (int32_t i = 0; i < names->count; i++) {
        char **const rel = Vector_Get(names, i);
        if (IS_OK(result)) {
            LOG_DEBUG("Loading TRX module %s", *rel);
            char *name = M_DeriveTRXModuleName(*rel);
            result = M_RequireTRXModule(L, name);
            Memory_FreePointer(&name);
        }
        Memory_Free(*rel);
    }
    Vector_Free(names);
    return result;
}

// Run after M_SealPublicAPI, so a script reaches all of trx.* without naming
// the parts it wants.
static RESULT M_RunTRXRuntimeScripts(lua_State *const L)
{
    for (const LUA_EMBEDDED_SCRIPT *script = g_LUA_EmbeddedRuntimeScripts;
         script->path != nullptr; script++) {
        LOG_DEBUG("Running TRX script %s", script->path);
        const char *const chunk_name =
            String_FormatStatic("@trx/%s", script->path);
        FAIL_IF(
            luaL_loadbuffer(
                L, (const char *)script->data, script->size, chunk_name)
                    != LUA_OK
                || lua_pcall(L, 0, 0, 0) != LUA_OK,
            "%s: %s", script->path, lua_tostring(L, -1));
        lua_settop(L, 0);
    }
    return OK;
}

// One or more segments joined by '.', as Lua names any other module:
// "my_module", "my_group.my_module". The shape is what keeps a require inside
// the directory it names - no empty segment to start, end or double a
// separator with, so no "..", and no '/' at all to climb out with. Check a
// relative name without its leading dot, so "." and ".." are also refused.
static bool M_IsScriptName(const char *const name)
{
    size_t segment_len = 0;
    for (const char *ch = name; *ch != '\0'; ch++) {
        if (*ch == '.') {
            if (segment_len == 0) {
                return false;
            }
            segment_len = 0;
            continue;
        }
        const bool ok = (*ch >= 'a' && *ch <= 'z') || (*ch >= 'A' && *ch <= 'Z')
            || (*ch >= '0' && *ch <= '9') || *ch == '_' || *ch == '-';
        if (!ok) {
            return false;
        }
        segment_len++;
    }
    return segment_len != 0;
}

// Path resolution ignores case, so two spellings of one name reach one file.
// Keying by what the script wrote would run that file once for each spelling.
static const char *M_PushLowerName(lua_State *const L, const char *const name)
{
    const size_t len = strlen(name);
    luaL_Buffer buffer;
    char *const out = luaL_buffinitsize(L, &buffer, len);
    for (size_t i = 0; i < len; i++) {
        out[i] = (name[i] >= 'A' && name[i] <= 'Z') ? name[i] + ('a' - 'A')
                                                    : name[i];
    }
    luaL_pushresultsize(&buffer, len);
    return lua_tostring(L, -1);
}

static void M_ClearRequired(lua_State *const L, const LUA_CONTEXT context)
{
    lua_newtable(L);
    lua_rawsetp(L, LUA_REGISTRYINDEX, &m_RequiredKeys[context]);
}

// Whether a name's first segment is `root`, which is spelled out rather than
// compared with strncmp alone so that "commonplace.foo" is not read as the
// pool's "place.foo".
static bool M_HasRoot(
    const char *const name, const size_t root_len, const char *const root)
{
    return root_len == strlen(root) && strncmp(name, root, root_len) == 0;
}

// Where a rooted name lands. Everything but the pool is a game's own modules
// directory, named as the game sits in games/, so a script says which game it
// is reaching into and the answer does not depend on which game is running.
// modules/ holds what a script requires; scripts/ holds what the engine runs,
// and no name reaches it. The returned path is temporary. Load the file before
// formatting another path.
// Pushes the tree path of tail in the modules of game, searched from the
// highest layer of the game chain down to the layer of game. Returns nullptr
// without pushing when game is not in the chain or no layer has the file.
static const char *M_PushGameModule(
    lua_State *const L, const char *const game, const char *const tail)
{
    int32_t count = 0;
    const char *const *const chain = GamePath_GetGameChain(&count);
    int32_t last = -1;
    for (int32_t i = 0; i < count; i++) {
        if (String_Equivalent(chain[i], game)) {
            last = i;
            break;
        }
    }
    for (int32_t i = 0; i <= last; i++) {
        const char *const path =
            String_FormatStatic(MOUNT_GAMES "/%s/modules/%s", chain[i], tail);
        if (Vfs_Exists(path)) {
            return lua_pushstring(L, path);
        }
    }
    return nullptr;
}

static const char *M_ResolveScript(
    lua_State *const L, const char *const raw, const char *const name,
    const size_t root_len, const char *const stem, const char *const own_dir)
{
    // The pieces are spelled into Lua strings rather than buffers of our own:
    // the resolver hands back a pointer into its own storage, and this way
    // there is nothing to free on the way out through luaL_error.
    const int32_t base = lua_gettop(L);

    // The dots the script wrote are the directories the file sits in.
    const char *const path_stem = luaL_gsub(L, stem, ".", "/");

    if (own_dir != nullptr) {
        const char *found[2] = { nullptr, nullptr };
        for (int32_t i = 0; i < 2; i++) {
            const char *const candidate = lua_pushfstring(
                L, i == 0 ? "%s/%s.lua" : "%s/%s/init.lua", own_dir, path_stem);
            found[i] = Vfs_Exists(candidate) ? candidate : nullptr;
        }
        if (found[0] != nullptr && found[1] != nullptr) {
            luaL_error(
                L,
                "both a file and a directory exist for %s: %s and %s. Remove "
                "one of them",
                raw, found[0], found[1]);
        }
        const char *const own = found[0] != nullptr ? found[0] : found[1];
        const char *const path =
            own != nullptr ? String_FormatStatic("%s", own) : nullptr;
        lua_settop(L, base);
        return path;
    }

    const bool is_common = M_HasRoot(name, root_len, M_COMMON_ROOT);
    const char *game = nullptr;
    if (!is_common) {
        lua_pushlstring(L, name, root_len);
        game = lua_tostring(L, -1);
    }

    // Check both forms so a module can grow from one file into a directory.
    const char *found[2] = { nullptr, nullptr };
    for (int32_t i = 0; i < 2; i++) {
        const char *const tail =
            lua_pushfstring(L, i == 0 ? "%s.lua" : "%s/init.lua", path_stem);
        if (is_common) {
            const char *const rel =
                lua_pushfstring(L, MOUNT_LUA "/common/%s", tail);
            found[i] = Vfs_Exists(rel) ? rel : nullptr;
        } else {
            found[i] = M_PushGameModule(L, game, tail);
        }
    }

    // Refuse an ambiguous module instead of choosing one file silently.
    if (found[0] != nullptr && found[1] != nullptr) {
        luaL_error(
            L,
            "both a file and a directory exist for %s: %s and %s. Remove the "
            "older one",
            raw, found[0], found[1]);
    }

    const char *const own = found[0] != nullptr ? found[0] : found[1];
    const char *const path =
        own != nullptr ? String_FormatStatic("%s", own) : nullptr;
    lua_settop(L, base);
    return path;
}

// Require a module by game name, common name or relative name. Run each module
// once and return its result for later calls.
static int M_L_Require(lua_State *const L)
{
    // Report the spelling used by the script and use the lowered name to look
    // up the module.
    const char *const raw = luaL_checkstring(L, 1);
    const bool is_own = raw[0] == '.';
    if (!M_IsScriptName(is_own ? raw + 1 : raw)) {
        return luaL_error(L, "not a script name: %s", raw);
    }

    lua_settop(L, 1);
    const char *name = M_PushLowerName(L, is_own ? raw + 1 : raw);

    const char *own_dir = nullptr;
    const char *stem = nullptr;
    size_t root_len = 0;
    if (is_own) {
        own_dir = LUA_GetStartupScriptDir();
        if (own_dir == nullptr) {
            return luaL_error(
                L,
                "%s: relative names work only while a directory script loads",
                raw);
        }
        // Include the directory in the cache key so each of them gets its own
        // copy of a module such as .utils.
        name = lua_pushfstring(L, "%s/%s", own_dir, name);
        lua_replace(L, 2);
        stem = name + strlen(own_dir) + 1;
    } else {
        const char *const sep = strchr(name, '.');
        if (sep == nullptr) {
            return luaL_error(
                L, "a script name carries the directory it lives in: <game>.%s",
                raw);
        }
        root_len = (size_t)(sep - name);
        if (M_HasRoot(name, root_len, M_ENGINE_ROOT)) {
            return luaL_error(
                L,
                "%s: " M_ENGINE_ROOT
                ".* is the engine's own, reached as a "
                "global rather than required",
                raw);
        }
        stem = sep + 1;
    }

    const LUA_CONTEXT context = LUA_GetScriptContext();
    lua_rawgetp(L, LUA_REGISTRYINDEX, &m_RequiredKeys[context]);
    lua_getfield(L, 3, name);

    // Whoever requires a name first owns when the module goes: one the game
    // script required stays for the run, one a level script required goes with
    // the level. A require from the other context is handed the module that is
    // loaded, so it neither runs a second copy nor takes the name over.
    for (LUA_CONTEXT other = 0;
         lua_isnil(L, 4) && other < LUA_CONTEXT_NUMBER_OF; other++) {
        if (other == context) {
            continue;
        }
        lua_pop(L, 1);
        lua_rawgetp(L, LUA_REGISTRYINDEX, &m_RequiredKeys[other]);
        lua_getfield(L, -1, name);
        lua_remove(L, -2);
    }

    // Read from what the lookup found, so a cycle that crosses contexts is
    // reported rather than recursed.
    if (lua_touserdata(L, 4) == (void *)&m_RunningMark) {
        return luaL_error(L, "script requires itself: %s", raw);
    }
    if (!lua_isnil(L, 4)) {
        return 1;
    }
    lua_pop(L, 1);

    const char *const path =
        M_ResolveScript(L, raw, name, root_len, stem, own_dir);
    if (path == nullptr) {
        return luaL_error(L, "no such script: %s", raw);
    }
    if (M_LoadFile(L, path) != LUA_OK) {
        return luaL_error(L, "%s: %s", raw, lua_tostring(L, -1));
    }

    // Marked as running before it runs, so two scripts that require each other
    // are told so rather than running each other until Lua is out of stack.
    lua_pushlightuserdata(L, (void *)&m_RunningMark);
    lua_setfield(L, 3, name);
    if (lua_pcall(L, 0, 1, 0) != LUA_OK) {
        // The mark goes with the run it stood for. Left behind, the next
        // require of this name would be told the script requires itself.
        lua_pushnil(L);
        lua_setfield(L, 3, name);
        return lua_error(L);
    }

    // A script that returns nothing is still required only once.
    if (lua_isnil(L, 4)) {
        lua_pop(L, 1);
        lua_pushboolean(L, 1);
    }
    lua_pushvalue(L, 4);
    lua_setfield(L, 3, name);
    return 1;
}

RESULT LUA_Init(void)
{
    lua_State *const L = luaL_newstate();
    ASSERT(L != nullptr);
    LUA_OpenSafeLibs(L);
    LUA_Guard_Install(L, LUA_GUARD_BUDGET_SEC);

    lua_newtable(L);
    lua_setglobal(L, "trxc");
    lua_newtable(L);
    lua_setglobal(L, "trx");

    LUA_Registry_CreateAll(L);

    M_PRIV *const p = &m_Priv;
    p->state = L;

    MUST(M_LoadTRXModules(L));
    MUST(M_SealPublicAPI(L));
    MUST(M_RunTRXRuntimeScripts(L));
    LUA_HardenGlobals(L);
    LUA_InstallGameRequire(L);
    return OK;
}

void LUA_Shutdown(void)
{
    M_PRIV *const p = &m_Priv;
    LUA_Registry_ShutdownAll();
    if (p->state != nullptr) {
        lua_close(p->state);
        p->state = nullptr;
    }
}

LUA_CONTEXT LUA_GetScriptContext(void)
{
    M_PRIV *const p = &m_Priv;
    return p->context;
}

void LUA_SetScriptContext(const LUA_CONTEXT context)
{
    M_PRIV *const p = &m_Priv;
    p->context = context;
}

LUA_RESULT LUA_Eval(const char *const code)
{
    M_PRIV *const p = &m_Priv;
    return M_LuaLoadAndRun(p->state, luaL_loadstring, code);
}

LUA_RESULT LUA_EvalFile(const char *const path)
{
    M_PRIV *const p = &m_Priv;
    return M_LuaLoadAndRun(p->state, M_LoadFile, path);
}

LUA_RESULT LUA_EvalModScript(
    const char *const code, const size_t size, const char *const name,
    const char *const mod_id)
{
    lua_State *const L = m_Priv.state;
    LUA_RESULT result = { .code = LUA_OK, .message = nullptr };
    const int32_t base = lua_gettop(L);
    lua_getglobal(L, "trx");
    lua_getfield(L, -1, "mods");
    lua_getfield(L, -1, "get");
    lua_pushstring(L, mod_id);
    int status = lua_pcall(L, 1, 1, 0);
    if (status == LUA_OK && lua_isnil(L, -1)) {
        lua_pushfstring(L, "no mod %s", mod_id);
        status = LUA_ERRRUN;
    } else if (status == LUA_OK) {
        lua_insert(L, base + 1);
        lua_settop(L, base + 1);
        const char *const chunk_name = lua_pushfstring(L, "@%s", name);
        status = luaL_loadbufferx(L, code, size, chunk_name, "t");
        lua_remove(L, -2);
        if (status == LUA_OK) {
            lua_insert(L, base + 1);
            status = lua_pcall(L, 1, LUA_MULTRET, 0);
        }
    }
    if (status != LUA_OK) {
        result.code = status;
        result.message = Memory_DupStr(lua_tostring(L, -1));
    }
    lua_settop(L, base);
    return result;
}

void LUA_InstallGameRequire(lua_State *const L)
{
    for (LUA_CONTEXT context = 0; context < LUA_CONTEXT_NUMBER_OF; context++) {
        M_ClearRequired(L, context);
    }

    lua_pushcfunction(L, M_L_Require);
    lua_setglobal(L, "require");
}

void LUA_DropLevelModules(void)
{
    lua_State *const L = m_Priv.state;
    if (L == nullptr) {
        return;
    }
    M_ClearRequired(L, LUA_CONTEXT_LEVEL);
}

void LUA_FreeResult(LUA_RESULT *const result)
{
    if (result != nullptr) {
        Memory_FreePointer(&result->message);
    }
}
