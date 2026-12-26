#pragma once

#include <trx/core/math/types.h>
#include <trx/game/objects/ids.h>

#include <stdint.h>

typedef enum {
    // Homes in on Lara in yaw and pitch.
    ENEMY_MISSILE_AIMED,
    // Starts with a random yaw offset and homes in on Lara in pitch only.
    ENEMY_MISSILE_SPRAY,
    // Starts with a random yaw offset and homes in on Lara in yaw and pitch.
    ENEMY_MISSILE_SCATTERED,
} ENEMY_MISSILE_MODE;

// Launches a missile of the given effect object from the position along the
// yaw and pitch. The effect object must have a profile in enemy_missile.c.
void EnemyMissile_Trigger(
    OBJECT_ID object_id, XYZ_32 pos, int16_t yaw, int16_t pitch,
    int16_t room_num, ENEMY_MISSILE_MODE mode);
