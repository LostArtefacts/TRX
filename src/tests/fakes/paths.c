#include <trx/game/paths.h>

const char *GamePath_PeekResolve(
    const GAME_DYNAMIC_PATH path, const char *const rel)
{
    return rel;
}

const char *GamePath_TryResolve(
    const GAME_DYNAMIC_PATH path, const char *const rel)
{
    return rel;
}
const char *g_GamePathFmvExtensions[] = { nullptr };
const char *g_GamePathImageExtensions[] = { nullptr };
