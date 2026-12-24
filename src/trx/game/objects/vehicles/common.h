#pragma once

#include <trx/game/items/types.h>
#include <trx/game/music.h>
#include <trx/game/objects/types.h>

#define VEHICLE_TRACK_POOL_SIZE 4

int32_t Vehicle_DoShift(ITEM *vehicle, const XYZ_32 *pos, const XYZ_32 *old);
int32_t Vehicle_GetCollisionAnim(const ITEM *vehicle, XYZ_32 *moved);
void Vehicle_PlayTrackPool(
    const ITEM *item, const char *key_prefix, MUSIC_PLAY_MODE mode);
void Vehicle_PlayOneShotTrackPool(const ITEM *item, const char *key_prefix);
void Vehicle_TestTriggers(const ITEM *lara_item, const ITEM *vehicle_item);
void Vehicle_HandleEvent(ITEM *item, OBJECT_EVENT event, const void *data);

// Returns the floor height below the point of the vehicle at the given
// offsets, and puts that point in pos, kept between the ceiling and the floor.
// Returns NO_HEIGHT where the point is inside the ceiling.
int32_t Vehicle_TestHeight(
    const ITEM *item, int32_t z_off, int32_t x_off, XYZ_32 *pos);
// Blows the vehicle that Lara rides apart, and leaves her off it.
void Vehicle_Explode(ITEM *item);
// Smashes the static objects that a vehicle of the given height drives into,
// if the objects can be smashed by an impact.
void Vehicle_CollideStatics(const ITEM *vehicle, int32_t height);
