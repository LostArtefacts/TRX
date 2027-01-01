#include <harness/harness.h>

#include <trx/core/file.h>
#include <trx/core/filesystem.h>
#include <trx/core/memory.h>
#include <trx/core/vector.h>
#include <trx/core/vfs.h>
#include <trx/core/vfs/memory.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define M_ROOT "vfs_test_tree"
#define M_LOW M_ROOT "/low"
#define M_HIGH M_ROOT "/high"
#define M_WRITABLE M_ROOT "/writable"

static const VFS_MEMORY_FILE m_MemoryFiles[] = {
    { "levels/gym.phd", "level", 5 },
    { "lua/common/x.lua", "return 1", 8 },
    { "images/title.webp", "image", 5 },
};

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
    CHECK(IGNORE(Vfs_OpenFrom(vfs, path, &file)));
    char buffer[16] = {};
    CHECK_EQ_INT((int32_t)File_Size(file), (int32_t)strlen(expected));
    File_ReadData(file, buffer, File_Size(file));
    CHECK_EQ_STR(buffer, expected);
    File_Close(file);
}

TEST(a_lookup_ignores_case_and_separator_flavour)
{
    VFS *const vfs = M_Mount(0, 1);
    CHECK(Vfs_ExistsFrom(vfs, "SHARED.TXT"));
    CHECK(Vfs_ExistsFrom(vfs, "Images\\Title.WEBP"));
    CHECK(Vfs_ExistsFrom(vfs, "//images//title.webp"));
    CHECK(Vfs_ExistsFrom(vfs, "./images/./title.webp"));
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
    CHECK(Vfs_ExistsFrom(vfs, "game/images/title.webp"));
    CHECK(!Vfs_ExistsFrom(vfs, "images/title.webp"));
    CHECK(!Vfs_ExistsFrom(vfs, "gamex/images/title.webp"));
    M_Unmount(vfs);
}

TEST(a_path_cannot_escape_its_mounts)
{
    VFS *const vfs = M_Mount(0, 1);
    CHECK(!Vfs_ExistsFrom(vfs, "images/../shared.txt"));
    CHECK(!Vfs_ExistsFrom(vfs, "C:/shared.txt"));
    M_Unmount(vfs);
}

TEST(a_directory_is_not_a_file)
{
    VFS *const vfs = M_Mount(0, 1);
    CHECK(!Vfs_ExistsFrom(vfs, "images"));
    CHECK(!Vfs_ExistsFrom(vfs, ""));
    M_Unmount(vfs);
}

TEST(locate_returns_the_disk_spelling)
{
    M_MakeTree();
    VFS *const vfs = Vfs_Create();
    CHECK(IGNORE(Vfs_MountDir(vfs, "", M_LOW, 0)));
    char *located = Vfs_LocateFrom(vfs, "images/title.webp");
    CHECK_EQ_STR(located, M_LOW "/Images/Title.webp");
    Memory_FreePointer(&located);
    CHECK_NULL(Vfs_LocateFrom(vfs, "images/missing.webp"));
    M_Unmount(vfs);
}

TEST(locate_all_returns_every_source_highest_priority_first)
{
    VFS *const vfs = M_Mount(0, 1);
    VECTOR *const found = Vfs_LocateAllFrom(vfs, "images/title.webp");
    CHECK_NOT_NULL(found);
    CHECK_EQ_INT(found->count, 2);
    char *const first = *(char **)Vector_Get(found, 0);
    char *const second = *(char **)Vector_Get(found, 1);
    CHECK_EQ_STR(first, M_HIGH "/images/title.webp");
    CHECK_EQ_STR(second, M_LOW "/Images/Title.webp");
    Memory_Free(first);
    Memory_Free(second);
    Vector_Free(found);

    VECTOR *const single = Vfs_LocateAllFrom(vfs, "shared.txt");
    CHECK_NOT_NULL(single);
    CHECK_EQ_INT(single->count, 1);
    Memory_Free(*(char **)Vector_Get(single, 0));
    Vector_Free(single);
    M_Unmount(vfs);
}

