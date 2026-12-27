#pragma once

// Makes the floor checks that the original game does around the camera when
// it draws the water particles, 16 times a frame. While Lara is stuck in a
// wall, the last of them sets the tile that remote triggers use.
void FX_WaterParticles_ProbeRemoteTriggers(void);
