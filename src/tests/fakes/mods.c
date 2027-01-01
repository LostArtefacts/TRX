// The mods of the game with none found, so a test drives the real mods
// surface with an empty list.

#include <trx/game/mods.h>

int32_t GameMods_GetCount(void)
{
    return 0;
}

const char *GameMods_GetId(const int32_t index)
{
    return nullptr;
}

const char *GameMods_GetTab(const int32_t index)
{
    return nullptr;
}

const char *GameMods_GetAfter(const int32_t index)
{
    return nullptr;
}

bool GameMods_IsEnabled(const int32_t index)
{
    return false;
}

bool GameMods_HasScriptFailed(const int32_t index)
{
    return false;
}

bool GameMods_HasSwitch(const int32_t index)
{
    return false;
}

char *GameMods_GetName(const int32_t index, const char *const lang)
{
    return nullptr;
}

char *GameMods_GetDescription(const int32_t index, const char *const lang)
{
    return nullptr;
}