TEST(opening_a_missing_file_fails)
{
    VFS *const vfs = M_Mount(0, 1);
    TRX_FILE *file = nullptr;
    CHECK(!IGNORE(Vfs_OpenFrom(vfs, "images/missing.webp", &file)));
    CHECK_NULL(file);
    M_Unmount(vfs);
}

TEST(the_meta_of_a_file_comes_from_the_source_that_wins)
{
    VFS *const vfs = M_Mount(0, 1);
    VFS_META meta;
    CHECK(IGNORE(Vfs_GetMetaFrom(vfs, "Images/TITLE.webp", &meta)));
    CHECK_EQ_INT((int32_t)meta.size, 4);
    CHECK(meta.mtime != 0);
    CHECK(IGNORE(Vfs_GetMetaFrom(vfs, "shared.txt", &meta)));
    CHECK_EQ_INT((int32_t)meta.size, 3);
    CHECK(!IGNORE(Vfs_GetMetaFrom(vfs, "images/missing.webp", &meta)));
    CHECK_EQ_INT((int32_t)meta.size, 0);
    CHECK(!IGNORE(Vfs_GetMetaFrom(vfs, "images", &meta)));
    M_Unmount(vfs);
}

TEST(the_stamp_of_a_file_on_disk_is_its_modification_time)
{
    VFS *const vfs = M_Mount(0, 1);
    VFS_META meta;
    CHECK(IGNORE(Vfs_GetMetaFrom(vfs, "shared.txt", &meta)));
    const VFS_STAMP stamp = Vfs_GetStampFrom(vfs, "shared.txt");
    CHECK_EQ_INT((int32_t)stamp.size, 3);
    CHECK(stamp.stamp == meta.mtime);
    CHECK((stamp.stamp & VFS_STAMP_CRC_FLAG) == 0);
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
    VECTOR *const entries = Vfs_ListFrom(vfs, "");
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
    VECTOR *const entries = Vfs_ListFrom(vfs, "");
    CHECK_NOT_NULL(entries);
    M_CheckEntry(entries, 1, "mixed", false);
    Vfs_FreeListing(entries);
    M_Unmount(vfs);
}

TEST(a_listing_ignores_case_and_separator_flavour)
{
    VFS *const vfs = M_Mount(0, 1);
    VECTOR *const entries = Vfs_ListFrom(vfs, "\\IMAGES\\");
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

    VECTOR *entries = Vfs_ListFrom(vfs, "");
    CHECK_NOT_NULL(entries);
    CHECK_EQ_INT(entries->count, 1);
    M_CheckEntry(entries, 0, "game", true);
    Vfs_FreeListing(entries);

    entries = Vfs_ListFrom(vfs, "game");
    CHECK_NOT_NULL(entries);
    CHECK_EQ_INT(entries->count, 2);
    M_CheckEntry(entries, 0, "high", true);
    M_CheckEntry(entries, 1, "low", true);
    Vfs_FreeListing(entries);

    entries = Vfs_ListFrom(vfs, "game/low");
    CHECK_NOT_NULL(entries);
    CHECK_EQ_INT(entries->count, 3);
    Vfs_FreeListing(entries);
    M_Unmount(vfs);
}

TEST(listing_a_missing_directory_or_a_file_fails)
{
    VFS *const vfs = M_Mount(0, 1);
    CHECK_NULL(Vfs_ListFrom(vfs, "missing"));
    CHECK_NULL(Vfs_ListFrom(vfs, "shared.txt"));
    CHECK_NULL(Vfs_ListFrom(vfs, "images/../images"));
    M_Unmount(vfs);
}

