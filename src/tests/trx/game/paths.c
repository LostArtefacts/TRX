#define _XOPEN_SOURCE 700
#include <harness/harness.h>
#include <harness/stubs_paths.h>

#include <trx/core/file.h>
#include <trx/core/memory.h>
#include <trx/core/strings.h>
#include <trx/core/utils.h>
#include <trx/core/vector.h>
#include <trx/core/vfs.h>
#include <trx/core/vfs/memory.h>
#include <trx/game/paths.h>
#include <trx/game/shell/args.h>

#include <ftw.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

// The shipped tree, which holds a games/ directory the way an install does.
#define M_SHIP_DIR TEST_SHIP_DIR
// A directory that does not exist, so that it holds no cfg/.
#define M_PACKAGE_BIN "/fake/pkg/bin"
// The directory of the executable, as the platform reports it.
#define M_BASE_DIR "/fake/base"
// An install made on disk for one test.
#define M_INSTALL "paths_install_tree"
// A ship root and a user data root, each with a games directory.
#define M_ROOTS "paths_roots_tree"
#define M_ROOTS_SHIP M_ROOTS "/ship/games"
#define M_ROOTS_USER M_ROOTS "/user/games"
#define M_TREE "paths_layer_tree"

static const char *const m_TreeFiles[] = {
    M_TREE "/data/images/a.webp",
    M_TREE "/data/images/b.webp",
    M_TREE "/data/images/c.webp",
    M_TREE "/games/base/images/a.webp",
    M_TREE "/games/base/images/b.webp",
    M_TREE "/games/custom/Images/A.webp",
    M_TREE "/games/custom/Images/e.webp",
    M_TREE "/d.webp",
    // clang-format off
    M_TREE "/games/custom/config_1.json5",
    M_TREE "/games/custom/cfg/config_3.json5",
    M_TREE "/games/base/cfg/config_2.json5",
    M_TREE "/games/base/config_1.json5",
    M_TREE "/cfg/config_1.json5",
    M_TREE "/games/base/config_2.json5",
    M_TREE "/cfg/config_2.json5",
    M_TREE "/cfg/config_3.json5",
    M_TREE "/direct/level_1.tr4",
    M_TREE "/direct/level_1.lua",
    M_TREE "/direct/level_2.tr4",
    M_TREE "/games/grand/config_4.json5",
    M_TREE "/data/config_5.json5",
    M_TREE "/config_5.json5",

    M_TREE "/games/custom/injections/inject_1.bin",
    M_TREE "/games/base/injections/inject_1.bin",
    M_TREE "/data/injections/inject_1.bin",
    M_TREE "/inject_1.bin",
    M_TREE "/games/base/injections/inject_2.bin",
    M_TREE "/data/injections/inject_2.bin",
    M_TREE "/data/injections/inject_3.bin",
    M_TREE "/inject_3.bin",
    M_TREE "/inject_4.bin",
    M_TREE "/cfg/inject_5.bin",

    M_TREE "/games/custom/scripts/script_1.lua",
    M_TREE "/games/base/scripts/script_1.lua",
    M_TREE "/data/scripts/script_1.lua",
    M_TREE "/games/base/scripts/script_2.lua",
    M_TREE "/data/scripts/script_2.lua",
    M_TREE "/data/scripts/script_3.lua",
    M_TREE "/script_4.lua",

    M_TREE "/games/custom/sound_1.sfx",
    M_TREE "/games/base/sound_1.sfx",
    M_TREE "/data/sound_1.sfx",
    M_TREE "/sound_1.sfx",
    M_TREE "/games/base/sound_2.sfx",
    M_TREE "/data/sound_2.sfx",
    M_TREE "/data/sound_3.sfx",
    M_TREE "/sound_3.sfx",
    M_TREE "/sound_4.sfx",
    M_TREE "/cfg/sound_5.sfx",

    M_TREE "/games/custom/cfg/shaders/shader_1.glsl",
    M_TREE "/games/custom/shaders/shader_1.glsl",
    M_TREE "/games/base/shaders/shader_1.glsl",
    M_TREE "/shaders/shader_1.glsl",
    M_TREE "/cfg/shaders/shader_1.glsl",
    M_TREE "/games/base/shaders/shader_2.glsl",
    M_TREE "/shaders/shader_2.glsl",
    M_TREE "/shaders/shader_3.glsl",
    M_TREE "/cfg/shaders/shader_3.glsl",
    M_TREE "/cfg/shaders/shader_4.glsl",
    M_TREE "/data/shaders/shader_5.glsl",

    M_TREE "/games/custom/cfg/presets/a.json5",
    M_TREE "/games/base/cfg/Presets/A.json5",
    M_TREE "/games/base/cfg/Presets/b.json5",
    M_TREE "/cfg/presets/b.json5",
    M_TREE "/cfg/presets/c.json5",

    M_TREE "/games/custom/fmv/fmv_1.avi",
    M_TREE "/games/base/fmv/fmv_1.avi",
    M_TREE "/fmv_1.avi",
    M_TREE "/games/base/fmv/fmv_2.mp4",
    M_TREE "/fmv_3.avi",

    M_TREE "/games/custom/Music/Track01.ogg",
    M_TREE "/games/base/music/track01.ogg",
    M_TREE "/games/base/music/track02.flac",
    M_TREE "/games/grand/music/track03.ogg",
    M_TREE "/games/base/audio/cdaudio.wad",
    M_TREE "/games/base/music/cdaudio.wad",
    M_TREE "/cdaudio.dat",

    M_TREE "/games/custom/Levels/level_1.phd",
    M_TREE "/games/base/levels/level_1.phd",
    M_TREE "/games/base/levels/title.phd",
    M_TREE "/level_2.phd",
    M_TREE "/games/base/cuts/cut_1.phd",

    M_TREE "/lua/common/x.lua",
    M_TREE "/lua/common/y.lua",
    M_TREE "/games/custom/lua/common/x.lua",
    M_TREE "/lua/startup/a.lua",
    M_TREE "/lua/startup/c.lua",
    M_TREE "/lua/startup/tool/init.lua",
    M_TREE "/games/custom/lua/startup/b.lua",
    M_TREE "/games/base/lua/startup/a.lua",
    M_TREE "/games/base/lua/startup/tool/init.lua",
    // clang-format on
};

