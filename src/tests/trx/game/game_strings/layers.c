#include <harness/harness.h>
#include <harness/stubs_paths.h>

#include <trx/core/memory.h>
#include <trx/core/vector.h>
#include <trx/game/game_strings/layers.h>
#include <trx/game/paths.h>
#include <trx/game/shell/args.h>

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define M_TREE "strings_layers_tree"

static const char *const m_Dirs[] = {
    M_TREE,
    M_TREE "/cfg",
    M_TREE "/games",
    M_TREE "/games/grand",
    M_TREE "/games/base",
    M_TREE "/games/custom",
};

static const char *const m_Files[] = {
    M_TREE "/cfg/base_strings.json5",
    M_TREE "/cfg/base_strings-de.json5",
    M_TREE "/games/grand/strings.json5",
    M_TREE "/games/grand/strings-de.json5",
    M_TREE "/games/base/strings.json5",
    M_TREE "/games/custom/strings.json5",
    M_TREE "/games/custom/strings-it.json5",
    M_TREE "/games/custom/strings.txt",
};

static const SHELL_GAME m_Games[] = {
    { .name = "custom", .base_game = "base" },
    { .name = "base", .base_game = "grand" },
    { .name = "grand" },
};

static char m_Root[PATH_MAX];

static void M_Init(void)
{
    for (size_t i = 0; i < sizeof(m_Dirs) / sizeof(m_Dirs[0]); i++) {
        mkdir(m_Dirs[i], 0755);
    }
    for (size_t i = 0; i < sizeof(m_Files) / sizeof(m_Files[0]); i++) {
        FILE *const fp = fopen(m_Files[i], "wb");
        CHECK_NOT_NULL(fp);
        fclose(fp);
    }
    CHECK_NOT_NULL(realpath(M_TREE, m_Root));
    FakePaths_SetGames(m_Games, 3);
    static SHELL_ARGS args = {};
    args.startup.game = &m_Games[0];
    setenv("TRX_DIR", m_Root, 1);
    GamePath_Init(&args);
}

static void M_Drop(void)
{
    static const SHELL_ARGS args = {};
    FakePaths_SetGames(nullptr, 0);
    unsetenv("TRX_DIR");
    GamePath_Init(&args);
    for (size_t i = 0; i < sizeof(m_Files) / sizeof(m_Files[0]); i++) {
        remove(m_Files[i]);
    }
    for (size_t i = sizeof(m_Dirs) / sizeof(m_Dirs[0]); i > 0; i--) {
        rmdir(m_Dirs[i - 1]);
    }
}

// Checks the files of one language, in the order given, against the paths
// below the tree root.
static void M_CheckLanguage(
    const VECTOR *const files, const char *const lang,
    const char *const *const expected, const int32_t count)
{
    int32_t found = 0;
    for (int32_t i = 0; i < files->count; i++) {
        const GAME_STRING_LAYER_FILE *const file = Vector_Get(files, i);
        if (strcmp(file->lang, lang) != 0) {
            continue;
        }
        CHECK(found < count);
        char full[PATH_MAX + 64];
        snprintf(full, sizeof(full), "%s/%s", m_Root, expected[found]);
        CHECK_EQ_STR(file->path, full);
        found++;
    }
    CHECK_EQ_INT(found, count);
}

TEST(a_chain_of_three_games_gives_three_files_lowest_first)
{
    M_Init();
    VECTOR *const files = GameStringLayers_Find("strings.json5", nullptr);
    static const char *const english[] = {
        "games/grand/strings.json5",
        "games/base/strings.json5",
        "games/custom/strings.json5",
    };
    M_CheckLanguage(files, "en", english, 3);
    GameStringLayers_Free(files);
    M_Drop();
}

TEST(a_language_in_one_layer_only_gives_that_file)
{
    M_Init();
    VECTOR *const files = GameStringLayers_Find("strings.json5", nullptr);
    static const char *const italian[] = { "games/custom/strings-it.json5" };
    M_CheckLanguage(files, "it", italian, 1);
    GameStringLayers_Free(files);
    M_Drop();
}

TEST(a_language_in_two_layers_stacks_them)
{
    M_Init();
    VECTOR *const base =
        GameStringLayers_Find("cfg/base_strings.json5", nullptr);
    static const char *const english[] = { "cfg/base_strings.json5" };
    static const char *const german[] = { "cfg/base_strings-de.json5" };
    M_CheckLanguage(base, "en", english, 1);
    M_CheckLanguage(base, "de", german, 1);
    GameStringLayers_Free(base);

    VECTOR *const games = GameStringLayers_Find("strings.json5", nullptr);
    static const char *const game_german[] = { "games/grand/strings-de.json5" };
    M_CheckLanguage(games, "de", game_german, 1);
    GameStringLayers_Free(games);
    M_Drop();
}

TEST(only_the_copies_in_the_game_folder_are_in_it)
{
    M_Init();
    VECTOR *const files =
        GameStringLayers_Find("strings.json5", "games/custom");
    int32_t english = 0;
    for (int32_t i = 0; i < files->count; i++) {
        const GAME_STRING_LAYER_FILE *const file = Vector_Get(files, i);
        if (strcmp(file->lang, "en") != 0) {
            continue;
        }
        if (english == 2) {
            CHECK(file->in_game_dir);
        } else {
            CHECK(!file->in_game_dir);
        }
        english++;
    }
    CHECK_EQ_INT(english, 3);
    GameStringLayers_Free(files);
    M_Drop();
}
