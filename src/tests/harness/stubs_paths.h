#pragma once

#include <trx/game/shell/mod.h>

#include <stdint.h>

// Sets the mods that the fake Shell_GetModByName finds, so that a test can
// build a mod chain. The array must outlive the lookups; nullptr clears it.
void FakePaths_SetMods(const SHELL_MOD *mods, int32_t count);
