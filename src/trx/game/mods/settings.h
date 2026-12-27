#pragma once

// Gives the settings of the mods a place among the game's settings: each one
// is saved with the player's own and gets a title in the player's language
// from mod.txt, unless the strings files give one.

// Sets up the settings of the mods. Call before the mods mount.
void GameModSettings_Init(void);