static const SHELL_GAME m_TreeGames[] = {
    { .name = "custom", .base_game = "base" },
    { .name = "base", .base_game = "grand" },
    { .name = "grand" },
};

static char m_TreeRoot[PATH_MAX];
static char m_RunDir[] = "paths_run_XXXXXX";
static char m_RunRoot[PATH_MAX];

static const char *const m_RootDirs[] = {
    M_ROOTS,
    M_ROOTS "/ship",
    M_ROOTS "/ship/cfg",
    M_ROOTS_SHIP,
    M_ROOTS_SHIP "/tr1",
    M_ROOTS_SHIP "/tr1/scripts",
    M_ROOTS_SHIP "/tr2",
    M_ROOTS "/user",
    M_ROOTS_USER,
    M_ROOTS_USER "/tr1",
    M_ROOTS_USER "/tr1/levels",
    M_ROOTS_USER "/tr1/scripts",
    M_ROOTS_USER "/tr3",
    M_ROOTS_USER "/tr3/levels",
    M_ROOTS_USER "/mine",
};

static const char *const m_RootFiles[] = {
    M_ROOTS_SHIP "/tr1/gameflow.json5",  M_ROOTS_SHIP "/tr1/scripts/new.lua",
    M_ROOTS_SHIP "/tr2/gameflow.json5",  M_ROOTS_USER "/tr1/gameflow.json5",
    M_ROOTS_USER "/tr1/levels/gym.phd",  M_ROOTS_USER "/tr1/scripts/NEW.lua",
    M_ROOTS_USER "/mine/gameflow.json5",
};
static bool m_InRunDir = false;
static const SHELL_ARGS m_NoArgs = {};

static void M_MakeParents(const char *const path)
{
    char buf[PATH_MAX];
    snprintf(buf, sizeof(buf), "%s", path);
    for (char *p = strchr(buf, '/'); p != nullptr; p = strchr(p + 1, '/')) {
        *p = '\0';
        mkdir(buf, 0755);
        *p = '/';
    }
}

static int M_RemoveEntry(
    const char *const path, const struct stat *const sb, const int flag,
    struct FTW *const ftw)
{
    return remove(path);
}

// Each process works in a directory of its own, so that parallel runs of this
// test do not delete each other's files.
static void M_EnterRunDir(void)
{
    if (m_InRunDir) {
        return;
    }
    CHECK_NOT_NULL(mkdtemp(m_RunDir));
    CHECK(chdir(m_RunDir) == 0);
    CHECK_NOT_NULL(realpath(".", m_RunRoot));
    m_InRunDir = true;
}

static void M_SetFakeHome(void)
{
    setenv("XDG_DATA_HOME", "/xdg/data", 1);
    setenv("XDG_CONFIG_HOME", "/xdg/config", 1);
    setenv("XDG_CACHE_HOME", "/xdg/cache", 1);
    setenv("XDG_STATE_HOME", "/xdg/state", 1);
    setenv("HOME", "/home/p", 1);
}

static void M_LeaveRunDir(void)
{
    if (!m_InRunDir) {
        return;
    }
    M_SetFakeHome();
    CHECK(chdir("..") == 0);
    nftw(m_RunDir, M_RemoveEntry, 16, FTW_DEPTH | FTW_PHYS);
    memcpy(m_RunDir, "paths_run_XXXXXX", sizeof(m_RunDir));
    m_InRunDir = false;
}

// Returns the absolute path of rel in the run directory, in a buffer that the
// next call reuses.
static const char *M_InRunDir(const char *const rel)
{
    static char path[PATH_MAX + 64];
    snprintf(path, sizeof(path), "%s/%s", m_RunRoot, rel);
    return path;
}

static const char *M_Init(const char *const trx_dir)
{
    GamePath_SetPlatformDirs(M_BASE_DIR "/", nullptr);
    if (trx_dir == nullptr) {
        unsetenv("TRX_DIR");
    } else {
        setenv("TRX_DIR", trx_dir, 1);
    }
    GamePath_Init(&m_NoArgs);
    return GamePath_GetShipDir();
}

// Writes a file below mount through the game tree, and checks that it lands
// in dir on disk.
static void M_CheckWritesTo(const char *const mount, const char *const dir)
{
    char *const tree_path = String_Format("%s/probe.txt", mount);
    TRX_FILE *file = nullptr;
    CHECK(IGNORE(Vfs_OpenWritable(tree_path, FILE_OPEN_WRITE, &file)));
    File_Close(file);
    Memory_Free(tree_path);

    char *const disk_path = String_Format("%s/probe.txt", dir);
    CHECK(access(disk_path, F_OK) == 0);
    remove(disk_path);
    Memory_Free(disk_path);
}

