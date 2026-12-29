#include <harness/harness.h>

#include <trx/core/json.h>
#include <trx/game/mods/switch.h>

#include <string.h>

static bool M_Resolve(
    const char *const current, const char *const settings,
    const char *const gameflow, const char *const old_key)
{
    JSON_VALUE *const current_value =
        current != nullptr ? JSON_Parse(current, strlen(current)) : nullptr;
    JSON_VALUE *const settings_value =
        settings != nullptr ? JSON_Parse(settings, strlen(settings)) : nullptr;
    JSON_VALUE *const flow_value =
        gameflow != nullptr ? JSON_Parse(gameflow, strlen(gameflow)) : nullptr;
    const bool result = GameModSwitch_Resolve(
        current_value, JSON_ValueAsObject(settings_value),
        JSON_ValueAsObject(flow_value), old_key, true);
    JSON_ValueFree(current_value);
    JSON_ValueFree(settings_value);
    JSON_ValueFree(flow_value);
    return result;
}

TEST(the_old_key_of_the_settings_file_sets_the_switch)
{
    CHECK(!M_Resolve(nullptr, "{\"old_flag\": false}", nullptr, "old_flag"));
    CHECK(M_Resolve(nullptr, "{\"old_flag\": true}", nullptr, "old_flag"));
    CHECK(M_Resolve(nullptr, "{}", nullptr, "old_flag"));
}

TEST(the_new_key_wins_over_the_old_key)
{
    CHECK(M_Resolve("true", "{\"old_flag\": false}", nullptr, "old_flag"));
    CHECK(!M_Resolve("false", "{\"old_flag\": true}", nullptr, "old_flag"));
}

TEST(the_old_key_in_enforced_config_holds_the_switch)
{
    const char *const flow = "{\"enforced_config\": {\"old_flag\": false}}";
    CHECK(!M_Resolve(nullptr, nullptr, flow, "old_flag"));
    CHECK(!M_Resolve("true", "{\"old_flag\": true}", flow, "old_flag"));
}

TEST(the_new_key_in_enforced_config_is_ignored)
{
    const char *const flow =
        "{\"enforced_config\": {\"mods.m.enabled\": false, \"m\": false}}";
    CHECK(M_Resolve(nullptr, nullptr, flow, "old_flag"));
    CHECK(M_Resolve("true", nullptr, flow, "old_flag"));
}

TEST(without_an_old_key_nothing_falls_back)
{
    const char *const flow = "{\"enforced_config\": {\"old_flag\": false}}";
    CHECK(M_Resolve(nullptr, "{\"old_flag\": false}", flow, nullptr));
    CHECK(!M_Resolve("false", nullptr, nullptr, nullptr));
}
