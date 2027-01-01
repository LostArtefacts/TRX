// The mods surface. The assertions live in mods.lua.
//
// The list of mods is what a mount found. The fake below is that list.

#include <harness/fake_calls.h>
#include <harness/lua_surface.h>
#include <trx/core/memory.h>
#include <trx/game/mods.h>
#include <trx/game/mods/description.h>

typedef struct {
    const char *id;
    const char *name;
    const char *description;
    bool enabled;
    bool has_switch;
    const char *tab;
    const char *after;
} M_MOD;

static const M_MOD m_Mods[] = {
    { "bfg", "BFG9000", "Adds a joke weapon.", true, false, nullptr, nullptr },
    { "gun", nullptr, nullptr, false, true, "sound_misc", "audio.some_key" },
};

static bool m_ScriptFailed[2] = {};

static int M_FakeReset(lua_State *const L)
{
    FakeCalls_Reset();
    m_ScriptFailed[0] = false;
    m_ScriptFailed[1] = false;
    return 0;
}

static int M_FakeFailScript(lua_State *const L)
{
    m_ScriptFailed[luaL_checkinteger(L, 1)] = true;
    return 0;
}

static void M_PushFake(lua_State *const L)
{
    lua_pushcfunction(L, M_FakeFailScript);
    lua_setfield(L, -2, "fail_script");
}

int32_t GameMods_GetCount(void)
{
    return 2;
}

const char *GameMods_GetId(const int32_t index)
{
    return m_Mods[index].id;
}

bool GameMods_IsEnabled(const int32_t index)
{
    return m_Mods[index].enabled;
}

bool GameMods_HasScriptFailed(const int32_t index)
{
    return m_ScriptFailed[index];
}

bool GameMods_HasSwitch(const int32_t index)
{
    return m_Mods[index].has_switch;
}

GAME_MOD_REASON GameMods_GetReason(const int32_t index)
{
    return m_Mods[index].enabled ? GAME_MOD_REASON_NONE
                                 : GAME_MOD_REASON_SWITCHED_OFF;
}

const GAME_MOD_MISSING *GameMods_GetMissing(const int32_t index)
{
    static const GAME_MOD_MISSING missing = {
        .id = "base",
        .index = GAME_MOD_NONE,
        .reason = GAME_MOD_REASON_NOT_INSTALLED,
    };
    return m_Mods[index].enabled ? nullptr : &missing;
}

char *GameModDescription_GetReasonText(
    const int32_t index, const char *const lang)
{
    return m_Mods[index].enabled
        ? nullptr
        : Memory_DupStr("It needs the mod base, which is not installed.");
}

const char *GameMods_GetTab(const int32_t index)
{
    const char *const tab = m_Mods[index].tab;
    return tab != nullptr ? tab : "gameplay_mods";
}

const char *GameMods_GetAfter(const int32_t index)
{
    return m_Mods[index].after;
}

char *GameMods_GetName(const int32_t index, const char *const lang)
{
    const char *const name = m_Mods[index].name;
    return Memory_DupStr(name != nullptr ? name : m_Mods[index].id);
}

char *GameMods_GetDescription(const int32_t index, const char *const lang)
{
    const char *const description = m_Mods[index].description;
    return description != nullptr ? Memory_DupStr(description) : nullptr;
}

int main(void)
{
    const LUA_SURFACE_TEST test = {
        .fake_reset = M_FakeReset,
        .push_fake = M_PushFake,
        .module = "mods",
        .deps = { "locale", nullptr },
        .tests = "trx/mods",
        .seal = true,
    };
    return LuaSurface_Run(&test);
}
