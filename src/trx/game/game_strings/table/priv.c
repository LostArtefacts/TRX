#include <trx/game/game_strings/table/priv.h>

#include <trx/core/filesystem.h>
#include <trx/core/memory.h>

static void M_FreeTable(GS_TABLE *const gs_table)
{
    if (gs_table == nullptr) {
        return;
    }
    if (gs_table->game_strings != nullptr) {
        for (int32_t i = 0; i < gs_table->game_strings->count; i++) {
            GS_GAME_STRING_ENTRY *const entry =
                Vector_Get(gs_table->game_strings, i);
            Memory_FreePointer(&entry->key);
            Memory_FreePointer(&entry->value);
        }
        Vector_Free(gs_table->game_strings);
        gs_table->game_strings = nullptr;
    }
}

static void M_FreeLevelsTable(GS_LEVEL_TABLE *const levels)
{
    if (levels->entries != nullptr) {
        for (int32_t i = 0; i < levels->count; i++) {
            Memory_FreePointer(&levels->entries[i].title);
            Memory_FreePointer(&levels->entries[i].hub_title);
            M_FreeTable(&levels->entries[i].table);
        }
        Memory_FreePointer(&levels->entries);
    }
    levels->count = 0;
}

void GS_File_Free(GS_FILE *const gs_file)
{
    if (gs_file == nullptr) {
        return;
    }
    M_FreeTable(&gs_file->global);
    for (int32_t i = 0; i < GFLT_NUMBER_OF; i++) {
        M_FreeLevelsTable(&gs_file->level_tables[i]);
    }
    Memory_FreePointer(&gs_file->path);
    Memory_Free(gs_file);
}