TEST(a_refresh_shows_files_added_or_removed_on_disk)
{
    VFS *const vfs = M_Mount(0, 1);
    CHECK(!Vfs_ExistsFrom(vfs, "images/added.webp"));
    CHECK(Vfs_ExistsFrom(vfs, "shared.txt"));

    FILE *const fp = fopen(M_HIGH "/images/Added.webp", "wb");
    CHECK_NOT_NULL(fp);
    fclose(fp);
    remove(M_LOW "/shared.txt");
    CHECK(!Vfs_ExistsFrom(vfs, "images/added.webp"));
    CHECK(Vfs_ExistsFrom(vfs, "shared.txt"));

    Vfs_Refresh(vfs);
    CHECK(Vfs_ExistsFrom(vfs, "images/added.webp"));
    CHECK(!Vfs_ExistsFrom(vfs, "shared.txt"));

    remove(M_HIGH "/images/Added.webp");
    M_Unmount(vfs);
}

TEST(a_mounted_file_appears_at_its_tree_path_only)
{
    VFS *const vfs = M_Mount(0, 1);
    CHECK(IGNORE(
        Vfs_MountFile(vfs, "Levels/Direct.phd", M_LOW "/shared.txt", 2)));
    CHECK(Vfs_ExistsFrom(vfs, "levels/direct.phd"));
    CHECK(!Vfs_ExistsFrom(vfs, "levels/shared.txt"));
    M_CheckContent(vfs, "levels/direct.phd", "low");

    char *located = Vfs_LocateFrom(vfs, "levels/direct.phd");
    CHECK_EQ_STR(located, M_LOW "/shared.txt");
    Memory_FreePointer(&located);

    VFS_META meta;
    CHECK(IGNORE(Vfs_GetMetaFrom(vfs, "levels/direct.phd", &meta)));
    CHECK_EQ_INT((int32_t)meta.size, 3);
    CHECK(meta.mtime != 0);

    VECTOR *const entries = Vfs_ListFrom(vfs, "levels");
    CHECK_NOT_NULL(entries);
    CHECK_EQ_INT(entries->count, 1);
    M_CheckEntry(entries, 0, "direct.phd", false);
    Vfs_FreeListing(entries);
    M_Unmount(vfs);
}

TEST(a_mounted_file_wins_over_a_lower_source)
{
    VFS *const vfs = M_Mount(0, 1);
    CHECK(IGNORE(Vfs_MountFile(vfs, "images/title.webp", M_LOW "/mixed", 2)));
    M_CheckContent(vfs, "images/title.webp", "low");
    M_Unmount(vfs);
}

TEST(mounting_a_directory_or_a_missing_file_as_a_file_fails)
{
    VFS *const vfs = M_Mount(0, 1);
    CHECK(!IGNORE(Vfs_MountFile(vfs, "levels/a.phd", M_LOW, 2)));
    CHECK(!IGNORE(Vfs_MountFile(vfs, "levels/b.phd", M_LOW "/none", 2)));
    CHECK(!Vfs_ExistsFrom(vfs, "levels/a.phd"));
    M_Unmount(vfs);
}

static bool M_HidesShared(
    void *const user, const char *const path, const char *const disk)
{
    CHECK_NOT_NULL(disk);
    return strcmp(path, "shared.txt") == 0 && user != nullptr;
}

static VFS *M_MountMemory(void)
{
    VFS *const vfs = Vfs_Create();
    Vfs_MountSource(
        vfs, "",
        Vfs_CreateMemorySource(
            m_MemoryFiles, sizeof(m_MemoryFiles) / sizeof(m_MemoryFiles[0])),
        0);
    return vfs;
}

