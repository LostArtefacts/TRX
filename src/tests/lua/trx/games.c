// The games surface. The assertions live in games.lua.
//
// The shell scans the games once and hands out const pointers into a fixed
// list; the fake below is that list, plus the startup game the args carry.

#include <harness/fake_calls.h>
#include <harness/lua_surface.h>

#include <trx/game/game_flow.h>
#include <trx/game/shell/args.h>
#include <trx/game/shell/game.h>

#include <string.h>

static SHELL_GAME m_Games[] = {
    {
        .name = "base",
        .title = "Base Game",
        .type = GAME_TYPE_BASE,
        .engine_version = 4,
        .base_game = nullptr,
        .is_available = true,
        .is_valid = true,
    },
    {
        .name = "extra",
        .title = "Extra",
        .type = GAME_TYPE_CUSTOM,
        .engine_version = 4,
        .base_game = "base",
        .is_available = true,
        .is_valid = false,
    },
};

static SHELL_ARGS m_Args = { .startup = { .game = &m_Games[0] } };

static const char *m_RequestedGame;

static int M_FakeReset(lua_State *const L)
{
    FakeCalls_Reset();
    m_RequestedGame = nullptr;
    return 0;
}

int32_t Shell_GetGameCount(void)
{
    return 2;
}

const SHELL_GAME *Shell_GetGame(const int32_t index)
{
    if (index < 0 || index >= 2) {
        return nullptr;
    }
    return &m_Games[index];
}

const SHELL_ARGS *Shell_GetArgs(void)
{
    return &m_Args;
}

const SHELL_GAME *Shell_GetGameByName(const char *const name)
{
    for (int32_t i = 0; i < 2; i++) {
        if (strcmp(m_Games[i].name, name) == 0) {
            return &m_Games[i];
        }
    }
    return nullptr;
}

// A game can be switched to when it is valid and is not
// a single level loaded on its own.
bool Shell_CanSwitchToGame(const SHELL_GAME *const game)
{
    return game != nullptr && game->is_valid
        && game->type != GAME_TYPE_DIRECT_LEVEL;
}

void Shell_RequestGameSwitch(const char *const game_name)
{
    m_RequestedGame = game_name;
}

void GF_OverrideCommand(const GF_COMMAND command, const bool immediate)
{
}

bool UI_Takeover_IsAnyHeld(void)
{
    return false;
}

bool LUA_Console_IsRunningCommand(void)
{
    return false;
}

int main(void)
{
    const LUA_SURFACE_TEST test = {
        .fake_reset = M_FakeReset,
        .module = "games",
        .tests = "trx/games",
        .seal = true,
    };
    return LuaSurface_Run(&test);
}
