#include <harness/harness.h>

#include <trx/core/file.h>
#include <trx/core/filesystem.h>
#include <trx/core/memory.h>
#include <trx/core/vfs.h>

#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define M_ROOT "vfs_test_tree"
#define M_LOW M_ROOT "/low"
#define M_HIGH M_ROOT "/high"

static const char *const m_Dirs[] = {
    M_ROOT, M_LOW, M_LOW "/Images", M_HIGH, M_HIGH "/images", M_HIGH "/Mixed",
};

static const char *const m_Files[][2] = {
    { M_LOW "/Images/Title.webp", "low" },
    { M_LOW "/shared.txt", "low" },
    { M_LOW "/mixed", "low" },
    { M_HIGH "/images/title.webp", "high" },
};

static void M_MakeTree(void)
{
    for (size_t i = 0; i < sizeof(m_Dirs) / sizeof(m_Dirs[0]); i++) {
        CHECK(IGNORE(FS_CreateDirectory(m_Dirs[i])));
    }
    for (size_t i = 0; i < sizeof(m_Files) / sizeof(m_Files[0]); i++) {
        FILE *const fp = fopen(m_Files[i][0], "wb");
        CHECK_NOT_NULL(fp);
        fputs(m_Files[i][1], fp);
        fclose(fp);
    }
}

static void M_DropTree(void)
{
    for (size_t i = 0; i < sizeof(m_Files) / sizeof(m_Files[0]); i++) {
        remove(m_Files[i][0]);
    }
    for (size_t i = sizeof(m_Dirs) / sizeof(m_Dirs[0]); i > 0; i--) {
        rmdir(m_Dirs[i - 1]);
    }
}

static VFS *M_Mount(const int32_t low_priority, const int32_t high_priority)
{
    M_MakeTree();
    VFS *const vfs = Vfs_Create();
    CHECK(IGNORE(Vfs_MountDir(vfs, "", M_LOW, low_priority)));
    CHECK(IGNORE(Vfs_MountDir(vfs, "", M_HIGH, high_priority)));
    return vfs;
}

static void M_Unmount(VFS *const vfs)
{
    Vfs_Destroy(vfs);
    M_DropTree();
}

static void M_CheckContent(
    VFS *const vfs, const char *const path, const char *const expected)
{
    TRX_FILE *file = nullptr;
    CHECK(IGNORE(Vfs_Open(vfs, path, &file)));
    char buffer[16] = {};
    CHECK_EQ_INT((int32_t)File_Size(file), (int32_t)strlen(expected));
    File_ReadData(file, buffer, File_Size(file));
    CHECK_EQ_STR(buffer, expected);
    File_Close(file);
}

TEST(a_lookup_ignores_case_and_separator_flavour)
{
    VFS *const vfs = M_Mount(0, 1);
    CHECK(Vfs_Exists(vfs, "SHARED.TXT"));
    CHECK(Vfs_Exists(vfs, "Images\\Title.WEBP"));
    CHECK(Vfs_Exists(vfs, "//images//title.webp"));
    CHECK(Vfs_Exists(vfs, "./images/./title.webp"));
    M_Unmount(vfs);
}

TEST(the_higher_priority_source_wins)
{
    VFS *vfs = M_Mount(0, 1);
    M_CheckContent(vfs, "images/title.webp", "high");
    M_Unmount(vfs);

    vfs = M_Mount(1, 0);
    M_CheckContent(vfs, "images/title.webp", "low");
    M_Unmount(vfs);
}

TEST(the_later_mount_wins_at_equal_priority)
{
    VFS *const vfs = M_Mount(0, 0);
    M_CheckContent(vfs, "images/title.webp", "high");
    M_Unmount(vfs);
}

TEST(a_file_only_one_source_has_comes_from_that_source)
{
    VFS *const vfs = M_Mount(0, 1);
    M_CheckContent(vfs, "shared.txt", "low");
    M_Unmount(vfs);
}

TEST(a_mount_point_limits_what_a_source_covers)
{
    M_MakeTree();
    VFS *const vfs = Vfs_Create();
    CHECK(IGNORE(Vfs_MountDir(vfs, "Game", M_HIGH, 0)));
    CHECK(Vfs_Exists(vfs, "game/images/title.webp"));
    CHECK(!Vfs_Exists(vfs, "images/title.webp"));
    CHECK(!Vfs_Exists(vfs, "gamex/images/title.webp"));
    M_Unmount(vfs);
}

TEST(a_path_cannot_escape_its_mounts)
{
    VFS *const vfs = M_Mount(0, 1);
    CHECK(!Vfs_Exists(vfs, "images/../shared.txt"));
    CHECK(!Vfs_Exists(vfs, "C:/shared.txt"));
    M_Unmount(vfs);
}