// Puts a game in dir on disk, and checks that the game tree finds it below
// MOUNT_GAMES.
static void M_CheckGamesIn(const char *const dir)
{
    char *const disk_path = String_Format("%s/probe/probe.txt", dir);
    M_MakeParents(disk_path);
    FILE *const fp = fopen(disk_path, "wb");
    CHECK_NOT_NULL(fp);
    fclose(fp);
    GamePath_Init(&m_NoArgs);

    char *const found = Vfs_Locate(MOUNT_GAMES "/probe/probe.txt");
    CHECK_NOT_NULL(found);
    char real_found[PATH_MAX];
    char real_disk[PATH_MAX];
    CHECK_NOT_NULL(realpath(found, real_found));
    CHECK_NOT_NULL(realpath(disk_path, real_disk));
    CHECK_EQ_STR(real_found, real_disk);
    Memory_Free(found);
    Memory_Free(disk_path);
}

TEST(the_ship_root_is_the_executables_directory)
{
    CHECK_EQ_STR(M_Init(nullptr), M_BASE_DIR);
}

TEST(trx_dir_replaces_the_executables_directory)
{
    CHECK_EQ_STR(M_Init(M_SHIP_DIR), M_SHIP_DIR);
}

static void M_SetXdg(void)
{
    M_EnterRunDir();
    setenv("XDG_DATA_HOME", M_InRunDir("xdg/data"), 1);
    setenv("XDG_CONFIG_HOME", M_InRunDir("xdg/config"), 1);
    setenv("XDG_CACHE_HOME", M_InRunDir("xdg/cache"), 1);
    setenv("XDG_STATE_HOME", M_InRunDir("xdg/state"), 1);
}

static void M_ClearOverrides(void)
{
    unsetenv("TRX_CONFIG_DIR");
    unsetenv("TRX_CACHE_DIR");
    unsetenv("TRX_GAMES_DIR");
    unsetenv("TRX_SAVES_DIR");
    unsetenv("TRX_SCREENSHOTS_DIR");
    unsetenv("TRX_LOG_DIR");
}

// An install whose cfg/ cannot be written to is a package: the player files
// live in the XDG directories.
TEST(the_default_directories_are_the_xdg_ones_for_a_package)
{
    M_SetXdg();
    M_Init(M_PACKAGE_BIN);
    M_CheckWritesTo(MOUNT_CFG, "xdg/config/trx");
    M_CheckWritesTo(MOUNT_CACHE, "xdg/cache/trx");
    M_CheckWritesTo(MOUNT_SAVES, "xdg/data/trx/saves");
    M_CheckWritesTo(MOUNT_SCREENSHOTS, "xdg/data/trx/screenshots");
    CHECK_EQ_STR(GamePath_GetLogDir(), M_InRunDir("xdg/state/trx"));
    M_LeaveRunDir();
}

TEST(trx_dir_keeps_no_trailing_separator)
{
    CHECK_EQ_STR(M_Init(M_SHIP_DIR "/"), M_SHIP_DIR);
}

TEST(trx_dir_names_the_ship_root_of_a_package)
{
    M_SetXdg();
    CHECK_EQ_STR(M_Init(M_PACKAGE_BIN), M_PACKAGE_BIN);
    M_LeaveRunDir();
}

TEST(each_old_environment_variable_replaces_its_directory)
{
    M_SetXdg();
    setenv("TRX_CONFIG_DIR", M_InRunDir("over/cfg"), 1);
    setenv("TRX_CACHE_DIR", M_InRunDir("over/cache"), 1);
    setenv("TRX_GAMES_DIR", M_InRunDir("over/games"), 1);
    setenv("TRX_SAVES_DIR", M_InRunDir("over/saves"), 1);
    setenv("TRX_SCREENSHOTS_DIR", M_InRunDir("over/shots"), 1);
    setenv("TRX_LOG_DIR", M_InRunDir("over/log"), 1);
    M_Init(M_PACKAGE_BIN);
    M_CheckWritesTo(MOUNT_CFG, "over/cfg");
    M_CheckWritesTo(MOUNT_CACHE, "over/cache");
    M_CheckWritesTo(MOUNT_SAVES, "over/saves");
    M_CheckWritesTo(MOUNT_SCREENSHOTS, "over/shots");
    M_CheckGamesIn("over/games");
    CHECK_EQ_STR(GamePath_GetLogDir(), M_InRunDir("over/log"));
    M_ClearOverrides();
    M_LeaveRunDir();
}

TEST(a_directory_of_its_own_leaves_the_others_alone)
{
    M_SetXdg();
    setenv("TRX_SAVES_DIR", M_InRunDir("elsewhere/saves"), 1);
    M_Init(M_PACKAGE_BIN);
    M_CheckWritesTo(MOUNT_SAVES, "elsewhere/saves");
    M_CheckWritesTo(MOUNT_CACHE, "xdg/cache/trx");
    M_ClearOverrides();
    M_LeaveRunDir();
}

