#pragma once

// What the fake SDL_GetBasePath reports, so a test can say whether a path was
// built from the executable's directory or from somewhere else.
#define FAKE_BASE_PATH "/fake/base"

#include <trx/game/shell/mod.h>

#include <stdint.h>

// Sets the mods that the fake Shell_GetModByName finds, so that a test can
// build a mod chain. The array must outlive the lookups; nullptr clears it.
void FakePaths_SetMods(const SHELL_MOD *mods, int32_t count);
