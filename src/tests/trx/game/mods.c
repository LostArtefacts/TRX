#define _XOPEN_SOURCE 700

#include <harness/harness.h>

#include <trx/core/file.h>
#include <trx/core/memory.h>
#include <trx/core/strings.h>
#include <trx/core/utils.h>
#include <trx/core/vfs.h>
#include <trx/game/game_strings/entries.h>
#include <trx/game/mods.h>
#include <trx/game/mods/description.h>

#include <ftw.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <zlib.h>

typedef struct {
    const char *name;
    const char *data;
} M_ITEM;

static bool m_SettingValue = false;
static const char *m_OldKey = nullptr;
static int32_t m_SettingCalls = 0;

static char m_RunDir[] = "mods_run_XXXXXX";

static void M_MakeParents(const char *const path)
{
    char *const copy = Memory_DupStr(path);
    for (char *c = copy + 1; *c != '\0'; c++) {
        if (*c == '/') {
            *c = '\0';
            mkdir(copy, 0755);
            *c = '/';
        }
    }
    Memory_Free(copy);
}

static char *M_Path(const char *const rel)
{
    return String_Format("%s/%s", m_RunDir, rel);
}

static void M_Write(const char *const rel, const char *const content)
{
    char *const path = M_Path(rel);
    M_MakeParents(path);
    FILE *const fp = fopen(path, "wb");
    CHECK_NOT_NULL(fp);
    fputs(content, fp);
    fclose(fp);
    Memory_Free(path);
}

static void M_Put16(FILE *const fp, const uint16_t value)
{
    fputc(value & 0xFF, fp);
    fputc(value >> 8, fp);
}

static void M_Put32(FILE *const fp, const uint32_t value)
{
    M_Put16(fp, value & 0xFFFF);
    M_Put16(fp, value >> 16);
}

// Writes an archive whose entries are all stored.
static void M_WriteZip(
    const char *const rel, const M_ITEM *const items, const size_t count)
{
    char *const path = M_Path(rel);
    M_MakeParents(path);
    FILE *const fp = fopen(path, "wb");
    CHECK_NOT_NULL(fp);
    uint32_t offsets[8];
    for (size_t i = 0; i < count; i++) {
        const size_t size = strlen(items[i].data);
        offsets[i] = (uint32_t)ftell(fp);
        M_Put32(fp, 0x04034B50);
        M_Put16(fp, 20);
        M_Put16(fp, 0);
        M_Put16(fp, 0);
        M_Put32(fp, 0);
        M_Put32(fp, crc32(0, (const Bytef *)items[i].data, (uInt)size));
        M_Put32(fp, (uint32_t)size);
        M_Put32(fp, (uint32_t)size);
        M_Put16(fp, (uint16_t)strlen(items[i].name));
        M_Put16(fp, 0);
        fputs(items[i].name, fp);
        fwrite(items[i].data, 1, size, fp);
    }
    const uint32_t directory = (uint32_t)ftell(fp);
    for (size_t i = 0; i < count; i++) {
        const size_t size = strlen(items[i].data);
        M_Put32(fp, 0x02014B50);
        M_Put16(fp, 20);
        M_Put16(fp, 20);
        M_Put16(fp, 0);
        M_Put16(fp, 0);
        M_Put32(fp, 0);
        M_Put32(fp, crc32(0, (const Bytef *)items[i].data, (uInt)size));
        M_Put32(fp, (uint32_t)size);
        M_Put32(fp, (uint32_t)size);
        M_Put16(fp, (uint16_t)strlen(items[i].name));
        M_Put16(fp, 0);
        M_Put16(fp, 0);
        M_Put16(fp, 0);
        M_Put16(fp, 0);
        M_Put32(fp, 0);
        M_Put32(fp, offsets[i]);
        fputs(items[i].name, fp);
    }
    const uint32_t directory_size = (uint32_t)ftell(fp) - directory;
    M_Put32(fp, 0x06054B50);
    M_Put16(fp, 0);
    M_Put16(fp, 0);
    M_Put16(fp, (uint16_t)count);
    M_Put16(fp, (uint16_t)count);
    M_Put32(fp, directory_size);
    M_Put32(fp, directory);
    M_Put16(fp, 0);
    fclose(fp);
    Memory_Free(path);
}

static int M_RemoveEntry(
    const char *const path, const struct stat *const sb, const int flag,
    struct FTW *const ftw)
{
    return remove(path);
}

static void M_Begin(void)
{
    CHECK_NOT_NULL(mkdtemp(m_RunDir));
}

static void M_End(void)
{
    GameMods_SetSettingsFunc(nullptr);
    GameMods_Shutdown();
    nftw(m_RunDir, M_RemoveEntry, 16, FTW_DEPTH | FTW_PHYS);
    strcpy(m_RunDir, "mods_run_XXXXXX");
}

static void M_CheckContent(
    VFS *const vfs, const char *const path, const char *const expected)
{
    TRX_FILE *file = nullptr;
    CHECK(Result_Absorb(Vfs_OpenInMemoryFrom(vfs, path, &file)));
    const size_t size = File_Size(file);
    char *const data = Memory_Alloc(size + 1);
    File_ReadData(file, data, size);
    File_Close(file);
    CHECK_EQ_STR(data, expected);
    Memory_Free(data);
}

static int32_t M_Mount(VFS *const vfs, const int32_t engine_version)
{
    char *const mods = M_Path("mods");
    const char *const dirs[] = { mods };
    const int32_t count = GameMods_Mount(vfs, dirs, 1, engine_version, 2);
    Memory_Free(mods);
    return count;
}

static void M_SetSettings(GAME_MOD_SETTING *const settings, const int32_t count)
{
    m_SettingCalls++;
    CHECK_EQ_INT(count, 1);
    CHECK_EQ_STR(settings[0].key, "mods.big_gun.enabled");
    CHECK(settings[0].value);
    settings[0].value = m_SettingValue;
}