static void M_MakeInstall(const bool with_cfg, const bool writable)
{
    M_SetXdg();
    mkdir(M_INSTALL, 0755);
    if (with_cfg) {
        mkdir(M_INSTALL "/cfg", writable ? 0755 : 0555);
    }
    setenv("HOME", M_InRunDir("home/p"), 1);
    M_Init(M_INSTALL);
}

static void M_DropInstall(void)
{
    chmod(M_INSTALL "/cfg", 0755);
    GamePath_SetPlatformDirs(M_BASE_DIR, nullptr);
    M_LeaveRunDir();
}

TEST(a_base_directory_with_cfg_that_can_be_written_is_portable)
{
    M_MakeInstall(true, true);
    CHECK_EQ_STR(GamePath_GetShipDir(), M_INSTALL);
    M_CheckWritesTo(MOUNT_CFG, M_INSTALL "/cfg");
    M_CheckWritesTo(MOUNT_SAVES, M_INSTALL "/saves");
    M_CheckWritesTo(MOUNT_CACHE, M_INSTALL "/cache");
    M_CheckGamesIn(M_INSTALL "/games");
    CHECK_EQ_STR(GamePath_GetLogDir(), M_INSTALL);
    M_DropInstall();
}

TEST(a_base_directory_that_cannot_be_written_uses_the_xdg_directories)
{
    if (geteuid() == 0) {
        return;
    }
    M_MakeInstall(true, false);
    CHECK_EQ_STR(GamePath_GetShipDir(), M_INSTALL);
    M_CheckWritesTo(MOUNT_CFG, "xdg/config/trx");
    M_CheckWritesTo(MOUNT_SAVES, "xdg/data/trx/saves");
    M_CheckWritesTo(MOUNT_CACHE, "xdg/cache/trx");
    M_CheckGamesIn("xdg/data/trx/games");
    CHECK_EQ_STR(GamePath_GetLogDir(), M_InRunDir("xdg/state/trx"));
    M_DropInstall();
}

TEST(unset_xdg_variables_take_their_defaults_below_home)
{
    M_MakeInstall(false, true);
    unsetenv("XDG_DATA_HOME");
    unsetenv("XDG_CONFIG_HOME");
    unsetenv("XDG_CACHE_HOME");
    unsetenv("XDG_STATE_HOME");
    M_Init(M_INSTALL);
    M_CheckGamesIn("home/p/.local/share/trx/games");
    M_CheckWritesTo(MOUNT_CFG, "home/p/.config/trx");
    M_CheckWritesTo(MOUNT_CACHE, "home/p/.cache/trx");
    CHECK_EQ_STR(GamePath_GetLogDir(), M_InRunDir("home/p/.local/state/trx"));
    M_DropInstall();
}

TEST(a_relative_xdg_variable_takes_its_default)
{
    M_MakeInstall(false, true);
    setenv("XDG_DATA_HOME", "relative/data", 1);
    setenv("XDG_STATE_HOME", "", 1);
    M_Init(M_INSTALL);
    M_CheckGamesIn("home/p/.local/share/trx/games");
    CHECK_EQ_STR(GamePath_GetLogDir(), M_InRunDir("home/p/.local/state/trx"));
    M_CheckWritesTo(MOUNT_CFG, "xdg/config/trx");
    M_DropInstall();
}

TEST(a_per_user_folder_of_the_platform_holds_every_directory)
{
    M_MakeInstall(false, true);
    char pref_dir[PATH_MAX + 64];
    snprintf(pref_dir, sizeof(pref_dir), "%s/", M_InRunDir("pref/trx"));
    GamePath_SetPlatformDirs(M_BASE_DIR, pref_dir);
    GamePath_Init(&m_NoArgs);
    M_CheckWritesTo(MOUNT_CFG, "pref/trx/cfg");
    M_CheckWritesTo(MOUNT_SAVES, "pref/trx/saves");
    M_CheckWritesTo(MOUNT_CACHE, "pref/trx/cache");
    M_CheckGamesIn("pref/trx/games");
    CHECK_EQ_STR(GamePath_GetLogDir(), M_InRunDir("pref/trx"));
    M_DropInstall();
}

TEST(with_no_home_the_directories_stay_in_the_base_directory)
{
    M_MakeInstall(false, true);
    unsetenv("XDG_DATA_HOME");
    unsetenv("HOME");
    M_Init(M_INSTALL);
    M_CheckWritesTo(MOUNT_CFG, M_INSTALL "/cfg");
    M_CheckGamesIn(M_INSTALL "/games");
    M_DropInstall();
}

static void M_MakeRoots(const bool with_user_root)
{
    for (size_t i = 0; i < sizeof(m_RootDirs) / sizeof(m_RootDirs[0]); i++) {
        mkdir(m_RootDirs[i], 0755);
    }
    for (size_t i = 0; i < sizeof(m_RootFiles) / sizeof(m_RootFiles[0]); i++) {
        FILE *const fp = fopen(m_RootFiles[i], "wb");
        CHECK_NOT_NULL(fp);
        fclose(fp);
    }
    if (with_user_root) {
        setenv("TRX_GAMES_DIR", M_ROOTS_USER, 1);
    }
    M_Init(M_ROOTS "/ship");
}

static void M_DropRoots(void)
{
    unsetenv("TRX_GAMES_DIR");
    for (size_t i = sizeof(m_RootFiles) / sizeof(m_RootFiles[0]); i > 0; i--) {
        remove(m_RootFiles[i - 1]);
    }
    for (size_t i = sizeof(m_RootDirs) / sizeof(m_RootDirs[0]); i > 0; i--) {
        rmdir(m_RootDirs[i - 1]);
    }
}

