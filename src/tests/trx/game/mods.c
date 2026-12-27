#define _XOPEN_SOURCE 700

#include <harness/harness.h>

#include <trx/core/file.h>
#include <trx/core/memory.h>
#include <trx/core/strings.h>
#include <trx/core/vfs.h>
#include <trx/game/mods.h>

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
    CHECK_EQ_STR(settings[0].key, "mods.big_gun_enabled");
    CHECK(settings[0].default_value);
    CHECK(settings[0].value);
    settings[0].value = m_SettingValue;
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

TEST(a_mod_mounts_only_while_its_when_options_are_on)
{
    M_Begin();
    M_Write(
        "mods/Big Gun/mod.txt",
        "option(enabled, default=true)\n"
        "when(enabled)\n");
    M_Write("mods/Big Gun/images/title.webp", "modded");
    GameMods_SetSettingsFunc(M_SetSettings);
    m_SettingCalls = 0;

    m_SettingValue = false;
    VFS *const vfs = M_CreateGameVfs();
    CHECK_EQ_INT(M_Mount(vfs, 1), 0);
    M_CheckContent(vfs, "images/title.webp", "shipped");
    Vfs_Destroy(vfs);

    m_SettingValue = true;
    VFS *const vfs2 = M_CreateGameVfs();
    CHECK_EQ_INT(M_Mount(vfs2, 1), 1);
    M_CheckContent(vfs2, "images/title.webp", "modded");
    Vfs_Destroy(vfs2);

    CHECK_EQ_INT(m_SettingCalls, 2);
    CHECK_EQ_INT(GameMods_GetSettingCount(), 1);
    CHECK_EQ_STR(GameMods_GetSettingKey(0), "mods.big_gun_enabled");
    M_End();
}

TEST(a_mod_whose_when_names_no_option_is_not_mounted)
{
    M_Begin();
    VFS *const vfs = M_CreateGameVfs();
    M_Write("mods/m/mod.txt", "when(missing)\n");
    CHECK_EQ_INT(M_Mount(vfs, 1), 0);
    Vfs_Destroy(vfs);
    M_End();
}

TEST(a_setting_takes_the_name_in_the_players_language)
{
    M_Begin();
    VFS *const vfs = M_CreateGameVfs();
    M_Write(
        "mods/gun/mod.txt",
        "name(\"Gun\")\n"
        "name(\"Dzialo\", lang=\"pl\")\n"
        "description(\"Shoots\")\n"
        "option(enabled)\n"
        "option(fast, default=false)\n");
    CHECK_EQ_INT(M_Mount(vfs, 1), 1);
    CHECK_EQ_INT(GameMods_GetSettingCount(), 2);
    CHECK_EQ_STR(GameMods_GetSettingKey(1), "mods.gun_fast");

    const struct {
        const char *lang;
        const char *title;
    } cases[] = {
        { "pl", "Dzialo: enabled" },
        { "pl-pl", "Dzialo: enabled" },
        { "de", "Gun: enabled" },
        { nullptr, "Gun: enabled" },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        char *const title = GameMods_GetSettingTitle(0, cases[i].lang);
        CHECK_EQ_STR(title, cases[i].title);
        Memory_Free(title);
    }
    CHECK_EQ_STR(GameMods_GetSettingDescription(1, "de"), "Shoots");
    Vfs_Destroy(vfs);
    M_End();
}