static void M_SetGunSettings(
    GAME_MOD_SETTING *const settings, const int32_t count)
{
    CHECK_EQ_INT(count, 1);
    CHECK_EQ_STR(settings[0].key, "mods.gun.enabled");
    settings[0].value = false;
}

static void M_CaptureOldKey(
    GAME_MOD_SETTING *const settings, const int32_t count)
{
    CHECK_EQ_INT(count, 2);
    m_OldKey = settings[0].old_key;
    CHECK(settings[1].old_key == nullptr);
}

static void M_BreakBaseZip(
    GAME_MOD_SETTING *const settings, const int32_t count)
{
    CHECK_EQ_INT(count, 1);
    CHECK_EQ_STR(settings[0].key, "mods.base.enabled");
    M_Write("mods/base.zip", "not a zip");
}

static void M_BreakBaseZipNoSwitch(
    GAME_MOD_SETTING *const settings, const int32_t count)
{
    M_Write("mods/base.zip", "not a zip");
}

static int32_t M_FindById(const char *const id)
{
    for (int32_t i = 0; i < GameMods_GetCount(); i++) {
        if (strcmp(GameMods_GetId(i), id) == 0) {
            return i;
        }
    }
    return GAME_MOD_NONE;
}

static VFS *M_CreateGameVfs(void)
{
    M_Write("game/images/title.webp", "shipped");
    VFS *const vfs = Vfs_Create();
    char *const game = M_Path("game");
    CHECK(Result_Absorb(Vfs_MountDir(vfs, "", game, 1)));
    Memory_Free(game);
    return vfs;
}

TEST(a_mod_folder_replaces_an_image_and_adds_a_startup_script)
{
    M_Begin();
    VFS *const vfs = M_CreateGameVfs();
    M_Write("mods/m/mod.txt", "");
    M_Write("mods/m/images/title.webp", "modded");
    M_Write("mods/m/lua/startup/m.lua", "return 1");
    CHECK_EQ_INT(M_Mount(vfs, 1), 1);
    M_CheckContent(vfs, "images/title.webp", "modded");
    M_CheckContent(vfs, "lua/startup/m.lua", "return 1");
    Vfs_Destroy(vfs);
    M_End();
}

TEST(a_mod_zip_replaces_an_image_and_adds_a_startup_script)
{
    M_Begin();
    VFS *const vfs = M_CreateGameVfs();
    const M_ITEM items[] = {
        { "mod.txt", "" },
        { "images/title.webp", "zipped" },
        { "lua/startup/z.lua", "return 2" },
    };
    M_WriteZip("mods/z.zip", items, 3);
    CHECK_EQ_INT(M_Mount(vfs, 1), 1);
    M_CheckContent(vfs, "images/title.webp", "zipped");
    M_CheckContent(vfs, "lua/startup/z.lua", "return 2");
    Vfs_Destroy(vfs);
    M_End();
}

TEST(a_folder_with_no_mod_txt_is_not_mounted)
{
    M_Begin();
    VFS *const vfs = M_CreateGameVfs();
    M_Write("mods/m/images/title.webp", "modded");
    CHECK_EQ_INT(M_Mount(vfs, 1), 0);
    M_CheckContent(vfs, "images/title.webp", "shipped");
    Vfs_Destroy(vfs);
    M_End();
}

TEST(a_zip_with_no_mod_txt_is_not_mounted)
{
    M_Begin();
    VFS *const vfs = M_CreateGameVfs();
    const M_ITEM items[] = { { "images/title.webp", "zipped" } };
    M_WriteZip("mods/z.zip", items, 1);
    CHECK_EQ_INT(M_Mount(vfs, 1), 0);
    M_CheckContent(vfs, "images/title.webp", "shipped");
    Vfs_Destroy(vfs);
    M_End();
}

TEST(a_mod_applies_to_every_game_unless_mod_txt_limits_it)
{
    M_Begin();
    VFS *const vfs = M_CreateGameVfs();
    M_Write("mods/all/mod.txt", "id(\"all\")\n");
    M_Write("mods/all/images/title.webp", "all");
    M_Write("mods/only2/mod.txt", "id(\"only2\")\ngame(tr2)\n");
    M_Write("mods/only2/images/title.webp", "only2");
    CHECK_EQ_INT(M_Mount(vfs, 1), 1);
    M_CheckContent(vfs, "images/title.webp", "all");
    Vfs_Destroy(vfs);

    VFS *const vfs2 = M_CreateGameVfs();
    CHECK_EQ_INT(M_Mount(vfs2, 2), 2);
    M_CheckContent(vfs2, "images/title.webp", "only2");
    Vfs_Destroy(vfs2);
    M_End();
}

TEST(a_later_mod_by_name_wins)
{
    M_Begin();
    VFS *const vfs = M_CreateGameVfs();
    M_Write("mods/b/mod.txt", "");
    M_Write("mods/b/images/title.webp", "b");
    M_Write("mods/a/mod.txt", "");
    M_Write("mods/a/images/title.webp", "a");
    CHECK_EQ_INT(M_Mount(vfs, 1), 2);
    M_CheckContent(vfs, "images/title.webp", "b");
    Vfs_Destroy(vfs);
    M_End();
}

TEST(a_mod_that_wins_an_id_keeps_its_place_by_name)
{
    M_Begin();
    VFS *const vfs = M_CreateGameVfs();
    M_Write("mods/Gun/mod.txt", "");
    M_Write("mods/Gun/images/title.webp", "Gun");
    M_Write("mods/a/mod.txt", "");
    M_Write("mods/a/images/title.webp", "a");
    M_Write("more/gun/mod.txt", "");
    M_Write("more/gun/images/title.webp", "gun");
    char *const mods = M_Path("mods");
    char *const more = M_Path("more");
    const char *const dirs[] = { mods, more };
    CHECK_EQ_INT(GameMods_Mount(vfs, dirs, 2, 1, 2), 2);
    Memory_Free(mods);
    Memory_Free(more);
    CHECK_EQ_INT(GameMods_GetCount(), 2);
    CHECK_EQ_STR(GameMods_GetId(0), "a");
    CHECK_EQ_STR(GameMods_GetId(1), "gun");
    M_CheckContent(vfs, "images/title.webp", "gun");
    Vfs_Destroy(vfs);
    M_End();
}

