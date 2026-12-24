// What game/paths.c reaches for outside itself: the executable's directory,
// which the shell reports through SDL, and the mod lookup behind the mod
// chain. SDL is not linked here, and the mods come from the game flow, which
// is not what a path is being tested for.

#include <harness/stubs_paths.h>

#include <trx/core/shell.h>
#include <trx/game/shell/mod.h>
#include <trx/version.h>

#include <stdlib.h>
#include <string.h>

static const SHELL_MOD *m_Mods = nullptr;
static int32_t m_ModCount = 0;

void FakePaths_SetMods(const SHELL_MOD *const mods, const int32_t count)
{
    m_Mods = mods;
    m_ModCount = mods != nullptr ? count : 0;
}

const SHELL_MOD *Shell_GetModByName(const char *const name)
{
    for (int32_t i = 0; i < m_ModCount; i++) {
        if (strcmp(m_Mods[i].name, name) == 0) {
            return &m_Mods[i];
        }
    }
    return nullptr;
}

char *Shell_GetBasePath(void)
{
    return strdup(FAKE_BASE_PATH "/");
}

// Which game the paths expand %tr_version% to. The version lives with the
// engine's globals; a path is tested against one game at a time.
int32_t g_TRVersion = 1;
