#pragma once

#include <trx/game/items/types.h>
#include <trx/game/lara/skin/enum.h>
#include <trx/game/objects/ids.h>

#include <stdint.h>

// Starts the animation in which Lara uses a waterskin of the inventory. She
// fills it where her feet are in water and it is not full, and pours it out
// where it holds water. Returns whether she started one.
bool Lara_Pour_UseWaterskin(OBJECT_ID option_id);

// Reports whether Lara pours something, which is the case until the
// animation ends.
bool Lara_Pour_IsPouring(void);

// Reports whether Lara pours with the given container.
bool Lara_Pour_IsHolding(LARA_SKIN_EXTRA_MESH mesh);

// Returns how many litres the pour in progress gives to the object it falls on.
int32_t Lara_Pour_GetLitres(void);

// Frees Lara's hands when an animation of the pour ends. Runs on each frame
// of the controlled state.
void Lara_Pour_Update(ITEM *lara_item);

// Puts the container that Lara pours with in her left hand, if she pours
// something.
void Lara_Pour_SwapHandTo(void);
// Takes the container out of her left hand, if she holds one.
void Lara_Pour_Drop(void);