TEST(a_mod_in_an_earlier_folder_does_not_replace_a_later_one)
{
    M_Begin();
    VFS *const vfs = M_CreateGameVfs();
    M_Write("mods/gun/mod.txt", "");
    M_Write("mods/gun/images/title.webp", "shipped gun");
    M_Write("more/Gun/mod.txt", "");
    M_Write("more/Gun/images/title.webp", "player gun");
    char *const mods = M_Path("mods");
    char *const more = M_Path("more");
    const char *const dirs[] = { mods, more };
    CHECK_EQ_INT(GameMods_Mount(vfs, dirs, 2, 1, 2), 1);
    Memory_Free(mods);
    Memory_Free(more);
    CHECK_EQ_INT(GameMods_GetCount(), 1);
    CHECK_EQ_STR(GameMods_GetId(0), "gun");
    M_CheckContent(vfs, "images/title.webp", "player gun");
    Vfs_Destroy(vfs);
    M_End();
}

TEST(a_mod_for_another_game_still_replaces_a_mod_with_its_id)
{
    M_Begin();
    VFS *const vfs = M_CreateGameVfs();
    M_Write("mods/gun/mod.txt", "");
    M_Write("mods/gun/images/title.webp", "shipped gun");
    M_Write("more/gun/mod.txt", "game(tr2)\n");
    char *const mods = M_Path("mods");
    char *const more = M_Path("more");
    const char *const dirs[] = { mods, more };
    CHECK_EQ_INT(GameMods_Mount(vfs, dirs, 2, 1, 2), 0);
    Memory_Free(mods);
    Memory_Free(more);
    CHECK_EQ_INT(GameMods_GetCount(), 0);
    M_CheckContent(vfs, "images/title.webp", "shipped");
    Vfs_Destroy(vfs);
    M_End();
}

TEST(a_folder_wins_over_a_zip_with_the_same_name_in_one_mods_folder)
{
    M_Begin();
    VFS *const vfs = M_CreateGameVfs();
    const M_ITEM items[] = {
        { "mod.txt", "" },
        { "images/title.webp", "zipped gun" },
    };
    M_WriteZip("mods/gun.zip", items, 2);
    M_Write("mods/gun/mod.txt", "");
    M_Write("mods/gun/images/title.webp", "folder gun");
    CHECK_EQ_INT(M_Mount(vfs, 1), 1);
    CHECK_EQ_INT(GameMods_GetCount(), 1);
    M_CheckContent(vfs, "images/title.webp", "folder gun");
    Vfs_Destroy(vfs);
    M_End();
}

TEST(a_lowercase_name_wins_an_id_in_one_mods_folder)
{
    M_Begin();
    VFS *const vfs = M_CreateGameVfs();
    M_Write("mods/My Mod/mod.txt", "");
    M_Write("mods/My Mod/images/title.webp", "spaced");
    M_Write("mods/my_mod/mod.txt", "");
    M_Write("mods/my_mod/images/title.webp", "underscored");
    CHECK_EQ_INT(M_Mount(vfs, 1), 1);
    CHECK_EQ_INT(GameMods_GetCount(), 1);
    CHECK_EQ_STR(GameMods_GetId(0), "my_mod");
    M_CheckContent(vfs, "images/title.webp", "underscored");
    Vfs_Destroy(vfs);
    M_End();
}

TEST(two_mods_with_the_same_id_give_the_settings_one_switch)
{
    M_Begin();
    M_Write("mods/Big Gun/mod.txt", "");
    M_Write("mods/big_gun/mod.txt", "");
    GameMods_SetSettingsFunc(M_SetSettings);
    m_SettingCalls = 0;
    m_SettingValue = true;
    VFS *const vfs = M_CreateGameVfs();
    CHECK_EQ_INT(M_Mount(vfs, 1), 1);
    CHECK_EQ_INT(m_SettingCalls, 1);
    Vfs_Destroy(vfs);
    M_End();
}

TEST(mod_txt_takes_quoted_names_comments_and_unknown_calls)
{
    M_Begin();
    VFS *const vfs = M_CreateGameVfs();
    M_Write(
        "mods/m/mod.txt",
        "# a comment\n"
        "future_call(\"x\", flag=yes)\n"
        "  game( \"tr2\" )\n");
    M_Write("mods/m/images/title.webp", "modded");
    CHECK_EQ_INT(M_Mount(vfs, 1), 0);
    Vfs_Destroy(vfs);

    VFS *const vfs2 = M_CreateGameVfs();
    CHECK_EQ_INT(M_Mount(vfs2, 2), 1);
    M_CheckContent(vfs2, "images/title.webp", "modded");
    Vfs_Destroy(vfs2);
    M_End();
}

TEST(a_mod_mounts_only_while_its_switch_is_on)
{
    M_Begin();
    M_Write("mods/Big Gun/mod.txt", "");
    M_Write("mods/Big Gun/images/title.webp", "modded");
    GameMods_SetSettingsFunc(M_SetSettings);
    m_SettingCalls = 0;

    m_SettingValue = false;
    VFS *const vfs = M_CreateGameVfs();
    CHECK_EQ_INT(M_Mount(vfs, 1), 0);
    M_CheckContent(vfs, "images/title.webp", "shipped");
    CHECK(!GameMods_IsEnabled(0));
    Vfs_Destroy(vfs);

    m_SettingValue = true;
    VFS *const vfs2 = M_CreateGameVfs();
    CHECK_EQ_INT(M_Mount(vfs2, 1), 1);
    M_CheckContent(vfs2, "images/title.webp", "modded");
    CHECK(GameMods_IsEnabled(0));
    Vfs_Destroy(vfs2);

    CHECK_EQ_INT(m_SettingCalls, 2);
    CHECK_EQ_INT(GameMods_GetCount(), 1);
    CHECK_EQ_STR(GameMods_GetId(0), "big_gun");
    CHECK_EQ_STR(GameMods_GetSettingKey(0), "mods.big_gun.enabled");
    M_End();
}