TEST(a_source_in_memory_opens_in_memory_and_has_no_disk_path)
{
    VFS *const vfs = M_MountMemory();
    CHECK(Vfs_ExistsFrom(vfs, "Levels\\GYM.phd"));
    CHECK(Vfs_LocateFrom(vfs, "levels/gym.phd") == nullptr);

    TRX_FILE *file = nullptr;
    CHECK(IGNORE(Vfs_OpenInMemoryFrom(vfs, "levels/gym.phd", &file)));
    CHECK_EQ_INT(File_Size(file), 5);
    size_t size = 0;
    const char *const bytes = File_PeekBytes(file, &size);
    CHECK_NOT_NULL(bytes);
    CHECK(memcmp(bytes, "level", 5) == 0);
    File_Close(file);

    VECTOR *const entries = Vfs_ListFrom(vfs, "lua");
    CHECK_NOT_NULL(entries);
    CHECK_EQ_INT(entries->count, 1);
    CHECK(
        strcmp(((const VFS_ENTRY *)Vector_Get(entries, 0))->name, "common")
        == 0);
    Vfs_FreeListing(entries);
    Vfs_Destroy(vfs);
}

TEST(a_file_in_memory_has_a_size_and_no_time)
{
    VFS *const vfs = M_MountMemory();
    VFS_META meta;
    CHECK(IGNORE(Vfs_GetMetaFrom(vfs, "lua/common/x.lua", &meta)));
    CHECK_EQ_INT((int32_t)meta.size, 8);
    CHECK_EQ_INT((int32_t)meta.mtime, 0);
    CHECK(!IGNORE(Vfs_GetMetaFrom(vfs, "lua/common/y.lua", &meta)));
    const VFS_STAMP stamp = Vfs_GetStampFrom(vfs, "lua/common/x.lua");
    CHECK_EQ_INT((int32_t)stamp.size, 8);
    CHECK(stamp.stamp == 0);
    Vfs_Destroy(vfs);
}

TEST(opening_in_memory_a_file_that_is_missing_reports_it)
{
    VFS *const vfs = M_MountMemory();
    TRX_FILE *file = nullptr;
    CHECK(!IS_OK(Vfs_OpenInMemoryFrom(vfs, "levels/none.phd", &file)));
    CHECK(file == nullptr);
    Vfs_Destroy(vfs);
}

TEST(the_game_tree_opens_and_resolves_a_game_path)
{
    M_MakeTree();
    CHECK(IGNORE(Vfs_MountDir(Vfs_GetGameTree(), "", M_LOW, 0)));
    CHECK(IGNORE(Vfs_MountDir(Vfs_GetGameTree(), "", M_HIGH, 1)));

    TRX_FILE *file = nullptr;
    CHECK(IGNORE(Vfs_Open("IMAGES/title.webp", &file)));
    char buffer[8] = {};
    File_ReadData(file, buffer, File_Size(file));
    CHECK_EQ_STR(buffer, "high");
    File_Close(file);

    char *const disk = Vfs_Locate("images/title.webp");
    CHECK_EQ_STR(disk, M_HIGH "/images/title.webp");
    char *const absolute = realpath(disk, nullptr);
    CHECK(Vfs_Locate(absolute) == nullptr);
    free(absolute);
    Memory_Free(disk);
    CHECK(Vfs_Locate("images/none.webp") == nullptr);

    Vfs_ClearGameTree();
    CHECK(!IS_OK(Vfs_Open("images/title.webp", &file)));
    M_DropTree();
}

TEST(the_game_tree_resolves_no_disk_path_for_a_file_in_memory)
{
    Vfs_MountSource(
        Vfs_GetGameTree(), "",
        Vfs_CreateMemorySource(
            m_MemoryFiles, sizeof(m_MemoryFiles) / sizeof(m_MemoryFiles[0])),
        0);
    CHECK(Vfs_Locate("levels/gym.phd") == nullptr);
    TRX_FILE *file = nullptr;
    CHECK(IGNORE(Vfs_Open("levels/gym.phd", &file)));
    CHECK_EQ_INT(File_Size(file), 5);
    File_Close(file);
    Vfs_ClearGameTree();
}

static void M_WriteText(
    VFS *const vfs, const char *const path, const char *const text)
{
    TRX_FILE *file = nullptr;
    CHECK(IGNORE(Vfs_OpenWritableFrom(vfs, path, FILE_OPEN_WRITE, &file)));
    File_WriteData(file, text, strlen(text));
    File_Close(file);
}

