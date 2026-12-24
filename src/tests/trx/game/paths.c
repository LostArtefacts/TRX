#include <harness/harness.h>
#include <harness/stubs_paths.h>

#include <trx/core/memory.h>
#include <trx/core/vector.h>
#include <trx/game/paths.h>
#include <trx/game/shell/args.h>

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

// The shipped tree, which holds a games/ directory the way an install does.
#define M_SHIP_DIR TEST_SHIP_DIR
#define M_TREE "paths_layer_tree"

static const char *const m_TreeDirs[] = {
    M_TREE,
    M_TREE "/data",
    M_TREE "/data/images",
    M_TREE "/games",
    M_TREE "/games/base",
    M_TREE "/games/base/images",
    M_TREE "/games/mod",
    M_TREE "/games/mod/Images",
    M_TREE "/cfg",
    M_TREE "/cfg/shaders",
    M_TREE "/data/injections",
    M_TREE "/data/scripts",
    M_TREE "/data/shaders",
    M_TREE "/games/base/injections",
    M_TREE "/games/base/scripts",
    M_TREE "/games/base/shaders",
    M_TREE "/games/grand",
    M_TREE "/games/mod/injections",
    M_TREE "/games/mod/scripts",
    M_TREE "/games/mod/shaders",
    M_TREE "/shaders",
    M_TREE "/cfg/presets",
    M_TREE "/games/base/Presets",
    M_TREE "/games/mod/presets",
};

static const char *const m_TreeFiles[] = {
    M_TREE "/data/images/a.webp",
    M_TREE "/data/images/b.webp",
    M_TREE "/data/images/c.webp",
    M_TREE "/games/base/images/a.webp",
    M_TREE "/games/base/images/b.webp",
    M_TREE "/games/mod/Images/A.webp",
    M_TREE "/games/mod/Images/e.webp",
    M_TREE "/d.webp",
    // clang-format off
    M_TREE "/games/mod/config_1.json5",
    M_TREE "/games/base/config_1.json5",
    M_TREE "/cfg/config_1.json5",
    M_TREE "/games/base/config_2.json5",
    M_TREE "/cfg/config_2.json5",
    M_TREE "/cfg/config_3.json5",
    M_TREE "/games/grand/config_4.json5",
    M_TREE "/data/config_5.json5",
    M_TREE "/config_5.json5",

    M_TREE "/games/mod/injections/inject_1.bin",
    M_TREE "/games/base/injections/inject_1.bin",
    M_TREE "/data/injections/inject_1.bin",
    M_TREE "/inject_1.bin",
    M_TREE "/games/base/injections/inject_2.bin",
    M_TREE "/data/injections/inject_2.bin",
    M_TREE "/data/injections/inject_3.bin",
    M_TREE "/inject_3.bin",
    M_TREE "/inject_4.bin",
    M_TREE "/cfg/inject_5.bin",

    M_TREE "/games/mod/scripts/script_1.lua",
    M_TREE "/games/base/scripts/script_1.lua",
    M_TREE "/data/scripts/script_1.lua",
    M_TREE "/games/base/scripts/script_2.lua",
    M_TREE "/data/scripts/script_2.lua",
    M_TREE "/data/scripts/script_3.lua",
    M_TREE "/script_4.lua",

    M_TREE "/games/mod/sound_1.sfx",
    M_TREE "/games/base/sound_1.sfx",
    M_TREE "/data/sound_1.sfx",
    M_TREE "/sound_1.sfx",
    M_TREE "/games/base/sound_2.sfx",
    M_TREE "/data/sound_2.sfx",
    M_TREE "/data/sound_3.sfx",
    M_TREE "/sound_3.sfx",
    M_TREE "/sound_4.sfx",
    M_TREE "/cfg/sound_5.sfx",

    M_TREE "/games/mod/shaders/shader_1.glsl",
    M_TREE "/games/base/shaders/shader_1.glsl",
    M_TREE "/shaders/shader_1.glsl",
    M_TREE "/cfg/shaders/shader_1.glsl",
    M_TREE "/games/base/shaders/shader_2.glsl",
    M_TREE "/shaders/shader_2.glsl",
    M_TREE "/shaders/shader_3.glsl",
    M_TREE "/cfg/shaders/shader_3.glsl",
    M_TREE "/cfg/shaders/shader_4.glsl",
    M_TREE "/data/shaders/shader_5.glsl",

    M_TREE "/games/mod/presets/a.json5",
    M_TREE "/games/base/Presets/A.json5",
    M_TREE "/games/base/Presets/b.json5",
    M_TREE "/cfg/presets/b.json5",
    M_TREE "/cfg/presets/c.json5",
    // clang-format on
};

