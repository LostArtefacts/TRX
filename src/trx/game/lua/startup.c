#include <trx/game/lua/startup.h>

#include <trx/core/log.h>
#include <trx/core/memory.h>
#include <trx/core/strings.h>
#include <trx/core/vector.h>
#include <trx/core/vfs.h>
#include <trx/game/lua/common.h>
#include <trx/game/lua/events/manager.h>
#include <trx/game/mods.h>
#include <trx/game/paths.h>

#include <lauxlib.h>
#include <string.h>

#define M_ENTRY_POINT "init.lua"
#define M_STARTUP_DIR MOUNT_LUA "/startup"

typedef struct {
    char *path;
    // Directory of the entry point, or null for a loose script.
    char *dir;
    // Index of the mod that holds the script, or -1 for the merged tree.
    int32_t mod;
} M_SCRIPT;

static const char *m_ScriptDir = nullptr;

// Returns the folder of a file path, or nullptr when the path has no folder.
static char *M_GetFolder(const char *const path)
{
    const char *const slash = strrchr(path, '/');
    const char *const backslash = strrchr(path, '\\');
    const char *const sep = backslash > slash ? backslash : slash;
    if (sep == nullptr) {
        return nullptr;
    }
    return String_Format("%.*s", (int)(sep - path), path);
}

static bool M_IsModScript(const char *const path)
{
    for (int32_t i = 0; i < GameMods_GetCount(); i++) {
        const VFS *const vfs = GameMods_GetVfs(i);
        if (vfs != nullptr && Vfs_ExistsFrom(vfs, path)) {
            return true;
        }
    }
    return false;
}

// Appends the scripts of lua/startup in vfs to scripts, loose scripts before
// the subdirectories that have an init.lua. With mod set to -1, vfs is the
// merged tree, and a script that a mod holds is left out because the mod runs
// it.
static void M_ListStartupScripts(
    const VFS *const vfs, const int32_t mod, VECTOR *const scripts)
{
    VECTOR *const entries = Vfs_ListFrom(vfs, M_STARTUP_DIR);
    for (int32_t pass = 0; entries != nullptr && pass < 2; pass++) {
        for (int32_t i = 0; i < entries->count; i++) {
            const VFS_ENTRY *const entry = Vector_Get(entries, i);
            if (pass == 0
                && (entry->is_dir || !String_EndsWith(entry->name, ".lua"))) {
                continue;
            }
            if (pass == 1 && !entry->is_dir) {
                continue;
            }
            char *const path = pass == 0
                ? String_Format("%s/%s", M_STARTUP_DIR, entry->name)
                : String_Format(
                      "%s/%s/" M_ENTRY_POINT, M_STARTUP_DIR, entry->name);
            if (!Vfs_ExistsFrom(vfs, path)
                || (mod < 0 && M_IsModScript(path))) {
                Memory_Free(path);
                continue;
            }
            const M_SCRIPT script = {
                .path = path,
                .dir = pass == 0 ? nullptr : M_GetFolder(path),
                .mod = mod,
            };
            Vector_Add(scripts, (void *)&script);
        }
    }
    Vfs_FreeListing(entries);
}

static LUA_RESULT M_RunScript(const M_SCRIPT *const script)
{
    if (script->mod < 0) {
        return LUA_EvalFile(script->path);
    }
    char *code = nullptr;
    size_t size = 0;
    LUA_RESULT res = { .code = LUA_OK, .message = nullptr };
    const RESULT loaded =
        Vfs_LoadFrom(GameMods_GetVfs(script->mod), script->path, &code, &size);
    if (!IS_OK(loaded)) {
        res.code = LUA_ERRFILE;
        res.message = String_Format("cannot open %s", script->path);
        return res;
    }
    res = LUA_EvalModScript(
        code, size, script->path, GameMods_GetId(script->mod));
    Memory_Free(code);
    return res;
}

RESULT LUA_RunStartupScripts(void)
{
    LUA_FireEvent(LUA_EVENT_STARTUP);

    VECTOR *const paths = Vector_Create(sizeof(M_SCRIPT));
    M_ListStartupScripts(Vfs_GetGameTree(), -1, paths);
    for (int32_t n = 0; n < GameMods_GetCount(); n++) {
        const int32_t i = GameMods_GetMountIndex(n);
        const VFS *const vfs = GameMods_GetVfs(i);
        if (vfs != nullptr) {
            M_ListStartupScripts(vfs, i, paths);
        }
    }

    RESULT result = OK;
    for (int32_t i = 0; i < paths->count; i++) {
        M_SCRIPT *const script = Vector_Get(paths, i);
        const bool from_mod = script->mod >= 0;
        if (IS_OK(result)
            && !(
                from_mod
                && GameMods_GetReason(script->mod) != GAME_MOD_REASON_NONE)) {
            LOG_INFO("Running Lua startup script: %s", script->path);
            m_ScriptDir = script->dir;
            LUA_RESULT res = M_RunScript(script);
            m_ScriptDir = nullptr;
            if (res.code != LUA_OK) {
                if (from_mod) {
                    LOG_ERROR(
                        "Mod %s failed at startup script %s: %s",
                        GameMods_GetId(script->mod), script->path, res.message);
                    GameMods_MarkScriptFailed(script->mod);
                } else {
                    result = FAIL("%s", res.message);
                }
            }
            LUA_FreeResult(&res);
        }
        Memory_FreePointer(&script->path);
        Memory_FreePointer(&script->dir);
    }
    Vector_Free(paths);
    return result;
}

const char *LUA_GetStartupScriptDir(void)
{
    return m_ScriptDir;
}
