#include <fakes/settings.h>

#include <trx/config/file.h>
#include <trx/config/priv.h>
#include <trx/core/file.h>
#include <trx/core/memory.h>
#include <trx/core/vector.h>
#include <trx/core/strings.h>
#include <trx/core/filesystem.h>
#include <trx/core/vfs.h>
#include <trx/core/shell.h>
#include <trx/game/clock/timer.h>
#include <trx/game/catalog/manager.h>
#include <trx/game/console/common.h>
#include <trx/game/creature/common.h>
#include <trx/game/game/state.h>
#include <trx/game/game_strings/manager.h>
#include <trx/game/gun/common.h>
#include <trx/game/gun/registry.h>
#include <trx/game/input/common.h>
#include <trx/game/lara/common.h>
#include <trx/game/lara/vehicle.h>
#include <trx/game/locale/common.h>
#include <trx/game/objects/common.h>
#include <trx/game/objects/families.h>
#include <trx/game/output/draw.h>
#include <trx/game/music/common.h>
#include <trx/game/rooms/common.h>
#include <trx/game/sound/common.h>
#include <trx/game/paths.h>
#include <trx/game/stats/init.h>

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

INPUT_STATE g_Input = {};
INPUT_STATE g_InputDB = {};

// Reads tree paths from the ship folder of the repository.
static char *M_ShipPath(const char *const path)
{
    return String_Format("%s/../%s", TEST_SHIP_CFG_DIR, path);
}

VFS *Vfs_GetGameTree(void)
{
    return nullptr;
}

bool Vfs_ExistsFrom(const VFS *const vfs, const char *const path)
{
    char *const disk_path = M_ShipPath(path);
    struct stat info;
    const bool result = stat(disk_path, &info) == 0;
    Memory_Free(disk_path);
    return result;
}

bool Vfs_Exists(const char *const path)
{
    return Vfs_ExistsFrom(nullptr, path);
}

RESULT Vfs_LoadFrom(
    VFS *const vfs, const char *const path, char **const output_data,
    size_t *const output_size)
{
    char *const disk_path = M_ShipPath(path);
    FILE *const fp = fopen(disk_path, "rb");
    Memory_Free(disk_path);
    if (fp == nullptr) {
        return FAIL("%s: the file could not be opened", path);
    }
    fseek(fp, 0, SEEK_END);
    const long size = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    char *const data = Memory_Alloc(size + 1);
    const size_t read_size = fread(data, 1, size, fp);
    fclose(fp);
    data[read_size] = '\0';
    *output_data = data;
    if (output_size != nullptr) {
        *output_size = read_size;
    }
    return OK;
}

RESULT Vfs_Load(
    const char *const path, char **const output_data, size_t *const output_size)
{
    return Vfs_LoadFrom(nullptr, path, output_data, output_size);
}

RESULT Vfs_OpenWritable(
    const char *const path, const FILE_OPEN_MODE mode,
    TRX_FILE **const out_file)
{
    return FAIL("%s: the test tree is read-only", path);
}

bool FS_Exists(const char *const path)
{
    struct stat info;
    return stat(path, &info) == 0;
}

bool FS_DirExists(const char *const path)
{
    struct stat info;
    return stat(path, &info) == 0 && S_ISDIR(info.st_mode);
}

FS_DIR *FS_OpenDirectory(const char *const path)
{
    return (FS_DIR *)opendir(path);
}

const char *FS_ReadDirectory(FS_DIR *const dir)
{
    const struct dirent *const entry = readdir((DIR *)dir);
    return entry != nullptr ? entry->d_name : nullptr;
}

void FS_CloseDirectory(FS_DIR *const dir)
{
    closedir((DIR *)dir);
}

RESULT ConfigFile_Read(
    const char *const default_path, const char *const enforced_path)
{
    return OK;
}

bool ConfigFile_WasFound(void)
{
    return false;
}

JSON_OBJECT *ConfigFile_GetRoot(void)
{
    return nullptr;
}

void ConfigFile_Forget(void)
{
}

void ConfigFile_ApplyFileValueTo(CONFIG_OPTION *const option)
{
}

void ConfigFile_ApplyEnforcedTo(CONFIG_OPTION *const option)
{
}

RESULT ConfigFile_Write(
    const char *const default_path, void (*const action)(JSON_OBJECT *))
{
    return OK;
}

void Config_LoadFromJSON(JSON_OBJECT *const root_obj)
{
}

void Config_DumpToJSON(JSON_OBJECT *const root_obj)
{
}

void Config_Sanitize(void)
{
}

void Shell_ExitSystem(const char *const message)
{
    printf("unexpected engine exit: %s\n", message);
    abort();
}

void Shell_ExitSystemEx(
    const char *const log_message, const char *const dialog_message)
{
    Shell_ExitSystem(log_message);
}

