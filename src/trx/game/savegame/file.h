#pragma once

#include <trx/core/file.h>
#include <trx/core/filesystem.h>
#include <trx/core/json.h>
#include <trx/core/json/util/read_io.h>
#include <trx/core/json/util/write_io.h>
#include <trx/core/result.h>
#include <trx/game/game_flow/types.h>
#include <trx/game/savegame/types.h>

#include <stdint.h>

const char *SG_File_GetSaveFilePattern(void);
const char *SG_File_GetQuickSaveFilePattern(void);
RESULT SG_File_FillInfo(TRX_FILE *fp, SAVEGAME_INFO *info);
RESULT SG_File_LoadFromFile(TRX_FILE *fp);
RESULT SG_File_LoadOnlyResumeInfo(TRX_FILE *fp);
RESULT SG_File_LoadLevelEndFromFile(TRX_FILE *fp);
RESULT SG_File_SaveToFile(TRX_FILE *fp, SAVEGAME_INFO *info);
// Returns the title a save of the level lists under. A save made as the level
// ends lists under the level it continues into, where that is known. A level
// that ends on the globe keeps its own title, as the player picks the next
// level after the save.
const char *SG_File_GetTitle(const GF_LEVEL *level, bool is_level_end);
RESULT SG_File_UpdateDeathCounters(
    TRX_FILE *fp, const SAVEGAME_INFO *info, int32_t death_count);

// Start of reader functions ===================================================
RESULT SG_File_LoadLara(JSON_READ_IO *io);
RESULT SG_File_LoadInventory(JSON_READ_IO *io);
RESULT SG_File_LoadFlipmaps(JSON_READ_IO *io);
RESULT SG_File_LoadCameras(JSON_READ_IO *io);
RESULT SG_File_LoadItems(JSON_READ_IO *io);
RESULT SG_File_LoadEffects(JSON_READ_IO *io);
RESULT SG_File_LoadFX(JSON_READ_IO *io);
RESULT SG_File_LoadFlares(JSON_READ_IO *io);
RESULT SG_File_LoadMusic(JSON_READ_IO *io);
RESULT SG_File_LoadResumeInfoList(JSON_READ_IO *io);
RESULT SG_File_LoadRules(JSON_READ_IO *io);
RESULT SG_File_LoadMisc(JSON_READ_IO *io);
RESULT SG_File_LoadLevelEndMisc(JSON_READ_IO *io);
// Puts the current level back in a state SG_File_DumpLevelState wrote.
RESULT SG_File_LoadLevelState(JSON_READ_IO *io, const GF_LEVEL *level);
// End of reader functions =====================================================

// Start of writer functions ===================================================
void SG_File_DumpEffects(JSON_WRITE_IO *io);
void SG_File_DumpInventory(JSON_WRITE_IO *io);
void SG_File_DumpFlipmaps(JSON_WRITE_IO *io);
void SG_File_DumpCameras(JSON_WRITE_IO *io);
void SG_File_DumpMusic(JSON_WRITE_IO *io);
void SG_File_DumpItems(JSON_WRITE_IO *io);
void SG_File_DumpFX(JSON_WRITE_IO *io);
void SG_File_DumpLara(JSON_WRITE_IO *io);
void SG_File_DumpResumeInfoList(JSON_WRITE_IO *io);
void SG_File_DumpRules(JSON_WRITE_IO *io);
void SG_File_DumpMisc(JSON_WRITE_IO *io);
void SG_File_DumpLevelEndMisc(JSON_WRITE_IO *io);
// Writes what the current level keeps for Lara's return: its own items, the
// state of its rooms, cameras and music triggers, its ambient track, its
// switch sequence, its statistics and its level store. Lara and the items
// spawned during play are left out.
void SG_File_DumpLevelState(JSON_WRITE_IO *io, const GF_LEVEL *level);
// End of writer functions =====================================================

#pragma pack(push, 1)
typedef struct {
    uint32_t magic;
    int16_t initial_version;
    uint16_t version;
    int32_t compressed_size;
    int32_t uncompressed_size;
} SAVEGAME_BSON_HEADER;

typedef struct {
    uint32_t flags;
    int32_t counter;
    int32_t level_num;
    int32_t title_size;
} SAVEGAME_BSON_EXTENDED_HEADER;
#pragma pack(pop)

#define SAVEGAME_EXT_FLAG_QUICK (1U << 31)
// The time the save was made follows the level title, in seconds since the
// epoch as a 64-bit number.
#define SAVEGAME_EXT_FLAG_SAVED_AT (1U << 30)
// The save holds the playthrough as a level ends, without the level itself.
// Loading it resumes the level's sequence after its statistics.
#define SAVEGAME_EXT_FLAG_LEVEL_END (1U << 29)
