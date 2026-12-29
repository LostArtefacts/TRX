#pragma once

#include <trx/core/vector.h>
#include <trx/game/game_flow/enum.h>

#include <stdint.h>

typedef struct {
    const char *key;
    const char *value;
} GS_GAME_STRING_ENTRY;

// A vector of GS_GAME_STRING_ENTRY, in file order.
typedef struct {
    VECTOR *game_strings;
} GS_TABLE;

typedef struct {
    const char *title;
    const char *hub_title;
    GS_TABLE table;
} GS_LEVEL;

// Holds one entry for each level of the game flow table, or none when the
// file names no level of the table.
typedef struct {
    int32_t count;
    GS_LEVEL *entries;
} GS_LEVEL_TABLE;

typedef struct {
    char *path;
    GS_TABLE global;
    GS_LEVEL_TABLE level_tables[GFLT_NUMBER_OF];
} GS_FILE;

void GS_Table_Free(GS_TABLE *gs_table);

GS_FILE *GS_File_CreateFromData(
    const char *name, const char *data, size_t size, bool load_levels);
void GS_File_Free(GS_FILE *gs_file);