static const SHELL_MOD m_TreeMods[] = {
    { .name = "mod", .base_mod = "base" },
    { .name = "base", .base_mod = "grand" },
    { .name = "grand" },
};

static char m_TreeRoot[PATH_MAX];

static const char *M_Init(const char *const trx_dir)
{
    static const SHELL_ARGS args = {};
    if (trx_dir == nullptr) {
        unsetenv("TRX_DIR");
    } else {
        setenv("TRX_DIR", trx_dir, 1);
    }
    GamePath_Init(&args);
    return GamePath_Get(GAME_PATH_TRX_DIR);
}

TEST(the_install_root_is_the_executables_directory)
{
    CHECK_EQ_STR(M_Init(nullptr), FAKE_BASE_PATH);
}

TEST(trx_dir_replaces_the_executables_directory)
{
    CHECK_EQ_STR(M_Init(M_SHIP_DIR), M_SHIP_DIR);
}

// What a package needs: one variable moves the whole tree, and the directories
// that default below it follow it there rather than staying by the executable.
TEST(the_default_directories_follow_trx_dir)
{
    M_Init(M_SHIP_DIR);
    CHECK_EQ_STR(GamePath_Get(GAME_PATH_GAMES_DIR), M_SHIP_DIR "/games");
    CHECK_EQ_STR(GamePath_Get(GAME_PATH_CONFIG_DIR), M_SHIP_DIR "/cfg");
    CHECK_EQ_STR(GamePath_Get(GAME_PATH_CACHE_DIR), M_SHIP_DIR "/cache");
    CHECK_EQ_STR(GamePath_Get(GAME_PATH_SAVES_DIR), M_SHIP_DIR "/saves");
    CHECK_EQ_STR(
        GamePath_Get(GAME_PATH_SCREENSHOTS_DIR), M_SHIP_DIR "/screenshots");
}

TEST(trx_dir_keeps_no_trailing_separator)
{
    CHECK_EQ_STR(M_Init(M_SHIP_DIR "/"), M_SHIP_DIR);
    CHECK_EQ_STR(GamePath_Get(GAME_PATH_GAMES_DIR), M_SHIP_DIR "/games");
}

TEST(an_empty_trx_dir_leaves_the_executables_directory)
{
    CHECK_EQ_STR(M_Init(""), FAKE_BASE_PATH);
}

TEST(a_directory_of_its_own_wins_over_trx_dir)
{
    setenv("TRX_SAVES_DIR", "/elsewhere/saves", 1);
    M_Init(M_SHIP_DIR);
    CHECK_EQ_STR(GamePath_Get(GAME_PATH_SAVES_DIR), "/elsewhere/saves");
    CHECK_EQ_STR(GamePath_Get(GAME_PATH_CACHE_DIR), M_SHIP_DIR "/cache");
    unsetenv("TRX_SAVES_DIR");
}

// A games directory that is not there leaves the games where the configuration
// is, which is the layout TRX shipped before games/ existed.
TEST(a_missing_games_directory_falls_back_to_the_config_directory)
{
    M_Init(M_SHIP_DIR "/cfg");
    CHECK_EQ_STR(GamePath_Get(GAME_PATH_GAMES_DIR), M_SHIP_DIR "/cfg/cfg");
}

static void M_InitTree(const int32_t mod_count)
{
    for (size_t i = 0; i < sizeof(m_TreeDirs) / sizeof(m_TreeDirs[0]); i++) {
        mkdir(m_TreeDirs[i], 0755);
    }
    for (size_t i = 0; i < sizeof(m_TreeFiles) / sizeof(m_TreeFiles[0]); i++) {
        FILE *const fp = fopen(m_TreeFiles[i], "wb");
        CHECK_NOT_NULL(fp);
        fclose(fp);
    }
    CHECK_NOT_NULL(realpath(M_TREE, m_TreeRoot));

    FakePaths_SetMods(m_TreeMods, mod_count);
    static SHELL_ARGS args = {};
    args.startup.mod = &m_TreeMods[0];
    setenv("TRX_DIR", m_TreeRoot, 1);
    GamePath_Init(&args);
}

