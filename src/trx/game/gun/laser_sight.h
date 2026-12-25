#pragma once

#include <trx/game/lara/enum.h>
#include <trx/game/types.h>

// Points the laser sight of a weapon along a line, from the eye of the
// laser sight view to where it looks, and places the red dot where the line
// first meets something. A shot hits what the dot is on: a creature takes
// the weapon's damage, a smashable item breaks, and a wall shows a
// ricochet.
void Gun_LaserSight_Aim(
    LARA_GUN_TYPE gun_type, GAME_VECTOR start, GAME_VECTOR target, bool fire);

// Gives both arms of Lara the pose of the weapon she holds in the laser sight
// view, which her own arms do not hold while the view is open. Does nothing
// for a weapon that has no such pose. The caller restores the arms.
void Gun_LaserSight_PoseArms(void);
