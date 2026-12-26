#include <trx/game/shell/state.h>

#include <trx/core/json.h>
#include <trx/core/json/util/file.h>
#include <trx/core/memory.h>
#include <trx/core/strings.h>
#include <trx/game/paths.h>
#include <trx/game/shell.h>

#include <string.h>

#define M_LAST_PLAYED_MOD_KEY "last_played_mod"
#define M_STATE_PATH MOUNT_CFG "/shell.json5"

static char *m_LastPlayedMod = nullptr;

__attribute__((destructor)) static void M_Shutdown(void)
{
    Memory_FreePointer(&m_LastPlayedMod);
}

static void M_LoadState(void)
{
    if (m_LastPlayedMod != nullptr) {
        return;
    }

    JSON_VALUE *root = nullptr;
    SHOULD(
        JSONFile_Read(M_STATE_PATH, &root),
        "TRX starts as though it had not run before");
    if (root == nullptr) {
        return;
    }

    JSON_OBJECT *const root_obj = JSON_ValueAsObject(root);
    const char *const mod_name =
        JSON_ObjectGetString(root_obj, M_LAST_PLAYED_MOD_KEY, nullptr);
    if (mod_name != nullptr) {
        m_LastPlayedMod = Memory_DupStr(mod_name);
    }

    JSON_ValueFree(root);
}

const char *ShellState_GetLastPlayedMod(void)
{
    M_LoadState();
    return m_LastPlayedMod;
}

void ShellState_RememberLastPlayedMod(const char *const mod_name)
{
    if (mod_name == nullptr) {
        return;
    }

    M_LoadState();
    if (m_LastPlayedMod != nullptr && strcmp(m_LastPlayedMod, mod_name) == 0) {
        return;
    }

    Memory_FreePointer(&m_LastPlayedMod);
    m_LastPlayedMod = Memory_DupStr(mod_name);

    JSON_OBJECT *const root_obj = JSON_ObjectNew();
    JSON_ObjectAppendString(root_obj, M_LAST_PLAYED_MOD_KEY, m_LastPlayedMod);

    JSON_VALUE *const root = JSON_ValueFromObject(root_obj);
    SHOULD(JSONFile_Write(M_STATE_PATH, root));
    JSON_ValueFree(root);
}