int32_t GameStringManager_SubscribeReload(
    const EVENT_LISTENER listener, void *const user_data)
{
    return -1;
}

void GameStringManager_UnsubscribeReload(const int32_t listener_id)
{
}

void Console_LogImpl(
    const LOG_LEVEL level, const char *const file, const int line,
    const char *const func, const char *const fmt, ...)
{
}

void Console_ShowImpl(
    const LOG_LEVEL level, const char *const file, const int line,
    const char *const func, const char *const fmt, ...)
{
}

bool ClockTimer_CheckElapsedAndTake(CLOCK_TIMER *const timer, const double sec)
{
    return false;
}

bool Input_IsHeldEx(
    const INPUT_BACKEND backend, const INPUT_LAYOUT layout,
    const INPUT_ROLE role)
{
    return false;
}

void Input_EnterListenMode(void)
{
}

void Input_ExitListenMode(void)
{
}

bool Creature_IsAlly(const ITEM *const item)
{
    return false;
}

bool Game_IsBonusFlagSet(const GAME_BONUS_FLAG flag)
{
    return false;
}

int32_t Gun_GetRoundsPerShot(const LARA_GUN_TYPE gun_type)
{
    return 1;
}

OBJECT_ID Gun_GetAmmoObject(const LARA_GUN_TYPE gun_type)
{
    return NO_OBJECT;
}

bool Gun_HasInfiniteAmmo(const LARA_GUN_TYPE gun_type)
{
    return gun_type == LGT_PISTOLS;
}

LARA_GUN_TYPE Gun_GetTypeForInputRole(const INPUT_ROLE role)
{
    return LGT_UNARMED;
}

bool Gun_HasAvailableMachineGun(void)
{
    return false;
}

bool Gun_HasAvailableLauncher(void)
{
    return false;
}

LARA_GUN_TYPE Gun_GetFlareType(void)
{
    return LGT_FLARE;
}

int32_t Inv_GetAmmo(const LARA_GUN_TYPE gun_type)
{
    return 0;
}

ITEM *Lara_GetItem(void)
{
    return nullptr;
}

LARA_INFO *Lara_GetLaraInfo(void)
{
    return nullptr;
}

ITEM *Lara_Vehicle_GetItem(void)
{
    return nullptr;
}

LARA_GUN_TYPE Lara_Vehicle_GetGunType(void)
{
    return LGT_UNARMED;
}

bool Lara_Vehicle_IsOnType(const OBJECT_ID obj_id)
{
    return false;
}

bool ObjectFamily_Has(const OBJECT_ID obj_id, const OBJECT_FAMILY family)
{
    return false;
}

ROOM *Room_Get(const int32_t room_num)
{
    return nullptr;
}

// Every option that a game could offer is worth measuring, so the predicates
// that gate rows answer as permissively as they can.
bool Stats_GameHasCrystals(void)
{
    return true;
}

bool Touch_HasHardwareSupport(void)
{
    return true;
}

void Output_DrawScreenGradientQuad(
    const int32_t sx, const int32_t sy, const int32_t z, const int32_t w,
    const int32_t h, const RGBA_8888 tl, const RGBA_8888 tr, const RGBA_8888 bl,
    const RGBA_8888 br)
{
}

void Shell_ExitSystemFmt(const char *const fmt, ...)
{
    Shell_ExitSystem(fmt);
}

RESULT File_OpenPath(
    const char *const path, const FILE_OPEN_MODE mode,
    TRX_FILE **const out_file)
{
    *out_file = nullptr;
    return FAIL("%s: the test opens no files", path);
}

void File_WriteData(
    TRX_FILE *const file, const void *const data, const size_t size)
{
}

void File_Close(TRX_FILE *const file)
{
}

VECTOR *GameStringManager_GetAvailableLanguages(void)
{
    VECTOR *const result = Vector_Create(sizeof(char *));
    char *const lang = Memory_DupStr("en");
    Vector_Add(result, &lang);
    return result;
}

const char *GameStringManager_GetLanguageName(const char *const code)
{
    return code;
}

VECTOR *Locale_GetAvailable(const LOCALE_ROLE role)
{
    return role == LOCALE_ROLE_AUDIO
        ? Vector_Create(sizeof(char *))
        : GameStringManager_GetAvailableLanguages();
}

const char *Locale_GetLanguageName(const char *const code)
{
    return code;
}

RESULT GameStringManager_ReloadLanguage(const char *const lang)
{
    return OK;
}

void Music_SetVolume(const float volume)
{
}

void Sound_SetMasterVolume(const float volume)
{
}

int32_t Sound_Effect(
    const SAMPLE_ID sfx_num, const XYZ_32 *const pos, const uint32_t flags)
{
    return 0;
}
