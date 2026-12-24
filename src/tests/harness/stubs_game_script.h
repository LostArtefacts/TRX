#pragma once

#include <trx/game/paths.h>

typedef enum {
    FAKE_SCRIPT_GAME_MODULE,
    FAKE_SCRIPT_COMMON_MODULE,
    FAKE_SCRIPT_ENGINE_SCRIPT,
    FAKE_SCRIPT_NUMBER_OF,
} FAKE_SCRIPT_SOURCE;

// Points one of the script resolvers at a directory, so a test can hand
// require() real files. A source with no directory set resolves nothing, which
// is what a test running no scripts wants.
// Returns an open file that holds text, for File_Close to release.
TRX_FILE *FakeGameScript_NewFile(const char *text);

void FakeGameScript_SetScriptDir(FAKE_SCRIPT_SOURCE source, const char *dir);

// Sets the game chain, highest layer first. Pass nullptr for the default chain,
// which holds tr1 only.
void FakeGameScript_SetGameChain(const char *const *chain, int32_t count);

// Set the directory for relative names. Pass nullptr for a loose script.
void FakeGameScript_SetOwnDir(const char *dir);
