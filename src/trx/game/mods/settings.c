#include <trx/game/mods/settings.h>

#include <trx/config/common.h>
#include <trx/config/file.h>
#include <trx/config/legacy.h>
#include <trx/config/option.h>
#include <trx/config/registry.h>
#include <trx/core/json.h>
#include <trx/core/json/util/file.h>
#include <trx/core/log.h>
#include <trx/core/memory.h>
#include <trx/core/strings.h>
#include <trx/core/vfs.h>
#include <trx/game/events.h>
#include <trx/game/game_strings/entries.h>
#include <trx/game/game_strings/manager.h>
#include <trx/game/locale/common.h>
#include <trx/game/mods.h>
#include <trx/game/mods/description.h>
#include <trx/game/mods/switch.h>
#include <trx/game/paths.h>
#include <trx/game/shell/common.h>
#include <trx/game/shell/game.h>
#include <trx/version.h>

static int32_t m_StringsListener = -1;
static int32_t m_StartupEndListener = -1;

// Reads the saved values from the settings file, because the mods mount
// before the settings are read. What the game flow enforces wins over the
// file.
static void M_DeclareSettings(
    GAME_MOD_SETTING *const settings, const int32_t count)
{
    char *const path = String_Format(MOUNT_CFG "/TR%dX.json5", g_TRVersion);
    JSON_VALUE *root = nullptr;
    if (Vfs_Exists(path)) {
        Result_Absorb(JSONFile_Read(path, &root));
    }
    Memory_Free(path);
    const JSON_OBJECT *const obj = JSON_ValueAsObject(root);

    JSON_VALUE *flow_root = nullptr;
    const SHELL_ARGS *const args = Shell_GetArgs();
    if (args != nullptr && args->startup.game != nullptr) {
        const char *const flow_path = Shell_GetGameFlowPath(args->startup.game);
        if (flow_path != nullptr) {
            Result_Absorb(JSONFile_Read(flow_path, &flow_root));
        }
    }
    const JSON_OBJECT *const flow_obj = JSON_ValueAsObject(flow_root);

    for (int32_t i = 0; i < count; i++) {
        GAME_MOD_SETTING *const setting = &settings[i];
        if (Config_FindOption(setting->key) == nullptr
            && Config_Register(&(CONFIG_OPTION_DESC) {
                   .name = setting->key,
                   .legacy_name = setting->old_key,
                   .nested = true,
                   .default_value = { .type = TVT_BOOL, .as_bool = true },
               })
                == nullptr) {
            continue;
        }
        const JSON_VALUE *value = ConfigFile_FindValue(obj, setting->key, true);
        if (value == nullptr && obj != nullptr) {
            char *const flat_key = ConfigLegacy_GetFlatKey(setting->key);
            value = JSON_ObjectGetValue(obj, flat_key);
            Memory_Free(flat_key);
        }
        const JSON_VALUE *const held =
            ConfigFile_FindEnforced(flow_obj, setting->key);
        if (held != nullptr) {
            value = held;
        }
        setting->value = GameModSwitch_Resolve(
            value, obj, flow_obj, setting->old_key, setting->value);
    }
    JSON_ValueFree(flow_root);
    JSON_ValueFree(root);
}

// Gives each switch its title and description again. A reload of the strings
// takes back every override, and a failed startup script changes the reason
// of a mod. The strings files of a mod that is switched off are not loaded, so
// the text comes from the files of the mod itself.
static void M_Refresh(const EVENT *const event, void *const data)
{
    const char *const lang = Locale_GetCode(LOCALE_ROLE_TEXT);
    for (int32_t i = 0; i < GameMods_GetCount(); i++) {
        const char *const setting_key = GameMods_GetSettingKey(i);
        if (setting_key == nullptr) {
            continue;
        }

        char *const title_key = String_Format("settings/%s/title", setting_key);
        char *const title = GameMods_GetName(i, lang);
        GameString_Override(title_key, title);
        Memory_Free(title);
        Memory_Free(title_key);

        char *const description_key =
            String_Format("settings/%s/description", setting_key);
        char *const text = GameModDescription_Build(i, lang);
        GameString_Override(description_key, text);
        Memory_Free(text);
        Memory_Free(description_key);
    }
}

void GameModSettings_Init(void)
{
    GameMods_SetSettingsFunc(M_DeclareSettings);
    if (m_StringsListener == -1) {
        m_StringsListener =
            GameStringManager_SubscribeChanges(M_Refresh, nullptr);
    }
    if (m_StartupEndListener == -1) {
        m_StartupEndListener = GameEvent_Subscribe(
            GAME_EVENT_STARTUP_END, nullptr, M_Refresh, nullptr);
    }
}
