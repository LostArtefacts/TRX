#include <trx/core/log.h>
#include <trx/core/memory.h>
#include <trx/core/utils.h>
#include <trx/core/vector.h>
#include <trx/game/game_flow.h>
#include <trx/game/game_strings/table.h>
#include <trx/game/game_strings/table/priv.h>
#include <trx/game/game_strings/text.h>

#include <stdlib.h>
#include <string.h>

typedef struct {
    GS_FILE *gs_file;
    bool load_levels;
} M_CONTEXT;

static const struct {
    const char *prefix;
    GF_LEVEL_TABLE_TYPE type;
} m_LevelSections[] = {
    { "levels/", GFLT_MAIN },
    { "demos/", GFLT_DEMOS },
    { "cutscenes/", GFLT_CUTSCENES },
};

static void M_AddEntry(
    GS_TABLE *const table, const char *const key, const char *const value)
{
    if (table->game_strings == nullptr) {
        table->game_strings = Vector_Create(sizeof(GS_GAME_STRING_ENTRY));
    }
    const GS_GAME_STRING_ENTRY entry = {
        .key = Memory_DupStr(key),
        .value = Memory_DupStr(value),
    };
    Vector_Add(table->game_strings, &entry);
}

// Returns the level that key names by its number, and sets out_rest to the
// part of key after the number. key starts after the section prefix, such as
// "2/title" for levels/2/title. Returns nullptr if the game flow has no such
// level.
static GS_LEVEL *M_GetLevel(
    GS_FILE *const gs_file, const GF_LEVEL_TABLE_TYPE type,
    const char *const key, const char **const out_rest)
{
    char *num_end = nullptr;
    const long num = strtol(key, &num_end, 10);
    if (num_end == key || *num_end != '/' || num_end[1] == '\0') {
        LOG_WARNING("%s: invalid level key '%s'", gs_file->path, key);
        return nullptr;
    }

    const GF_LEVEL_TABLE *const level_table = GF_GetLevelTable(type);
    if (num < 0 || num >= level_table->count) {
        LOG_WARNING(
            "%s: '%s' names a level that the game flow does not have",
            gs_file->path, key);
        return nullptr;
    }

    GS_LEVEL_TABLE *const gs_level_table = &gs_file->level_tables[type];
    if (gs_level_table->entries == nullptr) {
        gs_level_table->count = level_table->count;
        gs_level_table->entries =
            Memory_Alloc(sizeof(GS_LEVEL) * level_table->count);
    }
    *out_rest = num_end + 1;
    return &gs_level_table->entries[num];
}

static void M_AddLevelEntry(
    GS_FILE *const gs_file, const GF_LEVEL_TABLE_TYPE type,
    const char *const key, const char *const value)
{
    const char *rest = nullptr;
    GS_LEVEL *const level = M_GetLevel(gs_file, type, key, &rest);
    if (level == nullptr) {
        return;
    }
    if (strcmp(rest, "title") == 0) {
        Memory_FreePointer(&level->title);
        level->title = Memory_DupStr(value);
    } else if (strcmp(rest, "hub_title") == 0) {
        Memory_FreePointer(&level->hub_title);
        level->hub_title = Memory_DupStr(value);
    } else {
        M_AddEntry(&level->table, rest, value);
    }
}

static void M_HandleEntry(
    const char *const key, const char *const value, void *const user_data)
{
    const M_CONTEXT *const context = user_data;
    if (strcmp(key, "language_name") == 0 || strcmp(key, "extends") == 0) {
        return;
    }
    for (size_t i = 0; i < ARRAY_SIZE(m_LevelSections); i++) {
        const char *const prefix = m_LevelSections[i].prefix;
        const size_t prefix_len = strlen(prefix);
        if (strncmp(key, prefix, prefix_len) != 0) {
            continue;
        }
        if (context->load_levels) {
            M_AddLevelEntry(
                context->gs_file, m_LevelSections[i].type, key + prefix_len,
                value);
        }
        return;
    }
    M_AddEntry(&context->gs_file->global, key, value);
}

GS_FILE *GS_File_CreateFromData(
    const char *const name, const char *const data, const size_t size,
    const bool load_levels)
{
    GS_FILE *const gs_file = Memory_Alloc(sizeof(*gs_file));
    gs_file->path = Memory_DupStr(name);
    M_CONTEXT context = {
        .gs_file = gs_file,
        .load_levels = load_levels,
    };
    GS_Text_Parse(name, data, size, M_HandleEntry, &context);
    return gs_file;
}
