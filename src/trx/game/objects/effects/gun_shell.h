#pragma once

#include <stdint.h>

// Returns the mesh that the shotgun shell effect draws. Shells of wideshot
// ammo are blue when the level has a blue mesh for them, and red otherwise.
int16_t GunShell_GetShotgunMeshIdx(bool wideshot);
