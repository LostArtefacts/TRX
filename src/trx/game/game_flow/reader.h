#pragma once

#include <trx/core/result.h>
#include <trx/game/game_flow/types.h>

// Load the game flow from a file.
// Load the game flow from a file, reporting where the file stopped making
// sense.
RESULT GF_LoadFromFile(const char *path);

// Load the game flow from a file.
// Returns false on I/O or parse/validation failure instead of exiting.
bool GF_TryLoadFromFile(const char *path);

// Load and validate path-backed gameflow references for a game.
// Returns false if parsing fails or any required resolved path is missing,
// leaving why in error_out where one is given. Caller must free it with
// Memory_FreePointer().
bool GF_ValidateGame(const char *game_name, const char *path, char **error_out);

// Quick-parse a gameflow file to extract only the game metadata fields
// ("name", "engine", and "extends"). Returns true on success. Caller must
// free meta->name and meta->extends with Memory_FreePointer().
//
// Where error_out is given, a failed read leaves the reason in it, for a
// caller that has to say why the game was passed over. Caller must free it
// with Memory_FreePointer().
bool GF_ReadGameMeta(const char *path, GF_GAME_META *meta, char **error_out);