TEST(a_mod_takes_the_name_in_the_players_language_while_switched_off)
{
    M_Begin();
    M_Write("mods/gun/mod.txt", "");
    M_Write(
        "mods/gun/cfg/strings.txt",
        "settings/mods.gun.enabled/title = Gun\n"
        "settings/mods.gun.enabled/description = Shoots\n");
    M_Write(
        "mods/gun/cfg/strings-pl.txt",
        "settings/mods.gun.enabled/title = Dzialo\n");
    GameMods_SetSettingsFunc(M_SetGunSettings);
    VFS *const vfs = M_CreateGameVfs();
    CHECK_EQ_INT(M_Mount(vfs, 1), 0);

    const struct {
        const char *lang;
        const char *name;
    } cases[] = {
        { "pl", "Dzialo" },
        { "pl-pl", "Dzialo" },
        { "de", "Gun" },
        { nullptr, "Gun" },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        char *const name = GameMods_GetName(0, cases[i].lang);
        CHECK_EQ_STR(name, cases[i].name);
        Memory_Free(name);
    }
    char *const description = GameMods_GetDescription(0, "pl");
    CHECK_EQ_STR(description, "Shoots");
    Memory_Free(description);
    Vfs_Destroy(vfs);
    M_End();
}

TEST(a_mod_with_no_strings_is_named_by_its_id)
{
    M_Begin();
    M_Write(
        "mods/Old Gun/mod.txt",
        "name(\"Gun\")\n"
        "description(\"Shoots\")\n");
    VFS *const vfs = M_CreateGameVfs();
    CHECK_EQ_INT(M_Mount(vfs, 1), 1);
    char *const name = GameMods_GetName(0, "en");
    CHECK_EQ_STR(name, "old_gun");
    Memory_Free(name);
    CHECK(GameMods_GetDescription(0, "en") == nullptr);
    Vfs_Destroy(vfs);
    M_End();
}

TEST(a_mod_names_the_old_key_of_its_switch)
{
    M_Begin();
    M_Write("mods/a/mod.txt", "setting(tab=sound_misc, old=old_flag)\n");
    M_Write("mods/b/mod.txt", "setting(tab=sound_misc)\n");
    GameMods_SetSettingsFunc(M_CaptureOldKey);
    VFS *const vfs = M_CreateGameVfs();
    CHECK_EQ_INT(M_Mount(vfs, 1), 2);
    CHECK_EQ_STR(m_OldKey, "old_flag");
    Vfs_Destroy(vfs);
    GameMods_SetSettingsFunc(nullptr);
    M_End();
}

TEST(a_mod_places_its_switch_with_setting)
{
    M_Begin();
    M_Write(
        "mods/placed/mod.txt",
        "setting(tab=sound_misc, after=audio.some_key, other=1, 5)\n");
    M_Write("mods/plain/mod.txt", "setting()\n");
    M_Write("mods/half/mod.txt", "setting(after=\"a.b\")\n");
    VFS *const vfs = M_CreateGameVfs();
    CHECK_EQ_INT(M_Mount(vfs, 1), 3);
    CHECK_EQ_STR(GameMods_GetId(0), "half");
    CHECK_EQ_STR(GameMods_GetTab(0), "gameplay_mods");
    CHECK_EQ_STR(GameMods_GetAfter(0), "a.b");
    CHECK_EQ_STR(GameMods_GetId(1), "placed");
    CHECK_EQ_STR(GameMods_GetTab(1), "sound_misc");
    CHECK_EQ_STR(GameMods_GetAfter(1), "audio.some_key");
    CHECK_EQ_STR(GameMods_GetId(2), "plain");
    CHECK_EQ_STR(GameMods_GetTab(2), "gameplay_mods");
    CHECK(GameMods_GetAfter(2) == nullptr);
    Vfs_Destroy(vfs);
    M_End();
}

TEST(a_mod_with_no_switch_is_always_mounted)
{
    M_Begin();
    M_Write("mods/Big Gun/mod.txt", "");
    M_Write("mods/fixed/mod.txt", "setting(switch=no)\n");
    M_Write("mods/fixed/images/title.webp", "fixed");
    GameMods_SetSettingsFunc(M_SetSettings);
    m_SettingCalls = 0;
    m_SettingValue = false;
    VFS *const vfs = M_CreateGameVfs();
    CHECK_EQ_INT(M_Mount(vfs, 1), 1);
    M_CheckContent(vfs, "images/title.webp", "fixed");
    CHECK_EQ_INT(m_SettingCalls, 1);
    CHECK(GameMods_HasSwitch(0));
    CHECK(!GameMods_IsEnabled(0));
    CHECK_EQ_STR(GameMods_GetId(1), "fixed");
    CHECK(!GameMods_HasSwitch(1));
    CHECK(GameMods_GetSettingKey(1) == nullptr);
    CHECK(GameMods_IsEnabled(1));
    Vfs_Destroy(vfs);
    M_End();
}

TEST(a_hidden_mod_has_no_switch_and_is_always_mounted)
{
    M_Begin();
    M_Write("mods/pack/mod.txt", "hidden()\n");
    VFS *const vfs = M_CreateGameVfs();
    CHECK_EQ_INT(M_Mount(vfs, 1), 1);
    CHECK(GameMods_IsHidden(0));
    CHECK(!GameMods_HasSwitch(0));
    CHECK(GameMods_IsEnabled(0));
    Vfs_Destroy(vfs);
    M_End();
}

