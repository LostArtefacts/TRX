#pragma once

#include <trx/game/rooms/enum.h>
#include <trx/game/rooms/types.h>

BOUNDS_32 Room_GetRoomBounds(const ROOM *room);

// Returns whether the box reaches through the portal into the room behind it.
// Wall portals match on full bounds intersection. Floor and ceiling portals
// match when the box stands over the opening and crosses the portal plane.
// Portal bounds must already be finalized.
bool Room_BoundsReachPortal(const BOUNDS_32 *bounds, const PORTAL *portal);
SECTOR *Room_GetSector(XYZ_32 pos, int16_t *room_num);
SECTOR *Room_GetSectorOnWalkable(XYZ_32 pos, int16_t *room_num);
SECTOR *Room_GetWorldSector(const ROOM *room, int32_t x_pos, int32_t z_pos);
SECTOR *Room_GetUnitSector(
    const ROOM *room, int32_t x_sector, int32_t z_sector);
SECTOR *Room_GetPitSector(const SECTOR *sector, int32_t x, int32_t z);
SECTOR *Room_GetSkySector(const SECTOR *sector, int32_t x, int32_t z);

void Room_SetAbyssHeight(int32_t height);
bool Room_IsAbyssHeight(int32_t height);

HEIGHT_TYPE Room_GetHeightType(void);
XZ_16 Room_GetTiltType(const SECTOR *sector, XYZ_32 pos);

int32_t Room_GetHeight(const SECTOR *sector, XYZ_32 pos);
// Returns the last sector that a floor height query hit outside of a wall.
// Tracked only while gameplay.enable_remote_triggers is on; otherwise null.
const SECTOR *Room_GetLastProbedSector(void);
// Limits the tracker to the part of a game tick that the original game
// probes in, from the items up to the camera.
void Room_SetProbeTracking(bool enabled);
// Stops tracking and forgets the last probed sector, which a new level or a
// loaded game leaves dangling.
void Room_ResetProbeTracking(void);
// Same as Room_GetHeight, but leaves the tracker of the last probed sector
// alone. Used by queries that the original game does not make.
int32_t Room_GetHeightUntracked(const SECTOR *sector, XYZ_32 pos);
int32_t Room_GetHeightEx(
    const SECTOR *sector, XYZ_32 pos, const ROOM_HEIGHT_CTX *ctx);
int32_t Room_GetCeiling(const SECTOR *sector, XYZ_32 pos);
int32_t Room_GetCeilingEx(
    const SECTOR *sector, XYZ_32 pos, const ROOM_HEIGHT_CTX *ctx);
int32_t Room_GetFloorHeightForSector(
    const SECTOR *sector, int32_t x, int32_t z, bool fix_tilts);

typedef struct {
    // Read the surface at (x,z) rather than the room's own plane.
    bool fix_tilts;
    // Report NO_HEIGHT where a solid ceiling caps the water. Without it, that
    // ceiling is reported as the surface, which is what the OG does.
    bool require_air_above;
} ROOM_WATER_HEIGHT_ARGS;

int32_t Room_GetWaterHeight(XYZ_32 pos, int16_t room_num);
int32_t Room_GetWaterHeightEx(
    XYZ_32 pos, int16_t room_num, ROOM_WATER_HEIGHT_ARGS args);

int32_t Room_FindGridShift(int32_t src, int32_t dst);

// Whether anything bars the way of a mover (Lara or other) from one place to
// another. The floor data describes whole sectors, so an item standing between
// two of them - a breakable wall over a duct, a grate - leaves it reading as
// open ground; what asks here gets the answer the floor data cannot give. reach
// is how near the item the way may end before it counts as barred, for a caller
// whose destination is the ground the item stands on rather than the far side
// of it. A caller asking where it may walk passes 0.
bool Room_IsPathBlocked(
    XYZ_32 from, XYZ_32 to, int16_t room_num, const ROOM_BLOCK_MOVER mover,
    int32_t height, int32_t reach);

bool Room_IsOnWalkable(
    const SECTOR *sector, XYZ_32 pos, int32_t room_height,
    int16_t ignore_item_num);