TEST(a_directory_is_not_a_file)
{
    VFS *const vfs = M_Mount(0, 1);
    CHECK(!Vfs_Exists(vfs, "images"));
    CHECK(!Vfs_Exists(vfs, ""));
    M_Unmount(vfs);
}

TEST(locate_returns_the_disk_spelling)
{
    M_MakeTree();
    VFS *const vfs = Vfs_Create();
    CHECK(IGNORE(Vfs_MountDir(vfs, "", M_LOW, 0)));
    char *located = Vfs_Locate(vfs, "images/title.webp");
    CHECK_EQ_STR(located, M_LOW "/Images/Title.webp");
    Memory_FreePointer(&located);
    CHECK_NULL(Vfs_Locate(vfs, "images/missing.webp"));
    M_Unmount(vfs);
}

TEST(opening_a_missing_file_fails)
{
    VFS *const vfs = M_Mount(0, 1);
    TRX_FILE *file = nullptr;
    CHECK(!IGNORE(Vfs_Open(vfs, "images/missing.webp", &file)));
    CHECK_NULL(file);
    M_Unmount(vfs);
}

TEST(mounting_a_missing_directory_fails)
{
    VFS *const vfs = Vfs_Create();
    CHECK(!IGNORE(Vfs_MountDir(vfs, "", M_ROOT "/missing", 0)));
    Vfs_Destroy(vfs);
}

static void M_CheckEntry(
    const VECTOR *const entries, const int32_t index, const char *const name,
    const bool is_dir)
{
    const VFS_ENTRY *const entry = Vector_Get(entries, index);
    CHECK_EQ_STR(entry->name, name);
    CHECK(entry->is_dir == is_dir);
}

TEST(a_listing_merges_the_sources_by_name)
{
    VFS *const vfs = M_Mount(0, 1);
    VECTOR *const entries = Vfs_List(vfs, "");
    CHECK_NOT_NULL(entries);
    CHECK_EQ_INT(entries->count, 3);
    M_CheckEntry(entries, 0, "images", true);
    M_CheckEntry(entries, 1, "mixed", true);
    M_CheckEntry(entries, 2, "shared.txt", false);
    Vfs_FreeListing(entries);
    M_Unmount(vfs);
}

TEST(a_listing_takes_the_kind_from_the_higher_priority_source)
{
    VFS *const vfs = M_Mount(1, 0);
    VECTOR *const entries = Vfs_List(vfs, "");
    CHECK_NOT_NULL(entries);
    M_CheckEntry(entries, 1, "mixed", false);
    Vfs_FreeListing(entries);
    M_Unmount(vfs);
}

TEST(a_listing_ignores_case_and_separator_flavour)
{
    VFS *const vfs = M_Mount(0, 1);
    VECTOR *const entries = Vfs_List(vfs, "\\IMAGES\\");
    CHECK_NOT_NULL(entries);
    CHECK_EQ_INT(entries->count, 1);
    M_CheckEntry(entries, 0, "title.webp", false);
    Vfs_FreeListing(entries);
    M_Unmount(vfs);
}

TEST(a_listing_shows_mount_points_as_directories)
{
    M_MakeTree();
    VFS *const vfs = Vfs_Create();
    CHECK(IGNORE(Vfs_MountDir(vfs, "game/high", M_HIGH, 0)));
    CHECK(IGNORE(Vfs_MountDir(vfs, "game/low", M_LOW, 0)));

    VECTOR *entries = Vfs_List(vfs, "");
    CHECK_NOT_NULL(entries);
    CHECK_EQ_INT(entries->count, 1);
    M_CheckEntry(entries, 0, "game", true);
    Vfs_FreeListing(entries);

    entries = Vfs_List(vfs, "game");
    CHECK_NOT_NULL(entries);
    CHECK_EQ_INT(entries->count, 2);
    M_CheckEntry(entries, 0, "high", true);
    M_CheckEntry(entries, 1, "low", true);
    Vfs_FreeListing(entries);

    entries = Vfs_List(vfs, "game/low");
    CHECK_NOT_NULL(entries);
    CHECK_EQ_INT(entries->count, 3);
    Vfs_FreeListing(entries);
    M_Unmount(vfs);
}

TEST(listing_a_missing_directory_or_a_file_fails)
{
    VFS *const vfs = M_Mount(0, 1);
    CHECK_NULL(Vfs_List(vfs, "missing"));
    CHECK_NULL(Vfs_List(vfs, "shared.txt"));
    CHECK_NULL(Vfs_List(vfs, "images/../images"));
    M_Unmount(vfs);
}
