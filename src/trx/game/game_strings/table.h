#pragma once

#include <trx/core/result.h>
#include <trx/game/game_flow/types.h>

#include <stdint.h>

void GameStringTable_Init(void);
void GameStringTable_Shutdown(void);

RESULT GameStringTable_Load(
    const char *name, const char *data, size_t size, bool load_levels);
void GameStringTable_Apply(const GF_LEVEL *level);
