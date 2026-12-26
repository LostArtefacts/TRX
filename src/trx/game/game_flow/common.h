#pragma once

#include <trx/game/game_flow/types.h>
#include <trx/game/savegame/types.h>

void GF_Init(void);
void GF_Shutdown(void);

// Override the current game-flow command. Apply immediate overrides on the next
// frame. Defer other overrides until the current phase finishes.
void GF_OverrideCommand(GF_COMMAND action, bool immediate);
GF_COMMAND GF_GetOverrideCommand(void);
bool GF_IsOverrideImmediate(void);

GF_LEVEL_TABLE_TYPE GF_GetLevelTableType(const GF_LEVEL_TYPE level_type);
const GF_LEVEL_TABLE *GF_GetLevelTable(GF_LEVEL_TABLE_TYPE level_type);
int32_t GF_GetLevelCount(GF_LEVEL_TABLE_TYPE level_table_type);

// The areas of the globe that picks the next adventure, counted from zero, or
// nullptr past the last.
int32_t GF_GetGlobeEntryCount(void);
const GF_GLOBE_ENTRY *GF_GetGlobeEntry(int32_t idx);

int32_t GF_GetFMVCount(void);
// Returns the FMV the game flow declares at the given place, counted from
// one, or nullptr where the flow declares none there.
const GF_FMV *GF_GetFMV(int32_t num);
// Returns where the FMV sits in the game flow, counted from one.
int32_t GF_GetFMVNumber(const GF_FMV *fmv);

const GF_LEVEL *GF_GetCurrentLevel(void);
const GF_LEVEL *GF_GetTitleLevel(void);
const GF_LEVEL *GF_GetGymLevel(void);
const GF_LEVEL *GF_GetFirstLevel(void);
const GF_LEVEL *GF_GetLastLevel(void);
const GF_LEVEL *GF_GetLevel(GF_LEVEL_TABLE_TYPE level_table_type, int32_t num);
const GF_LEVEL *GF_GetLevelAfter(const GF_LEVEL *level);
const GF_LEVEL *GF_GetLevelBefore(const GF_LEVEL *level);

// Get human-readable number (as opposed to index), starting with 1.
// Returns 0 for Gym levels and -1 for unknown levels.
int32_t GF_GetLevelOrdinalNumber(
    GF_LEVEL_TABLE_TYPE level_table_type, const GF_LEVEL *level);

// Get the level based on the human-readable number - opposite of
// GF_GetLevelOrdinalNumber().
GF_LEVEL *GF_GetLevelByOrdinalNumber(
    GF_LEVEL_TABLE_TYPE level_table_type, int32_t level_num);
const GF_LEVEL *GF_FindPlayableLevelByQuery(const char *query);

void GF_SetCurrentLevel(const GF_LEVEL *level);
// Reports whether Lara plays the level, which a level that only passes her on
// to the next one does not.
bool GF_IsLevelPlayed(const GF_LEVEL *level);
void GF_SetLevelTitle(GF_LEVEL *level, const char *title);
void GF_SetLevelHubTitle(GF_LEVEL *level, const char *hub_title);

// Returns true if any story cutscenes or FMVs occur before gameplay in any
// main level up to the level in the specified save slot.
bool GF_HasAvailableStory(SAVEGAME_SLOT_REF slot);
