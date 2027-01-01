#pragma once

#include <trx/game/effects/types.h>

// Chooses how an effect is lit.
typedef struct {
    // Lights a mesh effect by its room, rather than by its shade.
    bool room_light;
    // Lights the effect by its shade read as RGB15 at half scale, which is how
    // TR4 body parts keep the light of the item they came from.
    bool shade_light;
    // Lowers the shade of the light by this much, which shows the effect
    // brighter.
    int32_t brightness;
    // Draws with the light that the caller set up, and calculates none.
    bool keep_light;
} EFFECT_DRAW_DESC;

// Draws an effect as a sprite or as a mesh, as its object has it. Returns
// true, as the effect is always drawn.
bool Effect_Draw(const EFFECT *effect);
bool Effect_DrawEx(const EFFECT *effect, const EFFECT_DRAW_DESC *desc);
