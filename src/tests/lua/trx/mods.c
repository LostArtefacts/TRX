// The mods surface. The assertions live in mods.lua.
//
// The list of mods is what a mount found. The fake below is that list.

#include <harness/fake_calls.h>
#include <harness/lua_surface.h>
#include <trx/core/memory.h>
#include <trx/game/mods.h>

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

static int M_FakeReset(lua_State *const L)
{
    FakeCalls_Reset();
    return 0;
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

bool GameMods_HasSwitch(const int32_t index)
{
    return m_Mods[index].has_switch;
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
        .module = "mods",
        .deps = { "locale", nullptr },
        .tests = "trx/mods",
        .seal = true,
    };
    return LuaSurface_Run(&test);
}