static VFS *M_MountWritable(void)
{
    VFS *const vfs = M_Mount(0, 1);
    CHECK(IGNORE(Vfs_MountWritableDir(vfs, "saves", M_WRITABLE, 0)));
    return vfs;
}

static void M_UnmountWritable(VFS *const vfs)
{
    Vfs_Destroy(vfs);
    remove(M_WRITABLE "/Slot_1.dat");
    remove(M_WRITABLE "/Slot_2.dat");
    remove(M_WRITABLE "/Sub/Deep.txt");
    rmdir(M_WRITABLE "/Sub");
    rmdir(M_WRITABLE);
    M_DropTree();
}

TEST(a_writable_mount_makes_its_directory_on_the_first_write)
{
    VFS *const vfs = M_MountWritable();
    CHECK(!FS_DirExists(M_WRITABLE));
    M_WriteText(vfs, "saves/Slot_1.dat", "one");
    CHECK(FS_Exists(M_WRITABLE "/Slot_1.dat"));
    M_UnmountWritable(vfs);
}

TEST(a_write_keeps_the_case_the_caller_gave)
{
    VFS *const vfs = M_MountWritable();
    M_WriteText(vfs, "saves/Sub/Deep.txt", "deep");
    CHECK(FS_Exists(M_WRITABLE "/Sub/Deep.txt"));
    M_CheckContent(vfs, "SAVES/sub/deep.txt", "deep");
    M_WriteText(vfs, "saves/SUB/DEEP.TXT", "again");
    CHECK(FS_Exists(M_WRITABLE "/Sub/Deep.txt"));
    M_CheckContent(vfs, "saves/sub/deep.txt", "again");
    M_UnmountWritable(vfs);
}

TEST(a_write_outside_every_writable_mount_fails)
{
    VFS *const vfs = M_MountWritable();
    TRX_FILE *file = nullptr;
    CHECK(!IS_OK(
        Vfs_OpenWritableFrom(vfs, "shared.txt", FILE_OPEN_WRITE, &file)));
    CHECK(file == nullptr);
    CHECK(!IS_OK(Vfs_DeleteFrom(vfs, "shared.txt")));
    CHECK(Vfs_ExistsFrom(vfs, "shared.txt"));
    M_UnmountWritable(vfs);
}

TEST(a_delete_and_a_rename_change_what_lookups_find)
{
    VFS *const vfs = M_MountWritable();
    M_WriteText(vfs, "saves/Slot_1.dat", "one");
    CHECK(IGNORE(Vfs_RenameFrom(vfs, "saves/slot_1.dat", "saves/Slot_2.dat")));
    CHECK(!Vfs_ExistsFrom(vfs, "saves/slot_1.dat"));
    M_CheckContent(vfs, "saves/slot_2.dat", "one");
    CHECK(FS_Exists(M_WRITABLE "/Slot_2.dat"));
    CHECK(!IS_OK(Vfs_RenameFrom(vfs, "saves/slot_2.dat", "shared.txt")));
    CHECK(IGNORE(Vfs_DeleteFrom(vfs, "saves/slot_2.dat")));
    CHECK(!Vfs_ExistsFrom(vfs, "saves/slot_2.dat"));
    CHECK(!IS_OK(Vfs_DeleteFrom(vfs, "saves/slot_2.dat")));
    M_UnmountWritable(vfs);
}

TEST(a_load_reads_the_whole_file_with_a_zero_byte)
{
    VFS *const vfs = M_Mount(0, 1);
    char *data = nullptr;
    size_t size = 0;
    CHECK(IGNORE(Vfs_LoadFrom(vfs, "images/title.webp", &data, &size)));
    CHECK_EQ_INT((int32_t)size, 4);
    CHECK_EQ_STR(data, "high");
    Memory_Free(data);
    CHECK(!IS_OK(Vfs_LoadFrom(vfs, "images/none.webp", &data, &size)));
    CHECK(data == nullptr);
    M_Unmount(vfs);
}