static void M_CheckInGame(
    const char *const id, const char *const rel, const char *const expected)
{
    char *const tree = String_Format("games/%s/%s", id, rel);
    char *const found = Vfs_Locate(tree);
    Memory_Free(tree);
    CHECK_NOT_NULL(found);
    CHECK_EQ_STR(found, expected);
    Memory_Free(found);
}

static void M_FreeStrings(VECTOR *const strings)
{
    for (int32_t i = 0; i < strings->count; i++) {
        Memory_Free(*(char **)Vector_Get(strings, i));
    }
    Vector_Free(strings);
}

TEST(the_games_read_files_from_both_roots)
{
    M_MakeRoots(true);
    M_CheckInGame("tr1", "levels/gym.phd", M_ROOTS_USER "/tr1/levels/gym.phd");
    M_CheckInGame("tr2", "gameflow.json5", M_ROOTS_SHIP "/tr2/gameflow.json5");
    M_DropRoots();
}

TEST(a_file_of_the_user_root_wins_over_the_shipped_copy)
{
    M_MakeRoots(true);
    M_CheckInGame("tr1", "gameflow.json5", M_ROOTS_USER "/tr1/gameflow.json5");
    M_CheckInGame(
        "tr1", "scripts/new.lua", M_ROOTS_USER "/tr1/scripts/NEW.lua");
    M_DropRoots();
}

TEST(a_portable_install_reads_the_shipped_copy)
{
    M_MakeRoots(false);
    M_CheckInGame("tr1", "gameflow.json5", M_ROOTS_SHIP "/tr1/gameflow.json5");
    M_DropRoots();
}

TEST(the_games_of_every_root_are_listed_once)
{
    M_MakeRoots(true);
    VECTOR *const games = GamePath_ListGames();
    CHECK_EQ_INT(games->count, 4);
    M_FreeStrings(games);
    M_DropRoots();
}

static void M_InitTree(const int32_t game_count)
{
    M_EnterRunDir();
    for (size_t i = 0; i < sizeof(m_TreeFiles) / sizeof(m_TreeFiles[0]); i++) {
        M_MakeParents(m_TreeFiles[i]);
        FILE *const fp = fopen(m_TreeFiles[i], "wb");
        CHECK_NOT_NULL(fp);
        fclose(fp);
    }
    CHECK_NOT_NULL(realpath(M_TREE, m_TreeRoot));

    FakePaths_SetGames(m_TreeGames, game_count);
    static SHELL_ARGS args = {};
    args.startup.game = &m_TreeGames[0];
    setenv("TRX_DIR", m_TreeRoot, 1);
    GamePath_Init(&args);
}

static void M_DropTree(void)
{
    static const SHELL_ARGS args = {};
    FakePaths_SetGames(nullptr, 0);
    unsetenv("TRX_DIR");
    GamePath_Init(&args);
    M_LeaveRunDir();
}

// Returns the disk path of the file that the game tree finds for rel, under
// its own extension or one of extensions. The caller frees the result.
static char *M_LocateExt(
    const char *const rel, const char *const *const extensions)
{
    char *const found = Vfs_FindExt(rel, extensions);
    if (found == nullptr) {
        return nullptr;
    }
    char *const located = Vfs_Locate(found);
    Memory_Free(found);
    return located;
}

static void M_CheckPath(const char *const rel, const char *const expected)
{
    char *const resolved = Vfs_Locate(rel);
    if (expected == nullptr) {
        CHECK_NULL(resolved);
        return;
    }
    char full[PATH_MAX + 64];
    snprintf(full, sizeof(full), "%s/%s", m_TreeRoot, expected);
    CHECK_EQ_STR(resolved, full);
    Memory_Free(resolved);
}

static void M_CheckFmv(const char *const rel, const char *const expected)
{
    char *const located = M_LocateExt(rel, g_GamePathFmvExtensions);
    if (expected == nullptr) {
        CHECK_NULL(located);
        return;
    }
    char full[PATH_MAX + 64];
    snprintf(full, sizeof(full), "%s/%s", m_TreeRoot, expected);
    CHECK_EQ_STR(located, full);
    Memory_Free(located);
}

static void M_CheckGameChain(
    const char *const *const expected, const int32_t expected_count)
{
    int32_t count = 0;
    const char *const *const chain = GamePath_GetGameChain(&count);
    CHECK_EQ_INT(count, expected_count);
    for (int32_t i = 0; i < count && i < expected_count; i++) {
        CHECK_EQ_STR(chain[i], expected[i]);
    }
}

static void M_CheckImage(const char *const rel, const char *const expected)
{
    char full[PATH_MAX + 64];
    snprintf(full, sizeof(full), "%s/%s", m_TreeRoot, expected);
    char *const located = M_LocateExt(rel, g_GamePathImageExtensions);
    CHECK_EQ_STR(located, full);
    Memory_Free(located);
}

// A game sees its own images first, then those of the game it extends. The
// files beside the executable are not read.
TEST(an_image_comes_from_the_nearest_layer)
{
    M_InitTree(3);
    M_CheckImage("images/a.webp", "games/custom/Images/A.webp");
    M_CheckImage("images/b.webp", "games/base/images/b.webp");
    CHECK_NULL(M_LocateExt("d.webp", g_GamePathImageExtensions));
    M_DropTree();
}

