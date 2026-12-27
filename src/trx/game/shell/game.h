#pragma once

#include <trx/core/result.h>

#include <stdint.h>

typedef enum {
    GAME_TYPE_BASE,
    GAME_TYPE_EXPANSION_PACK,
    GAME_TYPE_MISC,
    GAME_TYPE_DIRECT_LEVEL,
    GAME_TYPE_CUSTOM,
} SHELL_GAME_TYPE;

typedef struct {
    char *name;
    char *title;
    SHELL_GAME_TYPE type;
    int32_t engine_version;
    char *base_game;
    bool is_available;
    bool is_valid;
} SHELL_GAME;

RESULT Shell_ScanAvailableGames(void);

// Why the scan passed over the game directories it could not use, one per
// line, or nullptr where it passed over none. Points at the file and, for a
// gameflow that would not parse, the line and column it stopped at.
const char *Shell_GetGameRejections(void);

// The same for one game by name, or nullptr where nothing passed it over.
const char *Shell_GetGameRejection(const char *game_name);
void Shell_ValidateGames(void);
int32_t Shell_GetGameCount(void);
const SHELL_GAME *Shell_GetGame(int32_t index);
const SHELL_GAME *Shell_GetGameByName(const char *name);
const SHELL_GAME *Shell_SelectStartupGame(int32_t engine_version);
const SHELL_GAME *Shell_GetGameByType(
    SHELL_GAME_TYPE type, int32_t engine_version);
bool Shell_CanSwitchToGame(const SHELL_GAME *game);
bool Shell_IsCurrentGame(const char *name);

const char *Shell_GetGameFlowPath(const SHELL_GAME *game);
