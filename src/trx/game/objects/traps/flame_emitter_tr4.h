#pragma once

#include <trx/game/items/types.h>

#include <stdint.h>

// Makes the flame of a TR4 wall flame emitter burn weaker. A fade from 1 to
// 255 sets how much of its strength the flame and its light keep, and 0
// restores the full flame.
void FlameEmitterTR4_SetFade(ITEM *item, int32_t fade);
