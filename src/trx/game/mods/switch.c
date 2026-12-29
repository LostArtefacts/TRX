#include <trx/game/mods/switch.h>

static bool M_IsBool(const JSON_VALUE *const value)
{
    return JSON_ValueIsTrue(value) || JSON_ValueIsFalse(value);
}

bool GameModSwitch_Resolve(
    const JSON_VALUE *const current, const JSON_OBJECT *const settings,
    const JSON_OBJECT *const gameflow, const char *const old_key,
    const bool default_value)
{
    if (old_key != nullptr) {
        const JSON_OBJECT *const enforced =
            JSON_ObjectGetObject(gameflow, "enforced_config");
        const JSON_VALUE *const held = enforced != nullptr
            ? JSON_ObjectGetValue(enforced, old_key)
            : nullptr;
        if (M_IsBool(held)) {
            return JSON_ValueIsTrue(held);
        }
    }
    if (M_IsBool(current)) {
        return JSON_ValueIsTrue(current);
    }
    if (old_key != nullptr && settings != nullptr) {
        const JSON_VALUE *const old = JSON_ObjectGetValue(settings, old_key);
        if (M_IsBool(old)) {
            return JSON_ValueIsTrue(old);
        }
    }
    return default_value;
}
