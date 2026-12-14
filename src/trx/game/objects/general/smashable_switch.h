#pragma once

#include <trx/game/items/types.h>

// Sets off a smashable switch that a shot hit, which plays its animation and
// fires its trigger. Does nothing after the first shot.
void SmashableSwitch_Shoot(int16_t item_num);
