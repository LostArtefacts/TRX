#pragma once

#include <trx/game/shell/common.h>
#include <trx/game/shell/game.h>

#include <SDL2/SDL_video.h>
#include <stdint.h>

// What the game shares with the program that hosts it. On the desktop, the game
// owns its window and its files, and most of these functions do nothing. In a
// web browser, both belong to the page.

// Called before SDL starts, to set the hints that the host needs.
void Shell_Host_SetupSDL(void);

// Returns further flags for the game window.
uint32_t Shell_Host_GetWindowFlags(void);

// Returns the size of the window in pixels.
SHELL_SIZE Shell_Host_GetWindowSize(SDL_Window *window);

// Whether the game sizes and places its own window.
bool Shell_Host_OwnsWindow(void);

// Opens the storage that the host keeps for the game between sessions, and
// puts the settings and the saves there. Called before the game tree is
// mounted.
void Shell_Host_OpenStorage(const SHELL_GAME *game);

// Tells the host that the game has written or deleted a file in its storage.
void Shell_Host_SyncStorage(void);

// Waits until the host lets the game start. A web browser only plays sound
// after the player has clicked or pressed a key.
void Shell_Host_WaitForStart(void);
