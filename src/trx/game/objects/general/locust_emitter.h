#pragma once

#include <trx/core/math/types.h>

#include <stdint.h>

// Releases one locust that flies out at the given angles. Does nothing when
// the swarm is at its limit.
void LocustEmitter_Spawn(
    XYZ_32 pos, int16_t room_num, int16_t yaw, int16_t pitch);