TEST(a_hidden_mod_leaves_out_its_setting_call)
{
    M_Begin();
    M_Write(
        "mods/pack/mod.txt",
        "hidden()\nsetting(switch=yes, tab=sound_misc, after=audio.key)\n");
    M_Write("mods/pack/images/title.webp", "modded");
    VFS *const vfs = M_CreateGameVfs();
    CHECK_EQ_INT(M_Mount(vfs, 1), 1);
    M_CheckContent(vfs, "images/title.webp", "modded");
    CHECK(GameMods_IsHidden(0));
    CHECK(!GameMods_HasSwitch(0));
    CHECK(GameMods_GetSettingKey(0) == nullptr);
    CHECK_EQ_STR(GameMods_GetTab(0), "gameplay_mods");
    CHECK(GameMods_GetAfter(0) == nullptr);
    Vfs_Destroy(vfs);
    M_End();
}

TEST(a_mod_applies_with_the_mods_it_requires)
{
    M_Begin();
    M_Write("mods/outfits/mod.txt", "setting(switch=no)\n");
    M_Write("mods/pack/mod.txt", "requires(outfits)\nhidden()\n");
    VFS *const vfs = M_CreateGameVfs();
    CHECK_EQ_INT(M_Mount(vfs, 1), 2);
    CHECK_EQ_STR(GameMods_GetId(1), "pack");
    CHECK(GameMods_IsEnabled(1));
    CHECK(GameMods_GetMissing(1) == nullptr);
    CHECK(GameMods_GetReason(1) == GAME_MOD_REASON_NONE);
    CHECK_EQ_INT(M_FindById("pack"), 1);
    CHECK_EQ_INT(GameMods_GetMountIndex(2), GAME_MOD_NONE);
    Vfs_Destroy(vfs);
    M_End();
}

TEST(a_required_mod_for_another_game_is_skipped)
{
    M_Begin();
    M_Write("mods/outfits/mod.txt", "setting(switch=no)\n");
    M_Write("mods/pack1/mod.txt", "game(tr1)\nrequires(outfits)\nhidden()\n");
    M_Write("mods/pack2/mod.txt", "game(tr2)\nrequires(outfits)\nhidden()\n");
    M_Write("mods/set/mod.txt", "requires(outfits, pack1, pack2)\n");
    VFS *const vfs = M_CreateGameVfs();
    CHECK_EQ_INT(M_Mount(vfs, 1), 3);
    const int32_t set = M_FindById("set");
    CHECK(GameMods_IsEnabled(set));
    CHECK(GameMods_GetMissing(set) == nullptr);
    Vfs_Destroy(vfs);

    VFS *const vfs2 = M_CreateGameVfs();
    CHECK_EQ_INT(M_Mount(vfs2, 2), 3);
    CHECK(GameMods_IsEnabled(M_FindById("set")));
    Vfs_Destroy(vfs2);
    M_End();
}

TEST(a_mod_comes_after_the_mods_it_requires)
{
    M_Begin();
    M_Write("mods/a_pack/mod.txt", "requires(outfits)\nhidden()\n");
    M_Write("mods/b_other/mod.txt", "setting(switch=no)\n");
    M_Write("mods/outfits/mod.txt", "setting(switch=no)\n");
    VFS *const vfs = M_CreateGameVfs();
    CHECK_EQ_INT(M_Mount(vfs, 1), 3);
    CHECK_EQ_STR(GameMods_GetId(GameMods_GetMountIndex(0)), "b_other");
    CHECK_EQ_STR(GameMods_GetId(GameMods_GetMountIndex(1)), "outfits");
    CHECK_EQ_STR(GameMods_GetId(GameMods_GetMountIndex(2)), "a_pack");
    CHECK_EQ_STR(GameMods_GetId(0), "a_pack");
    Vfs_Destroy(vfs);
    M_End();
}

TEST(a_mod_moves_only_behind_the_mods_it_requires)
{
    M_Begin();
    M_Write("mods/a_pack/mod.txt", "requires(outfits)\nhidden()\n");
    M_Write("mods/b_other/mod.txt", "setting(switch=no)\n");
    M_Write("mods/outfits/mod.txt", "setting(switch=no)\n");
    M_Write("mods/z_late/mod.txt", "setting(switch=no)\n");
    VFS *const vfs = M_CreateGameVfs();
    CHECK_EQ_INT(M_Mount(vfs, 1), 4);
    CHECK_EQ_STR(GameMods_GetId(GameMods_GetMountIndex(0)), "b_other");
    CHECK_EQ_STR(GameMods_GetId(GameMods_GetMountIndex(1)), "outfits");
    CHECK_EQ_STR(GameMods_GetId(GameMods_GetMountIndex(2)), "a_pack");
    CHECK_EQ_STR(GameMods_GetId(GameMods_GetMountIndex(3)), "z_late");
    Vfs_Destroy(vfs);
    M_End();
}

TEST(a_mod_of_a_cycle_comes_before_the_mods_that_require_it)
{
    M_Begin();
    M_Write("mods/a/mod.txt", "requires(b)\n");
    M_Write("mods/b/mod.txt", "requires(a)\n");
    M_Write("mods/c/mod.txt", "requires(a)\n");
    VFS *const vfs = M_CreateGameVfs();
    M_Mount(vfs, 1);
    CHECK_EQ_STR(GameMods_GetId(GameMods_GetMountIndex(0)), "a");
    CHECK_EQ_STR(GameMods_GetId(GameMods_GetMountIndex(1)), "b");
    CHECK_EQ_STR(GameMods_GetId(GameMods_GetMountIndex(2)), "c");
    Vfs_Destroy(vfs);
    M_End();
}

TEST(a_mod_that_requires_itself_is_not_mounted)
{
    M_Begin();
    M_Write("mods/a/mod.txt", "requires(a)\n");
    M_Write("mods/b/mod.txt", "setting(switch=no)\n");
    VFS *const vfs = M_CreateGameVfs();
    CHECK_EQ_INT(M_Mount(vfs, 1), 1);
    CHECK(!GameMods_IsEnabled(M_FindById("a")));
    CHECK(GameMods_IsEnabled(M_FindById("b")));
    Vfs_Destroy(vfs);
    M_End();
}

