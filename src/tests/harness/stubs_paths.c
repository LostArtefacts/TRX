// What game/paths.c reaches for outside itself: the game lookup behind the
// extends chain. The games come from the game flow, which is not what a path
// is being tested for.

#include <harness/stubs_paths.h>

#include <trx/game/shell/game.h>
#include <trx/version.h>

#include <stdlib.h>
#include <string.h>

static const SHELL_GAME *m_Games = nullptr;
static int32_t m_GameCount = 0;

void FakePaths_SetGames(const SHELL_GAME *const games, const int32_t count)
{
    m_Games = games;
    m_GameCount = games != nullptr ? count : 0;
}

const SHELL_GAME *Shell_GetGameByName(const char *const name)
{
    for (int32_t i = 0; i < m_GameCount; i++) {
        if (strcmp(m_Games[i].name, name) == 0) {
            return &m_Games[i];
        }
    }
    return nullptr;
}

// Which game the paths expand %tr_version% to. The version lives with the
// engine's globals; a path is tested against one game at a time.
int32_t g_TRVersion = 1;
