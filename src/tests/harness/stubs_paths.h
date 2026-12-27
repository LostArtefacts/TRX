#pragma once

#include <trx/game/shell/game.h>

#include <stdint.h>

// Sets the games that the fake Shell_GetGameByName finds, so that a test can
// build an extends chain. The array must outlive the lookups; nullptr clears
// it.
void FakePaths_SetGames(const SHELL_GAME *games, int32_t count);
