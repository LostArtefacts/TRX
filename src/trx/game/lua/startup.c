#include <trx/game/lua/startup.h>

#include <trx/core/log.h>
#include <trx/core/memory.h>
#include <trx/core/strings.h>
#include <trx/core/vector.h>
#include <trx/core/vfs.h>
#include <trx/game/lua/common.h>
#include <trx/game/lua/events/manager.h>
#include <trx/game/paths.h>

#include <string.h>

#define M_ENTRY_POINT "init.lua"
#define M_STARTUP_DIR MOUNT_LUA "/startup"

typedef struct {
    char *path;
    // Directory of the entry point, or null for a loose script.
    char *dir;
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

// Lists the scripts of lua/startup in every layer, loose scripts before the
// subdirectories that have an init.lua. A name in several layers is taken from
// the highest one.
static VECTOR *M_ListStartupScripts(void)
{
    VECTOR *const paths = Vector_Create(sizeof(M_SCRIPT));
    VECTOR *const entries = Vfs_List(M_STARTUP_DIR);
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
            char *const tree = pass == 0
                ? String_Format("%s/%s", M_STARTUP_DIR, entry->name)
                : String_Format(
                      "%s/%s/" M_ENTRY_POINT, M_STARTUP_DIR, entry->name);
            if (!Vfs_Exists(tree)) {
                Memory_Free(tree);
                continue;
            }
            char *const path = tree;
            const M_SCRIPT script = {
                .path = path,
                .dir = pass == 0 ? nullptr : M_GetFolder(path),
            };
            Vector_Add(paths, (void *)&script);
        }
    }
    Vfs_FreeListing(entries);
    return paths;
}

RESULT LUA_RunStartupScripts(void)
{
    LUA_FireEvent(LUA_EVENT_STARTUP);

    RESULT result = OK;
    VECTOR *const paths = M_ListStartupScripts();
    for (int32_t i = 0; i < paths->count; i++) {
        M_SCRIPT *const script = Vector_Get(paths, i);
        if (IS_OK(result)) {
            LOG_INFO("Running Lua startup script: %s", script->path);
            m_ScriptDir = script->dir;
            LUA_RESULT res = LUA_EvalFile(script->path);
            m_ScriptDir = nullptr;
            if (res.code != LUA_OK) {
                result = FAIL("%s", res.message);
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