TEST(a_bare_image_name_finds_no_file)
{
    M_InitTree(3);
    CHECK_NULL(M_LocateExt("a.webp", g_GamePathImageExtensions));
    M_DropTree();
}

TEST(an_image_is_found_under_another_extension)
{
    M_InitTree(3);
    M_CheckImage("images/e.png", "games/custom/Images/e.webp");
    CHECK_NULL(M_LocateExt("images/f.png", g_GamePathImageExtensions));
    M_DropTree();
}

TEST(an_image_path_ignores_dot_components)
{
    M_InitTree(3);
    M_CheckImage("./images/a.webp", "games/custom/Images/A.webp");
    M_DropTree();
}

TEST(an_absolute_image_path_is_not_read_from_disk)
{
    M_InitTree(3);
    char absolute[PATH_MAX + 64];
    snprintf(absolute, sizeof(absolute), "%s/d.webp", m_TreeRoot);
    CHECK_NULL(M_LocateExt(absolute, g_GamePathImageExtensions));
    M_DropTree();
}

TEST(an_image_is_not_read_from_the_legacy_data_directory)
{
    M_InitTree(2);
    CHECK_NULL(M_LocateExt("images/c.webp", g_GamePathImageExtensions));
    M_DropTree();
}

TEST(a_base_game_missing_from_the_game_list_still_provides_images)
{
    M_InitTree(1);
    M_CheckImage("images/a.webp", "games/custom/Images/A.webp");
    M_CheckImage("images/b.webp", "games/base/images/b.webp");
    M_DropTree();
}

// A file of the tree comes from the highest layer that has it: a game over
// the game it extends, over the cfg folder of the engine.
TEST(a_file_comes_from_the_highest_layer_that_has_it)
{
    M_InitTree(3);
    M_CheckPath("config_1.json5", "games/custom/config_1.json5");
    M_CheckPath("config_2.json5", "games/base/config_2.json5");
    M_CheckPath("cfg/config_2.json5", "games/base/cfg/config_2.json5");
    M_CheckPath("cfg/config_3.json5", "games/custom/cfg/config_3.json5");
    M_CheckPath("cfg/config_1.json5", "cfg/config_1.json5");
    M_CheckPath("config_4.json5", "games/grand/config_4.json5");
    M_CheckPath("config_5.json5", nullptr);
    M_DropTree();
}

TEST(a_command_line_level_appears_at_the_path_of_its_engine)
{
    M_InitTree(3);
    char level[PATH_MAX + 64];
    snprintf(level, sizeof(level), "%s/cfg/config_1.json5", m_TreeRoot);
    static SHELL_ARGS args = {};
    args.startup.game = &m_TreeGames[0];
    args.startup.engine_version = 3;
    args.startup.level_request.path = level;
    GamePath_Init(&args);
    M_CheckPath("levels/direct.tr2", "cfg/config_1.json5");
    CHECK(!Vfs_Exists("levels/direct.phd"));
    CHECK(!Vfs_Exists("levels/config_1.json5"));
    M_DropTree();
}

TEST(a_script_beside_a_command_line_level_appears_as_its_script)
{
    M_InitTree(3);
    char level[PATH_MAX + 64];
    snprintf(level, sizeof(level), "%s/direct/level_1.tr4", m_TreeRoot);
    static SHELL_ARGS args = {};
    args.startup.game = &m_TreeGames[0];
    args.startup.engine_version = 4;
    args.startup.level_request.path = level;
    GamePath_Init(&args);
    M_CheckPath("levels/direct.tr4", "direct/level_1.tr4");
    M_CheckPath("scripts/direct.lua", "direct/level_1.lua");
    M_DropTree();
}

TEST(a_command_line_level_without_a_script_has_none)
{
    M_InitTree(3);
    char level[PATH_MAX + 64];
    snprintf(level, sizeof(level), "%s/direct/level_2.tr4", m_TreeRoot);
    static SHELL_ARGS args = {};
    args.startup.game = &m_TreeGames[0];
    args.startup.engine_version = 4;
    args.startup.level_request.path = level;
    GamePath_Init(&args);
    M_CheckPath("levels/direct.tr4", "direct/level_2.tr4");
    CHECK(!Vfs_Exists("scripts/direct.lua"));
    M_DropTree();
}

TEST(a_portable_cfg_folder_is_writable_below_the_games)
{
    M_InitTree(3);
    CHECK(Vfs_IsWritable("cfg/x.json5"));
    M_CheckPath("cfg/config_3.json5", "games/custom/cfg/config_3.json5");
    M_DropTree();
}

TEST(an_injection_comes_from_the_games_only)
{
    M_InitTree(3);
    M_CheckPath(
        "injections/inject_1.bin", "games/custom/injections/inject_1.bin");
    M_CheckPath(
        "injections/inject_2.bin", "games/base/injections/inject_2.bin");
    M_CheckPath("injections/inject_3.bin", nullptr);
    M_CheckPath("inject_3.bin", nullptr);
    M_CheckPath("inject_4.bin", nullptr);
    M_DropTree();
}

TEST(a_game_script_comes_from_the_games_only)
{
    M_InitTree(3);
    M_CheckPath("scripts/script_1.lua", "games/custom/scripts/script_1.lua");
    M_CheckPath("scripts/script_2.lua", "games/base/scripts/script_2.lua");
    M_CheckPath("scripts/script_3.lua", nullptr);
    M_CheckPath("scripts/script_4.lua", nullptr);
    M_DropTree();
}