TEST(a_load_of_every_layer_reads_each_copy_highest_first)
{
    VFS *const vfs = M_Mount(0, 1);
    VECTOR *layers = nullptr;
    CHECK(IGNORE(Vfs_LoadAllFrom(vfs, "images/title.webp", &layers)));
    CHECK_EQ_INT(layers->count, 2);
    const VFS_LAYER *const high = Vector_Get(layers, 0);
    const VFS_LAYER *const low = Vector_Get(layers, 1);
    CHECK_EQ_STR(high->data, "high");
    CHECK_EQ_STR(low->data, "low");
    CHECK_NOT_NULL(high->disk_path);
    Vfs_FreeLayers(layers);
    CHECK(IGNORE(Vfs_LoadAllFrom(vfs, "images/none.webp", &layers)));
    CHECK_EQ_INT(layers->count, 0);
    Vfs_FreeLayers(layers);
    M_Unmount(vfs);
}

TEST(an_extension_lookup_prefers_the_path_as_given)
{
    const char *const extensions[] = { ".png", ".webp", nullptr };
    VFS *const vfs = M_MountMemory();
    char *const found = Vfs_FindExtFrom(vfs, "images/title.webp", extensions);
    CHECK_EQ_STR(found, "images/title.webp");
    Memory_Free(found);
    Vfs_Destroy(vfs);
}

TEST(an_extension_lookup_tries_each_extension_in_turn)
{
    const char *const extensions[] = { ".png", ".webp", nullptr };
    VFS *const vfs = M_MountMemory();
    char *const found = Vfs_FindExtFrom(vfs, "images/title.pcx", extensions);
    CHECK_EQ_STR(found, "images/title.webp");
    Memory_Free(found);
    CHECK(Vfs_FindExtFrom(vfs, "images/other.pcx", extensions) == nullptr);
    CHECK(Vfs_FindExtFrom(vfs, "images/title.pcx", nullptr) == nullptr);
    Vfs_Destroy(vfs);
}

static VFS *M_MountPrefixed(void)
{
    static const VFS_MEMORY_FILE files[] = {
        { "levels/gym.phd", "level", 5 },
        { "cuts/gym.phd", "cut", 3 },
        { "cuts/cut1.phd", "cut", 3 },
        { "images/title.webp", "image", 5 },
    };
    VFS *const vfs = Vfs_Create();
    Vfs_MountSource(
        vfs, "",
        Vfs_CreateMemorySource(files, sizeof(files) / sizeof(files[0])), 0);
    return vfs;
}

static void M_CheckPrefixed(
    const VFS *const vfs, const char *const path,
    const char *const *const prefixes, const char *const *const extensions,
    const char *const expected)
{
    char *const found = Vfs_FindPrefixedFrom(vfs, path, prefixes, extensions);
    if (expected == nullptr) {
        CHECK(found == nullptr);
    } else {
        CHECK_EQ_STR(found, expected);
    }
    Memory_Free(found);
}

TEST(a_prefixed_lookup_prefers_the_path_as_given)
{
    const char *const prefixes[] = { "levels/", "cuts/", nullptr };
    VFS *const vfs = M_MountPrefixed();
    M_CheckPrefixed(vfs, "cuts/gym.phd", prefixes, nullptr, "cuts/gym.phd");
    M_CheckPrefixed(vfs, "levels/gym.phd", prefixes, nullptr, "levels/gym.phd");
    Vfs_Destroy(vfs);
}

TEST(a_prefixed_lookup_takes_the_first_prefix_that_matches)
{
    const char *const levels_first[] = { "levels/", "cuts/", nullptr };
    const char *const cuts_first[] = { "cuts/", "levels/", nullptr };
    VFS *const vfs = M_MountPrefixed();
    M_CheckPrefixed(vfs, "gym.phd", levels_first, nullptr, "levels/gym.phd");
    M_CheckPrefixed(vfs, "gym.phd", cuts_first, nullptr, "cuts/gym.phd");
    M_CheckPrefixed(vfs, "cut1.phd", levels_first, nullptr, "cuts/cut1.phd");
    Vfs_Destroy(vfs);
}

