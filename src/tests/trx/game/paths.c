#include <harness/harness.h>
#include <harness/stubs_paths.h>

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
};

static const char *const m_TreeFiles[] = {
    M_TREE "/data/images/a.webp",       M_TREE "/data/images/b.webp",
    M_TREE "/data/images/c.webp",       M_TREE "/games/base/images/a.webp",
    M_TREE "/games/base/images/b.webp", M_TREE "/games/mod/Images/A.webp",
    M_TREE "/games/mod/Images/e.webp",  M_TREE "/d.webp",
};

static const SHELL_MOD m_TreeMods[] = {
    { .name = "mod", .base_mod = "base" },
    { .name = "base" },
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
    M_InitTree(2);
    M_CheckImage("a.webp", "games/mod/Images/A.webp");
    M_CheckImage("b.webp", "games/base/images/b.webp");
    M_CheckImage("d.webp", "d.webp");
    M_DropTree();
}

TEST(an_image_is_found_under_another_extension)
{
    M_InitTree(2);
    M_CheckImage("e.png", "games/mod/Images/e.webp");
    CHECK_NULL(GamePath_PeekResolve(GAME_DYNAMIC_PATH_IMAGE_FILE, "f.png"));
    M_DropTree();
}

TEST(an_image_path_ignores_dot_components)
{
    M_InitTree(2);
    M_CheckImage("./a.webp", "games/mod/Images/A.webp");
    M_DropTree();
}

TEST(an_image_path_that_expands_to_a_disk_path_is_read_from_disk)
{
    M_InitTree(2);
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
