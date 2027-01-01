#pragma once

#include <trx/game/items/types.h>
#include <trx/game/types.h>

bool Lara_Draw(const ITEM *item);

// Writes where Lara's light was last sampled, and returns whether she has
// been drawn.
bool Lara_GetLightSamplePos(GAME_VECTOR *out_pos);

// Forgets where Lara's light was last sampled.
void Lara_ResetLightSamplePos(void);
