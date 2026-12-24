#pragma once

#include <trx/core/result.h>
#include <trx/game/items/types.h>

// Takes the beetle out of the inventory and sets it down where Lara stands.
// Fails, leaving the beetle in the inventory, unless Lara stands still with her
// hands free. On a sector where the beetle can be set down, it walks a mine
// path. Anywhere else, it wobbles, and it blows up once the beetle has no uses
// left.
RESULT ClockworkBeetle_Place(void);

// Whether Lara can pick the beetle up. It walks a mine path out of her reach.
bool ClockworkBeetle_CanPickUp(const ITEM *item);