static void M_DropTree(void)
{
    static const SHELL_ARGS args = {};
    FakePaths_SetMods(nullptr, 0);
    unsetenv("TRX_DIR");
    GamePath_Init(&args);

    for (size_t i = 0; i < sizeof(m_TreeFiles) / sizeof(m_TreeFiles[0]); i++) {
        remove(m_TreeFiles[i]);
    }
    for (size_t i = sizeof(m_TreeDirs) / sizeof(m_TreeDirs[0]); i > 0; i--) {
        rmdir(m_TreeDirs[i - 1]);
    }
}

static void M_CheckPath(
    const GAME_DYNAMIC_PATH path, const char *const rel,
    const char *const expected)
{
    const char *const resolved = GamePath_PeekResolve(path, rel);
    if (expected == nullptr) {
        CHECK_NULL(resolved);
        return;
    }
    char full[PATH_MAX + 64];
    snprintf(full, sizeof(full), "%s/%s", m_TreeRoot, expected);
    CHECK_EQ_STR(resolved, full);
}

static void M_CheckImage(const char *const rel, const char *const expected)
{
    char full[PATH_MAX + 64];
    snprintf(full, sizeof(full), "%s/%s", m_TreeRoot, expected);
    CHECK_EQ_STR(GamePath_PeekResolve(GAME_DYNAMIC_PATH_IMAGE_FILE, rel), full);
}

// A game sees its own images first, then those of the game it extends, and
// last the files beside the executable.
TEST(an_image_comes_from_the_nearest_layer)
{
    M_InitTree(3);
    M_CheckImage("a.webp", "games/mod/Images/A.webp");
    M_CheckImage("b.webp", "games/base/images/b.webp");
    M_CheckImage("d.webp", "d.webp");
    M_DropTree();
}

TEST(an_image_is_found_under_another_extension)
{
    M_InitTree(3);
    M_CheckImage("e.png", "games/mod/Images/e.webp");
    CHECK_NULL(GamePath_PeekResolve(GAME_DYNAMIC_PATH_IMAGE_FILE, "f.png"));
    M_DropTree();
}

TEST(an_image_path_ignores_dot_components)
{
    M_InitTree(3);
    M_CheckImage("./a.webp", "games/mod/Images/A.webp");
    M_DropTree();
}

TEST(an_image_path_that_expands_to_a_disk_path_is_read_from_disk)
{
    M_InitTree(3);
    M_CheckImage("%trx_dir%/d.webp", "d.webp");
    M_CheckImage(
        "%trx_dir%/games/base/images/a.webp", "games/base/images/a.webp");
    M_DropTree();
}

TEST(an_image_is_not_read_from_the_legacy_data_directory)
{
    M_InitTree(2);
    CHECK_NULL(GamePath_PeekResolve(GAME_DYNAMIC_PATH_IMAGE_FILE, "c.webp"));
    M_DropTree();
}

TEST(a_base_game_missing_from_the_mod_list_still_provides_images)
{
    M_InitTree(1);
    M_CheckImage("a.webp", "games/mod/Images/A.webp");
    M_CheckImage("b.webp", "games/base/images/b.webp");
    M_DropTree();
}

// Each kind of file reads the layers that its old patterns named, in the same
// order: the games of the mod chain, then the TRX directory or the
// configuration directory, and no other. The data directory of the TRX
// directory is never read.
TEST(a_config_file_comes_from_the_games_then_the_config_directory)
{
    M_InitTree(3);
    for (int32_t i = 0; i < 2; i++) {
        const GAME_DYNAMIC_PATH path = i == 0 ? GAME_DYNAMIC_PATH_COMMON_CONFIG
                                              : GAME_DYNAMIC_PATH_CATALOG;
        M_CheckPath(path, "config_1.json5", "games/mod/config_1.json5");
        M_CheckPath(path, "config_2.json5", "games/base/config_2.json5");
        M_CheckPath(path, "config_3.json5", "cfg/config_3.json5");
        M_CheckPath(path, "config_4.json5", "games/grand/config_4.json5");
        M_CheckPath(path, "config_5.json5", nullptr);
    }
    M_DropTree();
}

TEST(an_injection_comes_from_the_games_then_the_trx_directory)
{
    M_InitTree(3);
    const GAME_DYNAMIC_PATH path = GAME_DYNAMIC_PATH_INJECTION_FILE;
    M_CheckPath(path, "inject_1.bin", "games/mod/injections/inject_1.bin");
    M_CheckPath(path, "inject_2.bin", "games/base/injections/inject_2.bin");
    M_CheckPath(path, "inject_3.bin", "inject_3.bin");
    M_CheckPath(path, "inject_4.bin", "inject_4.bin");
    M_CheckPath(path, "inject_5.bin", nullptr);
    M_DropTree();
}