TEST(a_level_comes_from_the_games_only)
{
    M_InitTree(3);
    M_CheckPath("levels/level_1.phd", "games/custom/Levels/level_1.phd");
    M_CheckPath("levels/title.phd", "games/base/levels/title.phd");
    M_CheckPath("cuts/cut_1.phd", "games/base/cuts/cut_1.phd");
    M_CheckPath("level_2.phd", nullptr);
    M_CheckPath("level_1.phd", nullptr);
    M_CheckPath("levels/level_3.phd", nullptr);
    M_DropTree();
}

TEST(a_sound_file_comes_from_the_games_only)
{
    M_InitTree(3);
    M_CheckPath("sound_1.sfx", "games/custom/sound_1.sfx");
    M_CheckPath("sound_2.sfx", "games/base/sound_2.sfx");
    M_CheckPath("sound_3.sfx", nullptr);
    M_CheckPath("sound_4.sfx", nullptr);
    M_CheckPath("sound_5.sfx", nullptr);
    M_DropTree();
}

TEST(a_shader_comes_from_the_games_then_the_engine)
{
    M_InitTree(3);
    M_CheckPath(
        "cfg/shaders/shader_1.glsl", "games/custom/cfg/shaders/shader_1.glsl");
    M_CheckPath("cfg/shaders/shader_3.glsl", "cfg/shaders/shader_3.glsl");
    M_CheckPath("cfg/shaders/shader_4.glsl", "cfg/shaders/shader_4.glsl");
    M_CheckPath("shaders/shader_3.glsl", nullptr);
    M_CheckPath("cfg/shaders/shader_5.glsl", nullptr);
    M_DropTree();
}

TEST(a_config_directory_of_its_own_is_mounted_writable_over_cfg)
{
    M_InitTree(3);
    char config_dir[PATH_MAX + 64];
    snprintf(config_dir, sizeof(config_dir), "%s/shaders", m_TreeRoot);
    setenv("TRX_CONFIG_DIR", config_dir, 1);
    M_InitTree(3);
    M_CheckWritesTo(MOUNT_CFG, config_dir);
    M_CheckPath("cfg/shader_3.glsl", "shaders/shader_3.glsl");
    M_CheckPath("cfg/config_1.json5", "cfg/config_1.json5");
    M_CheckPath("cfg/config_2.json5", "games/base/cfg/config_2.json5");
    CHECK(Vfs_IsWritable("cfg/x.json5"));
    unsetenv("TRX_CONFIG_DIR");
    M_DropTree();
}

// A folder merges the files of every layer, and a file that several layers
// hold comes from the nearest one.
TEST(a_folder_lists_the_files_of_every_layer)
{
    M_InitTree(3);
    VECTOR *const entries = Vfs_List("cfg/presets");
    CHECK_NOT_NULL(entries);
    const char *const expected[] = { "a.json5", "b.json5", "c.json5" };
    CHECK_EQ_INT(entries->count, 3);
    for (int32_t i = 0; i < entries->count; i++) {
        const VFS_ENTRY *const entry = Vector_Get(entries, i);
        CHECK(String_Equivalent(entry->name, expected[i]));
    }
    Vfs_FreeListing(entries);
    M_DropTree();
}

TEST(a_missing_folder_lists_no_files)
{
    M_InitTree(3);
    CHECK_NULL(Vfs_List("cfg/missing"));
    M_DropTree();
}

TEST(an_fmv_comes_from_the_games_only)
{
    M_InitTree(3);
    M_CheckFmv("fmv/fmv_1.avi", "games/custom/fmv/fmv_1.avi");
    M_CheckFmv("fmv/fmv_2.avi", "games/base/fmv/fmv_2.mp4");
    M_CheckFmv("fmv_3.rpl", nullptr);
    M_CheckFmv("fmv/fmv_4.avi", nullptr);
    M_DropTree();
}

TEST(music_comes_from_the_games_only)
{
    M_InitTree(3);
    M_CheckPath("music/cdaudio.wad", "games/base/music/cdaudio.wad");
    M_CheckPath("audio/cdaudio.wad", "games/base/audio/cdaudio.wad");
    M_CheckPath("cdaudio.dat", nullptr);
    M_CheckPath("music/cdaudio.mp3", nullptr);
    M_DropTree();
}

TEST(the_music_directory_merges_the_games)
{
    M_InitTree(3);
    VECTOR *const entries = Vfs_List("music");
    CHECK_NOT_NULL(entries);
    CHECK_EQ_INT(entries->count, 4);
    const char *const names[] = {
        "cdaudio.wad",
        "track01.ogg",
        "track02.flac",
        "track03.ogg",
    };
    for (int32_t i = 0; i < 4; i++) {
        const VFS_ENTRY *const entry = Vector_Get(entries, i);
        CHECK_EQ_STR(entry->name, names[i]);
    }
    Vfs_FreeListing(entries);
    M_DropTree();
}

