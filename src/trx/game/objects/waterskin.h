#pragma once

#include <trx/game/objects/ids.h>

#include <stdint.h>

// Reports whether an inventory entry is a waterskin.
bool Waterskin_IsOption(OBJECT_ID option_id);

// Returns how many litres a waterskin holds when full, or 0 for an object
// that is not a waterskin.
int32_t Waterskin_GetCapacity(OBJECT_ID option_id);

// Returns how many litres a waterskin pickup holds, or -1 for an object
// that is not one. The inventory entry of a waterskin is not a pickup.
int32_t Waterskin_GetPickupLitres(OBJECT_ID object_id);

// Returns the pickup that shows a waterskin holding the given litres.
OBJECT_ID Waterskin_GetPickup(OBJECT_ID option_id, int32_t litres);

// Shows each waterskin of the inventory as the pickup that holds the litres
// Lara has in it.
void Waterskin_RefreshModels(void);