TEST(a_game_script_comes_from_the_games_only)
{
    M_InitTree(3);
    const GAME_DYNAMIC_PATH path = GAME_DYNAMIC_PATH_GAME_SCRIPT_FILE;
    M_CheckPath(path, "script_1.lua", "games/mod/scripts/script_1.lua");
    M_CheckPath(path, "script_2.lua", "games/base/scripts/script_2.lua");
    M_CheckPath(path, "script_3.lua", nullptr);
    M_CheckPath(path, "script_4.lua", nullptr);
    M_DropTree();
}

TEST(a_sound_file_comes_from_the_games_then_the_trx_directory)
{
    M_InitTree(3);
    const GAME_DYNAMIC_PATH path = GAME_DYNAMIC_PATH_SFX_FILE;
    M_CheckPath(path, "sound_1.sfx", "games/mod/sound_1.sfx");
    M_CheckPath(path, "sound_2.sfx", "games/base/sound_2.sfx");
    M_CheckPath(path, "sound_3.sfx", "sound_3.sfx");
    M_CheckPath(path, "sound_4.sfx", "sound_4.sfx");
    M_CheckPath(path, "sound_5.sfx", nullptr);
    M_DropTree();
}

TEST(a_shader_comes_from_the_games_then_the_trx_then_the_config_directory)
{
    M_InitTree(3);
    const GAME_DYNAMIC_PATH path = GAME_DYNAMIC_PATH_SHADER_FILE;
    M_CheckPath(path, "shader_1.glsl", "games/mod/shaders/shader_1.glsl");
    M_CheckPath(path, "shader_2.glsl", "games/base/shaders/shader_2.glsl");
    M_CheckPath(path, "shader_3.glsl", "shaders/shader_3.glsl");
    M_CheckPath(path, "shader_4.glsl", "cfg/shaders/shader_4.glsl");
    M_CheckPath(path, "shader_5.glsl", nullptr);
    M_DropTree();
}

TEST(a_config_directory_of_its_own_is_mounted)
{
    M_InitTree(3);
    char config_dir[PATH_MAX + 64];
    snprintf(config_dir, sizeof(config_dir), "%s/shaders", m_TreeRoot);
    setenv("TRX_CONFIG_DIR", config_dir, 1);
    M_InitTree(3);
    CHECK_EQ_STR(GamePath_Get(GAME_PATH_CONFIG_DIR), config_dir);
    M_CheckPath(
        GAME_DYNAMIC_PATH_COMMON_CONFIG, "shader_3.glsl",
        "shaders/shader_3.glsl");
    M_CheckPath(GAME_DYNAMIC_PATH_COMMON_CONFIG, "config_3.json5", nullptr);
    unsetenv("TRX_CONFIG_DIR");
    M_DropTree();
}

// A folder merges the files of every layer, and a file that several layers
// hold comes from the nearest one.
TEST(a_folder_lists_the_files_of_every_layer)
{
    M_InitTree(3);
    VECTOR *const files =
        GamePath_ResolveAll(GAME_DYNAMIC_PATH_COMMON_CONFIG, "presets");
    CHECK_NOT_NULL(files);
    const char *const expected[] = {
        "games/mod/presets/a.json5",
        "games/base/Presets/b.json5",
        "cfg/presets/c.json5",
    };
    CHECK_EQ_INT(files->count, 3);
    for (int32_t i = 0; i < files->count; i++) {
        char full[PATH_MAX + 64];
        snprintf(full, sizeof(full), "%s/%s", m_TreeRoot, expected[i]);
        char *const file = *(char **)Vector_Get(files, i);
        CHECK_EQ_STR(file, full);
        Memory_Free(file);
    }
    Vector_Free(files);
    M_DropTree();
}

TEST(a_missing_folder_lists_no_files)
{
    M_InitTree(3);
    VECTOR *const files =
        GamePath_ResolveAll(GAME_DYNAMIC_PATH_COMMON_CONFIG, "missing");
    CHECK_NOT_NULL(files);
    CHECK_EQ_INT(files->count, 0);
    Vector_Free(files);
    M_DropTree();
}

TEST(a_kind_outside_the_vfs_lists_nothing)
{
    M_InitTree(3);
    CHECK_NULL(GamePath_ResolveAll(GAME_DYNAMIC_PATH_LEVEL_FILE, "levels"));
    M_DropTree();
}
