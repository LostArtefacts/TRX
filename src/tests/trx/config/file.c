// How the settings file carries the options that sit at their whole dotted
// path, such as the options of a mod.

#include <harness/harness.h>

#include <trx/config/common.h>
#include <trx/config/file.h>
#include <trx/config/legacy.h>
#include <trx/config/option.h>
#include <trx/config/priv.h>
#include <trx/config/registry.h>
#include <trx/config/section.h>
#include <trx/core/json.h>
#include <trx/core/json/util/file.h>
#include <trx/core/memory.h>
#include <trx/core/strings/common.h>
#include <trx/core/vfs.h>

#include <string.h>

static CONFIG_OPTION m_Options[] = {
    {
        .name = "mods.bfg.enabled",
        .flags = CONFIG_OPTION_NESTED,
        .value = { .type = TVT_BOOL, .as_bool = false },
        .base_value = { .type = TVT_BOOL, .as_bool = false },
    },
    {
        .name = "visuals.fov",
        .value = { .type = TVT_S32, .as_int = 90 },
        .base_value = { .type = TVT_S32, .as_int = 90 },
    },
};
static CONFIG_OPTION *m_View[] = { &m_Options[0], &m_Options[1], nullptr };

// What the file held before the write, as text.
static const char *m_OldText;

static JSON_VALUE *m_Written;

static const JSON_VALUE *M_FindEnforced(
    const char *const text, const char *const name)
{
    static JSON_VALUE *root = nullptr;
    JSON_ValueFree(root);
    root = JSON_Parse(text, strlen(text));
    return ConfigFile_FindEnforced(JSON_ValueAsObject(root), name);
}

static void M_Dump(JSON_OBJECT *const root_obj)
{
    ConfigFile_DumpOptions(root_obj);
}

void Config_ReportChange(const CONFIG_OPTION *const option, const bool persist)
{
}

bool String_ParseInteger(const char *const value, int32_t *const target)
{
    return false;
}

bool String_ParseRGB888(const char *const value, RGB_888 *const target)
{
    return false;
}

const char *Config_ResolveOptionName(const char *const name)
{
    const char *const dot = strrchr(name, '.');
    return dot != nullptr ? dot + 1 : name;
}

CONFIG_OPTION *const *Config_GetOptions(void)
{
    return m_View;
}

CONFIG_OPTION *Config_FindOption(const char *const path)
{
    for (CONFIG_OPTION *const *opt = m_View; *opt != nullptr; opt++) {
        if (strcmp((*opt)->name, path) == 0) {
            return *opt;
        }
    }
    return nullptr;
}

bool Config_Section_OwnsKey(const char *const key)
{
    return false;
}

bool ConfigLegacy_IsKey(const char *const name)
{
    return strcmp(name, "bfg_enabled") == 0;
}

char *ConfigLegacy_GetFlatKey(const char *const name)
{
    return Memory_DupStr(
        strcmp(name, "mods.bfg.enabled") == 0 ? "bfg_enabled" : "x");
}

RESULT JSONFile_Read(const char *const path, JSON_VALUE **const out)
{
    *out = m_OldText != nullptr ? JSON_Parse(m_OldText, strlen(m_OldText))
                                : nullptr;
    return OK;
}

RESULT JSONFile_Write(const char *const path, JSON_VALUE *const value)
{
    JSON_ValueFree(m_Written);
    m_Written = JSON_ValueCopy(value);
    return OK;
}

bool Vfs_Exists(const char *const path)
{
    return true;
}

TEST(a_nested_option_is_found_at_its_whole_path)
{
    JSON_VALUE *const root = JSON_Parse(
        "{\"mods\":{\"bfg\":{\"enabled\":true}},\"enabled\":false}", 49);
    const JSON_VALUE *const value = ConfigFile_FindValue(
        JSON_ValueAsObject(root), "mods.bfg.enabled", true);
    CHECK(JSON_ValueIsTrue(value));
    CHECK(
        ConfigFile_FindValue(JSON_ValueAsObject(root), "mods.gun.enabled", true)
        == nullptr);
    CHECK(
        ConfigFile_FindValue(
            JSON_ValueAsObject(root), "mods.gun.enabled", false)
        == JSON_ObjectGetValue(JSON_ValueAsObject(root), "enabled"));
    JSON_ValueFree(root);
}

TEST(the_game_flow_enforces_a_switch_on_or_off)
{
    CHECK(JSON_ValueIsTrue(M_FindEnforced(
        "{\"enforced_config\":{\"mods.bfg.enabled\":true}}",
        "mods.bfg.enabled")));
    CHECK(JSON_ValueIsFalse(M_FindEnforced(
        "{\"enforced_config\":{\"mods.bfg.enabled\":false}}",
        "mods.bfg.enabled")));
}

TEST(the_game_flow_enforces_a_switch_by_its_flat_key)
{
    CHECK(JSON_ValueIsFalse(M_FindEnforced(
        "{\"enforced_config\":{\"bfg_enabled\":false}}", "mods.bfg.enabled")));
}