TEST(a_prefixed_lookup_tries_the_extensions_with_each_prefix)
{
    const char *const prefixes[] = { "images/", nullptr };
    const char *const extensions[] = { ".png", ".webp", nullptr };
    VFS *const vfs = M_MountPrefixed();
    M_CheckPrefixed(
        vfs, "title.pcx", prefixes, extensions, "images/title.webp");
    Vfs_Destroy(vfs);
}

TEST(a_prefixed_lookup_returns_nothing_on_a_miss)
{
    const char *const prefixes[] = { "levels/", "cuts/", nullptr };
    VFS *const vfs = M_MountPrefixed();
    M_CheckPrefixed(vfs, "none.phd", prefixes, nullptr, nullptr);
    M_CheckPrefixed(vfs, "title.webp", prefixes, nullptr, nullptr);
    M_CheckPrefixed(vfs, "gym.phd", nullptr, nullptr, nullptr);
    Vfs_Destroy(vfs);
}

TEST(a_prefixed_lookup_ignores_case_on_a_disk_folder)
{
    const char *const dirs[] = {
        M_ROOT,
        M_ROOT "/prefixed",
        M_ROOT "/prefixed/levels",
        M_ROOT "/prefixed/images",
    };
    const char *const files[] = {
        M_ROOT "/prefixed/levels/gym.phd",
        M_ROOT "/prefixed/images/title.webp",
    };
    for (size_t i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++) {
        CHECK(IGNORE(FS_CreateDirectory(dirs[i])));
    }
    for (size_t i = 0; i < sizeof(files) / sizeof(files[0]); i++) {
        FILE *const fp = fopen(files[i], "wb");
        CHECK_NOT_NULL(fp);
        fclose(fp);
    }

    const char *const level_prefixes[] = { "levels/", "cuts/", nullptr };
    const char *const image_prefixes[] = { "images/", nullptr };
    const char *const extensions[] = { ".png", ".webp", nullptr };
    VFS *const vfs = Vfs_Create();
    CHECK(IGNORE(Vfs_MountDir(vfs, "", M_ROOT "/prefixed", 0)));

    char *const level =
        Vfs_FindPrefixedFrom(vfs, "GYM.PHD", level_prefixes, nullptr);
    CHECK_NOT_NULL(level);
    char *const level_disk = Vfs_LocateFrom(vfs, level);
    CHECK_EQ_STR(level_disk, M_ROOT "/prefixed/levels/gym.phd");

    char *const image =
        Vfs_FindPrefixedFrom(vfs, "Title.png", image_prefixes, extensions);
    CHECK_NOT_NULL(image);
    char *const image_disk = Vfs_LocateFrom(vfs, image);
    CHECK_EQ_STR(image_disk, M_ROOT "/prefixed/images/title.webp");

    Memory_Free(level);
    Memory_Free(level_disk);
    Memory_Free(image);
    Memory_Free(image_disk);
    Vfs_Destroy(vfs);
    for (size_t i = 0; i < sizeof(files) / sizeof(files[0]); i++) {
        remove(files[i]);
    }
    for (size_t i = sizeof(dirs) / sizeof(dirs[0]); i > 0; i--) {
        rmdir(dirs[i - 1]);
    }
}

TEST(only_a_path_below_a_writable_mount_is_writable)
{
    VFS *const vfs = M_MountWritable();
    CHECK(Vfs_IsWritableFrom(vfs, "saves/slot_1.dat"));
    CHECK(Vfs_IsWritableFrom(vfs, "SAVES/new/deeper.txt"));
    CHECK(!Vfs_IsWritableFrom(vfs, "shared.txt"));
    CHECK(!Vfs_IsWritableFrom(vfs, "saves/../shared.txt"));
    M_UnmountWritable(vfs);
}