TEST(no_mod_of_a_cycle_of_requirements_is_mounted)
{
    M_Begin();
    M_Write("mods/a/mod.txt", "requires(b)\n");
    M_Write("mods/b/mod.txt", "requires(c)\n");
    M_Write("mods/c/mod.txt", "requires(a)\n");
    M_Write("mods/d/mod.txt", "requires(a)\n");
    M_Write("mods/e/mod.txt", "setting(switch=no)\n");
    VFS *const vfs = M_CreateGameVfs();
    CHECK_EQ_INT(M_Mount(vfs, 1), 1);
    CHECK(!GameMods_IsEnabled(M_FindById("a")));
    CHECK(!GameMods_IsEnabled(M_FindById("b")));
    CHECK(!GameMods_IsEnabled(M_FindById("c")));
    CHECK(!GameMods_IsEnabled(M_FindById("d")));
    CHECK_EQ_INT(GameMods_GetReason(0), GAME_MOD_REASON_CYCLE);
    CHECK_EQ_INT(GameMods_GetReason(1), GAME_MOD_REASON_CYCLE);
    CHECK_EQ_INT(GameMods_GetReason(2), GAME_MOD_REASON_CYCLE);
    CHECK(GameMods_GetMissing(0) == nullptr);
    CHECK(GameMods_GetMissing(1) == nullptr);
    CHECK(GameMods_GetMissing(2) == nullptr);
    CHECK_EQ_STR(GameMods_GetMissing(3)->id, "a");
    CHECK_EQ_INT(GameMods_GetReason(3), GAME_MOD_REASON_LACKS_REQUIREMENT);
    CHECK_EQ_INT(GameMods_GetMissing(3)->reason, GAME_MOD_REASON_CYCLE);
    CHECK(GameMods_IsEnabled(M_FindById("e")));
    Vfs_Destroy(vfs);
    M_End();
}

TEST(a_mod_requires_more_mods_than_one_call_takes)
{
    M_Begin();
    const char *const ids[] = { "a", "b", "c", "d", "e", "f", "g", "h", "i" };
    for (int32_t i = 0; i < (int32_t)ARRAY_SIZE(ids); i++) {
        M_Write(
            String_FormatStatic("mods/%s/mod.txt", ids[i]),
            "setting(switch=no)\n");
    }
    M_Write(
        "mods/pack/mod.txt",
        "requires(a, b, c, d, e, f, g, h)\nrequires(i, z)\nhidden()\n");
    VFS *const vfs = M_CreateGameVfs();
    CHECK_EQ_INT(M_Mount(vfs, 1), 9);
    CHECK_EQ_STR(GameMods_GetId(9), "pack");
    CHECK_EQ_STR(GameMods_GetMissing(9)->id, "z");
    CHECK_EQ_INT(GameMods_GetMissing(9)->reason, GAME_MOD_REASON_NOT_INSTALLED);
    Vfs_Destroy(vfs);
    M_End();
}

TEST(a_mod_missing_what_it_requires_is_not_mounted)
{
    M_Begin();
    M_Write("mods/base/mod.txt", "requires(outfits)\nhidden()\n");
    M_Write("mods/pack/mod.txt", "requires(base)\nhidden()\n");
    VFS *const vfs = M_CreateGameVfs();
    CHECK_EQ_INT(M_Mount(vfs, 1), 0);
    CHECK_EQ_STR(GameMods_GetMissing(0)->id, "outfits");
    CHECK(!GameMods_IsEnabled(0));
    CHECK_EQ_STR(GameMods_GetMissing(1)->id, "outfits");
    CHECK_EQ_INT(GameMods_GetMissing(1)->reason, GAME_MOD_REASON_NOT_INSTALLED);
    CHECK_EQ_INT(GameMods_GetReason(1), GAME_MOD_REASON_LACKS_REQUIREMENT);
    CHECK(!GameMods_IsEnabled(1));
    Vfs_Destroy(vfs);
    M_End();
}

TEST(a_required_id_turns_into_an_id_like_a_mod_name)
{
    M_Begin();
    M_Write("mods/my_base/mod.txt", "");
    M_Write("mods/pack/mod.txt", "requires(\"My Base\")\n");
    VFS *const vfs = M_CreateGameVfs();
    CHECK_EQ_INT(M_Mount(vfs, 1), 2);
    CHECK(GameMods_GetMissing(1) == nullptr);
    Vfs_Destroy(vfs);
    M_End();
}

TEST(a_hidden_mod_that_fails_is_the_missing_mod_of_a_visible_one)
{
    M_Begin();
    const M_ITEM items[] = { { "mod.txt", "hidden()\n" } };
    M_WriteZip("mods/base.zip", items, 1);
    M_Write("mods/pack/mod.txt", "requires(base)\n");
    GameMods_SetSettingsFunc(M_BreakBaseZipNoSwitch);
    VFS *const vfs = M_CreateGameVfs();
    CHECK_EQ_INT(M_Mount(vfs, 1), 0);
    CHECK_EQ_STR(GameMods_GetMissing(1)->id, "base");
    Vfs_Destroy(vfs);
    M_End();
}

TEST(a_mod_that_needs_a_mod_that_fails_to_mount_is_not_mounted)
{
    M_Begin();
    const M_ITEM items[] = { { "mod.txt", "" } };
    M_WriteZip("mods/base.zip", items, 1);
    M_Write("mods/pack/mod.txt", "requires(base)\nhidden()\n");
    GameMods_SetSettingsFunc(M_BreakBaseZip);
    VFS *const vfs = M_CreateGameVfs();
    CHECK_EQ_INT(M_Mount(vfs, 1), 0);
    CHECK(!GameMods_IsEnabled(0));
    CHECK_EQ_INT(GameMods_GetReason(0), GAME_MOD_REASON_MOUNT_FAILED);
    CHECK_EQ_STR(GameMods_GetId(1), "pack");
    CHECK_EQ_STR(GameMods_GetMissing(1)->id, "base");
    CHECK_EQ_INT(GameMods_GetMissing(1)->reason, GAME_MOD_REASON_MOUNT_FAILED);
    CHECK(!GameMods_IsEnabled(1));
    Vfs_Destroy(vfs);
    M_End();
}