TEST(the_game_flow_says_nothing_of_a_switch_it_does_not_name)
{
    CHECK(
        M_FindEnforced(
            "{\"enforced_config\":{\"mods.bfg.enabled\":false}}",
            "mods.gun.enabled")
        == nullptr);
    CHECK(M_FindEnforced("{\"other\":1}", "mods.bfg.enabled") == nullptr);
}

TEST(the_game_flow_holds_a_switch_by_its_dotted_or_flat_key)
{
    const char *const texts[] = {
        "{\"enforced_config\":{\"mods.bfg.enabled\":true}}",
        "{\"enforced_config\":{\"bfg_enabled\":true}}",
    };
    for (size_t i = 0; i < sizeof(texts) / sizeof(texts[0]); i++) {
        m_Options[0].value.as_bool = false;
        m_OldText = texts[i];
        CHECK(IS_OK(ConfigFile_Read("settings.json5", "gameflow.json5")));
        ConfigFile_ApplyEnforcedTo(&m_Options[0]);
        CHECK(m_Options[0].value.as_bool);
        Config_Option_ReleaseHolds(&m_Options[0]);
        ConfigFile_Forget();
    }
    m_OldText = nullptr;
}

TEST(a_nested_option_is_dumped_as_nested_objects)
{
    m_Options[0].value.as_bool = true;
    JSON_OBJECT *const root = JSON_ObjectNew();
    M_Dump(root);
    const JSON_OBJECT *const mods = JSON_ObjectGetObject(root, "mods");
    const JSON_OBJECT *const bfg = JSON_ObjectGetObject(mods, "bfg");
    CHECK(JSON_ObjectGetBool(bfg, "enabled", false));
    CHECK(JSON_ObjectGetValue(root, "enabled") == nullptr);
    CHECK(JSON_ObjectGetValue(root, "fov") != nullptr);
    JSON_ObjectFree(root);
}

TEST(the_write_keeps_what_another_game_saved_under_the_same_object)
{
    m_Options[0].value.as_bool = true;
    m_OldText =
        "{\"bfg_enabled\":true,\"other\":1,"
        "\"mods\":{\"bfg\":{\"enabled\":false},\"gun\":{\"fast\":true}}}";
    CHECK(IS_OK(ConfigFile_Write("settings.json5", M_Dump)));

    const JSON_OBJECT *const root = JSON_ValueAsObject(m_Written);
    const JSON_OBJECT *const mods = JSON_ObjectGetObject(root, "mods");
    CHECK(JSON_ObjectGetBool(
        JSON_ObjectGetObject(mods, "bfg"), "enabled", false));
    CHECK(JSON_ObjectGetBool(JSON_ObjectGetObject(mods, "gun"), "fast", false));
    CHECK(JSON_ObjectGetValue(root, "bfg_enabled") == nullptr);
    CHECK(JSON_ObjectGetValue(root, "other") != nullptr);
    JSON_ValueFree(m_Written);
    m_Written = nullptr;
}

TEST(an_option_reads_the_file_under_its_legacy_name)
{
    CONFIG_OPTION option = {
        .name = "mods.m.enabled",
        .legacy_name = "old_flag",
        .flags = CONFIG_OPTION_NESTED,
        .value = { .type = TVT_BOOL, .as_bool = true },
        .base_value = { .type = TVT_BOOL, .as_bool = true },
        .default_value = { .type = TVT_BOOL, .as_bool = true },
    };
    m_OldText = "{\"old_flag\": false}";
    CHECK(Result_Absorb(ConfigFile_Read("settings", nullptr)));
    ConfigFile_ApplyFileValueTo(&option);
    CHECK(!option.value.as_bool);

    m_OldText = "{\"old_flag\": false, \"mods\": {\"m\": {\"enabled\": true}}}";
    CHECK(Result_Absorb(ConfigFile_Read("settings", nullptr)));
    ConfigFile_ApplyFileValueTo(&option);
    CHECK(option.value.as_bool);
    m_OldText = nullptr;
}

TEST(the_enforced_config_holds_an_option_under_its_name_or_legacy_name)
{
    CONFIG_OPTION held = {
        .name = "mods.m.enabled",
        .legacy_name = "old_flag",
        .flags = CONFIG_OPTION_NESTED,
        .value = { .type = TVT_BOOL, .as_bool = true },
        .base_value = { .type = TVT_BOOL, .as_bool = true },
        .default_value = { .type = TVT_BOOL, .as_bool = true },
    };
    CONFIG_OPTION also_held = held;
    m_OldText = "{\"enforced_config\": {\"old_flag\": false}}";
    CHECK(Result_Absorb(ConfigFile_Read("settings", "gameflow")));
    ConfigFile_ApplyEnforcedTo(&held);
    CHECK(held.hold_depth == 1);
    CHECK(!held.value.as_bool);

    m_OldText = "{\"enforced_config\": {\"mods.m.enabled\": false}}";
    CHECK(Result_Absorb(ConfigFile_Read("settings", "gameflow")));
    ConfigFile_ApplyEnforcedTo(&also_held);
    CHECK(also_held.hold_depth == 1);
    CHECK(!also_held.value.as_bool);
    m_OldText = nullptr;
}