TEST(locate_tries_the_other_extensions)
{
    M_InitTree(3);
    static const char *const extensions[] = { ".ogg", ".flac", nullptr };
    char *located = M_LocateExt("music/TRACK01.flac", extensions);
    char full[PATH_MAX + 64];
    snprintf(
        full, sizeof(full), "%s/games/custom/Music/Track01.ogg", m_TreeRoot);
    CHECK_EQ_STR(located, full);
    Memory_FreePointer(&located);

    CHECK_NULL(M_LocateExt(full, extensions));

    CHECK_NULL(M_LocateExt("music/track04.ogg", extensions));
    M_DropTree();
}

// A layer of any game can replace a common module.
TEST(a_common_module_comes_from_the_highest_layer_that_has_it)
{
    M_InitTree(3);
    M_CheckPath("lua/common/x.lua", "games/custom/lua/common/x.lua");
    M_CheckPath("lua/common/y.lua", "lua/common/y.lua");
    M_CheckPath("lua/common/z.lua", nullptr);
    M_DropTree();
}

TEST(the_game_chain_runs_from_the_custom_game_to_the_game_it_extends)
{
    M_InitTree(3);
    M_CheckGameChain((const char *[]) { "custom", "base", "grand" }, 3);
    M_DropTree();
}

TEST(a_game_that_stands_alone_keeps_its_base_game_in_the_chain)
{
    M_InitTree(1);
    M_CheckGameChain((const char *[]) { "custom", "base" }, 2);
    M_DropTree();
}

TEST(a_startup_folder_merges_the_layers)
{
    M_InitTree(3);
    VECTOR *const entries = Vfs_List("lua/startup");
    CHECK_NOT_NULL(entries);
    const char *const names[] = { "a.lua", "b.lua", "c.lua", "tool" };
    CHECK_EQ_INT(entries->count, 4);
    for (int32_t i = 0; i < entries->count; i++) {
        const VFS_ENTRY *const entry = Vector_Get(entries, i);
        CHECK_EQ_STR(entry->name, names[i]);
        CHECK_EQ_INT(entry->is_dir ? 1 : 0, i == 3 ? 1 : 0);
    }
    Vfs_FreeListing(entries);

    char full[PATH_MAX + 64];
    snprintf(full, sizeof(full), "%s/games/base/lua/startup/a.lua", m_TreeRoot);
    char *const script = M_LocateExt("lua/startup/a.lua", nullptr);
    CHECK_EQ_STR(script, full);
    Memory_Free(script);
    snprintf(
        full, sizeof(full), "%s/games/base/lua/startup/tool/init.lua",
        m_TreeRoot);
    char *const entry_point = M_LocateExt("lua/startup/tool/init.lua", nullptr);
    CHECK_EQ_STR(entry_point, full);
    Memory_Free(entry_point);
    M_DropTree();
}

TEST(a_tree_path_names_the_file_without_the_disk)
{
    M_InitTree(3);
    CHECK(Vfs_Exists("levels/level_1.phd"));
    char *const image = Vfs_FindExt("images/a.png", g_GamePathImageExtensions);
    CHECK_EQ_STR(image, "images/a.webp");
    Memory_Free(image);
    CHECK(!Vfs_Exists("none.phd"));

    TRX_FILE *file = nullptr;
    CHECK(IGNORE(Vfs_Open("levels/level_1.phd", &file)));
    File_Close(file);
    CHECK(IGNORE(Vfs_OpenInMemory("levels/level_1.phd", &file)));
    CHECK_EQ_INT(File_Size(file), 0);
    File_Close(file);
    CHECK(!IS_OK(Vfs_Open("levels/none.phd", &file)));
    M_DropTree();
}

static void M_CheckFromMemory(
    const char *const *const extensions, const char *const rel,
    const char *const expected_tree, const char *const expected_data)
{
    char *const tree = Vfs_FindExt(rel, extensions);
    CHECK_NOT_NULL(tree);
    if (tree == nullptr) {
        return;
    }
    CHECK_EQ_STR(tree, expected_tree);
    CHECK_NULL(Vfs_Locate(rel));

    TRX_FILE *file = nullptr;
    CHECK(IGNORE(Vfs_OpenInMemory(tree, &file)));
    size_t size = 0;
    const char *const data = File_PeekBytes(file, &size);
    CHECK_EQ_INT(size, strlen(expected_data));
    CHECK(memcmp(data, expected_data, size) == 0);
    File_Close(file);
    Memory_Free(tree);
}

TEST(a_level_a_module_an_image_a_track_and_a_film_load_from_memory)
{
    static const VFS_MEMORY_FILE files[] = {
        { "levels/mem.phd", "level", 5 },
        { "lua/common/mem.lua", "return 1", 8 },
        { "images/mem.webp", "image", 5 },
        { "music/mem.ogg", "track", 5 },
        { "fmv/mem.avi", "film", 4 },
    };
    M_InitTree(3);
    Vfs_MountSource(
        Vfs_GetGameTree(), "", Vfs_CreateMemorySource(files, ARRAY_SIZE(files)),
        100);

    M_CheckFromMemory(nullptr, "levels/mem.phd", "levels/mem.phd", "level");
    M_CheckFromMemory(
        nullptr, "lua/common/mem.lua", "lua/common/mem.lua", "return 1");
    M_CheckFromMemory(
        g_GamePathImageExtensions, "images/mem.png", "images/mem.webp",
        "image");
    M_CheckFromMemory(nullptr, "music/mem.ogg", "music/mem.ogg", "track");
    M_CheckFromMemory(
        g_GamePathFmvExtensions, "fmv/mem.avi", "fmv/mem.avi", "film");
    M_DropTree();
}