TEST(a_switched_off_mod_names_the_mod_it_needs)
{
    M_Begin();
    M_Write("mods/Big Gun/mod.txt", "requires(absent)\n");
    GameMods_SetSettingsFunc(M_SetSettings);
    m_SettingValue = false;
    VFS *const vfs = M_CreateGameVfs();
    CHECK_EQ_INT(M_Mount(vfs, 1), 0);
    CHECK_EQ_INT(GameMods_GetReason(0), GAME_MOD_REASON_SWITCHED_OFF);
    CHECK_EQ_STR(GameMods_GetMissing(0)->id, "absent");
    CHECK_EQ_INT(GameMods_GetMissing(0)->reason, GAME_MOD_REASON_NOT_INSTALLED);
    Vfs_Destroy(vfs);
    M_End();
}

TEST(a_failed_script_stops_the_mods_that_require_the_mod)
{
    M_Begin();
    M_Write("mods/a/mod.txt", "setting(switch=no)\n");
    M_Write("mods/b/mod.txt", "requires(a)\nhidden()\n");
    M_Write("mods/c/mod.txt", "requires(b)\n");
    M_Write("mods/d/mod.txt", "setting(switch=no)\n");
    VFS *const vfs = M_CreateGameVfs();
    CHECK_EQ_INT(M_Mount(vfs, 1), 4);
    GameMods_MarkScriptFailed(0);
    CHECK(GameMods_HasScriptFailed(0));
    CHECK_EQ_INT(GameMods_GetReason(0), GAME_MOD_REASON_SCRIPT_FAILED);
    CHECK(!GameMods_HasScriptFailed(1));
    CHECK_EQ_STR(GameMods_GetMissing(1)->id, "a");
    CHECK_EQ_INT(GameMods_GetMissing(1)->reason, GAME_MOD_REASON_SCRIPT_FAILED);
    CHECK_EQ_STR(GameMods_GetMissing(2)->id, "a");
    CHECK_EQ_INT(GameMods_GetReason(2), GAME_MOD_REASON_LACKS_REQUIREMENT);
    CHECK_EQ_INT(GameMods_GetReason(3), GAME_MOD_REASON_NONE);
    for (int32_t i = 0; i < 4; i++) {
        CHECK(GameMods_IsEnabled(i));
    }
    Vfs_Destroy(vfs);
    M_End();
}

TEST(a_failed_script_of_a_hidden_mod_stops_the_mods_that_require_it)
{
    M_Begin();
    M_Write("mods/a/mod.txt", "hidden()\n");
    M_Write("mods/b/mod.txt", "requires(a)\nhidden()\n");
    M_Write("mods/c/mod.txt", "requires(b)\n");
    VFS *const vfs = M_CreateGameVfs();
    CHECK_EQ_INT(M_Mount(vfs, 1), 3);
    GameMods_MarkScriptFailed(0);
    CHECK_EQ_STR(GameMods_GetMissing(2)->id, "a");
    CHECK_EQ_INT(GameMods_GetMissing(2)->index, 0);
    CHECK_EQ_INT(GameMods_GetMissing(2)->reason, GAME_MOD_REASON_SCRIPT_FAILED);
    CHECK_EQ_INT(GameMods_GetReason(2), GAME_MOD_REASON_LACKS_REQUIREMENT);
    Vfs_Destroy(vfs);
    M_End();
}

TEST(a_failed_script_is_the_missing_mod_of_a_switched_off_mod)
{
    M_Begin();
    M_Write("mods/base/mod.txt", "setting(switch=no)\n");
    M_Write("mods/gun/mod.txt", "requires(base)\n");
    GameMods_SetSettingsFunc(M_SetGunSettings);
    VFS *const vfs = M_CreateGameVfs();
    CHECK_EQ_INT(M_Mount(vfs, 1), 1);
    CHECK(GameMods_GetMissing(1) == nullptr);
    GameMods_MarkScriptFailed(0);
    CHECK_EQ_INT(GameMods_GetReason(1), GAME_MOD_REASON_SWITCHED_OFF);
    CHECK_EQ_STR(GameMods_GetMissing(1)->id, "base");
    CHECK_EQ_INT(GameMods_GetMissing(1)->reason, GAME_MOD_REASON_SCRIPT_FAILED);
    Vfs_Destroy(vfs);
    M_End();
}

TEST(every_mod_that_requires_itself_through_others_is_in_a_cycle)
{
    M_Begin();
    M_Write("mods/a/mod.txt", "requires(b, c)\n");
    M_Write("mods/b/mod.txt", "requires(a)\n");
    M_Write("mods/c/mod.txt", "requires(a)\n");
    M_Write("mods/d/mod.txt", "requires(c)\n");
    VFS *const vfs = M_CreateGameVfs();
    CHECK_EQ_INT(M_Mount(vfs, 1), 0);
    CHECK_EQ_INT(GameMods_GetReason(0), GAME_MOD_REASON_CYCLE);
    CHECK_EQ_INT(GameMods_GetReason(1), GAME_MOD_REASON_CYCLE);
    CHECK_EQ_INT(GameMods_GetReason(2), GAME_MOD_REASON_CYCLE);
    CHECK_EQ_INT(GameMods_GetReason(3), GAME_MOD_REASON_LACKS_REQUIREMENT);
    CHECK_EQ_STR(GameMods_GetMissing(3)->id, "c");
    CHECK_EQ_INT(GameMods_GetMissing(3)->reason, GAME_MOD_REASON_CYCLE);
    CHECK_EQ_STR(GameMods_GetId(GameMods_GetMountIndex(3)), "d");
    Vfs_Destroy(vfs);
    M_End();
}

TEST(a_mod_reached_only_through_a_finished_part_of_a_cycle_is_in_it)
{
    M_Begin();
    M_Write("mods/a/mod.txt", "requires(b, c)\n");
    M_Write("mods/b/mod.txt", "requires(a)\n");
    M_Write("mods/c/mod.txt", "requires(b)\n");
    M_Write("mods/d/mod.txt", "setting(switch=no)\n");
    VFS *const vfs = M_CreateGameVfs();
    CHECK_EQ_INT(M_Mount(vfs, 1), 1);
    CHECK_EQ_INT(GameMods_GetReason(0), GAME_MOD_REASON_CYCLE);
    CHECK_EQ_INT(GameMods_GetReason(1), GAME_MOD_REASON_CYCLE);
    CHECK_EQ_INT(GameMods_GetReason(2), GAME_MOD_REASON_CYCLE);
    CHECK_EQ_INT(GameMods_GetReason(3), GAME_MOD_REASON_NONE);
    Vfs_Destroy(vfs);
    M_End();
}

TEST(a_failed_script_leaves_a_mod_that_lacked_a_mod_at_mount_as_it_was)
{
    M_Begin();
    M_Write("mods/a/mod.txt", "setting(switch=no)\n");
    M_Write("mods/b/mod.txt", "requires(a, absent)\n");
    VFS *const vfs = M_CreateGameVfs();
    CHECK_EQ_INT(M_Mount(vfs, 1), 1);
    GameMods_MarkScriptFailed(0);
    CHECK_EQ_INT(GameMods_GetReason(1), GAME_MOD_REASON_LACKS_REQUIREMENT);
    CHECK_EQ_STR(GameMods_GetMissing(1)->id, "absent");
    CHECK_EQ_INT(GameMods_GetMissing(1)->reason, GAME_MOD_REASON_NOT_INSTALLED);
    Vfs_Destroy(vfs);
    M_End();
}

static void M_SetGunOff(GAME_MOD_SETTING *const settings, const int32_t count)
{
    for (int32_t i = 0; i < count; i++) {
        settings[i].value = strcmp(settings[i].key, "mods.gun.enabled") != 0;
    }
}

static void M_CheckDescription(const int32_t index, const char *const expected)
{
    char *const text = GameModDescription_Build(index, "en");
    CHECK_EQ_STR(text, expected);
    Memory_Free(text);
}

TEST(a_switch_names_a_required_mod_by_its_name)
{
    GameString_Reset();
    M_Begin();
    M_Write("mods/gun/mod.txt", "");
    M_Write(
        "mods/gun/cfg/strings.txt", "settings/mods.gun.enabled/title = Gun\n");
    M_Write("mods/pack/mod.txt", "requires(gun)\n");
    M_Write(
        "mods/pack/cfg/strings.txt",
        "settings/mods.pack.enabled/description = Adds outfits.\n");
    GameMods_SetSettingsFunc(M_SetGunOff);
    VFS *const vfs = M_CreateGameVfs();
    CHECK_EQ_INT(M_Mount(vfs, 1), 0);
    M_CheckDescription(
        1,
        "Adds outfits.\n\n"
        "It needs the mod Gun, which is switched off.\n\n"
        "The change applies when a game starts again.");
    Vfs_Destroy(vfs);
    M_End();
    GameString_Clear();
}

TEST(a_switch_names_a_mod_that_is_not_installed_by_its_id)
{
    GameString_Reset();
    M_Begin();
    M_Write("mods/pack/mod.txt", "requires(absent)\n");
    VFS *const vfs = M_CreateGameVfs();
    CHECK_EQ_INT(M_Mount(vfs, 1), 0);
    M_CheckDescription(
        0,
        "It needs the mod absent, which is not installed.\n\n"
        "The change applies when a game starts again.");
    Vfs_Destroy(vfs);
    M_End();
    GameString_Clear();
}

TEST(a_switch_does_not_name_a_hidden_mod)
{
    GameString_Reset();
    M_Begin();
    const M_ITEM items[] = { { "mod.txt", "hidden()\n" } };
    M_WriteZip("mods/base.zip", items, 1);
    M_Write("mods/pack/mod.txt", "requires(base)\n");
    GameMods_SetSettingsFunc(M_BreakBaseZipNoSwitch);
    VFS *const vfs = M_CreateGameVfs();
    CHECK_EQ_INT(M_Mount(vfs, 1), 0);
    M_CheckDescription(
        1,
        "It needs a mod that does not apply.\n\n"
        "The change applies when a game starts again.");
    Vfs_Destroy(vfs);
    M_End();
    GameString_Clear();
}

TEST(a_switch_says_that_a_hidden_mod_failed_at_a_startup_script)
{
    GameString_Reset();
    M_Begin();
    M_Write("mods/a/mod.txt", "hidden()\n");
    M_Write("mods/b/mod.txt", "requires(a)\n");
    VFS *const vfs = M_CreateGameVfs();
    CHECK_EQ_INT(M_Mount(vfs, 1), 2);
    GameMods_MarkScriptFailed(0);
    M_CheckDescription(
        1,
        "It needs a mod that failed at a startup script.\n\n"
        "The change applies when a game starts again.");
    Vfs_Destroy(vfs);
    M_End();
    GameString_Clear();
}

TEST(a_switch_says_why_its_own_mod_does_not_apply)
{
    GameString_Reset();
    M_Begin();
    M_Write("mods/a/mod.txt", "requires(a)\n");
    M_Write("mods/b/mod.txt", "");
    VFS *const vfs = M_CreateGameVfs();
    CHECK_EQ_INT(M_Mount(vfs, 1), 1);
    M_CheckDescription(
        0,
        "It is in a cycle of requirements.\n\n"
        "The change applies when a game starts again.");
    GameMods_MarkScriptFailed(1);
    M_CheckDescription(
        1,
        "It failed at a startup script.\n\n"
        "The change applies when a game starts again.");
    Vfs_Destroy(vfs);
    M_End();
    GameString_Clear();
}
