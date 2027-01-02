#include <harness/harness.h>

#include <trx/core/file.h>
#include <trx/core/filesystem.h>
#include <trx/core/memory.h>
#include <trx/core/vector.h>
#include <trx/core/vfs.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <zlib.h>

#define M_ROOT "vfs_zip_test_tree"
#define M_ZIP M_ROOT "/mod.zip"

typedef struct {
    const char *name;
    const char *data;
    bool deflate;
} M_ITEM;

typedef struct {
    uint16_t flags;
    bool zip64;
    bool cut_signature;
} M_QUIRKS;

static const char m_Long[] =
    "levels levels levels levels levels levels levels levels levels levels";

static const M_ITEM m_Tree[] = {
    { "a.txt", "alpha", false },
    { "sub/b.txt", m_Long, true },
    { "sub/deep/c.txt", "gamma", false },
};

static const char *const m_TreeDirs[] = { M_ROOT "/tree", M_ROOT "/tree/sub",
                                          M_ROOT "/tree/sub/deep" };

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

static void M_Deflate(
    const char *const data, const size_t size, uint8_t **const out,
    size_t *const out_size)
{
    z_stream stream = {};
    CHECK(
        deflateInit2(
            &stream, Z_BEST_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8,
            Z_DEFAULT_STRATEGY)
        == Z_OK);
    *out = Memory_Alloc(deflateBound(&stream, size) + 1);
    stream.next_in = (Bytef *)data;
    stream.avail_in = (uInt)size;
    stream.next_out = *out;
    stream.avail_out = (uInt)deflateBound(&stream, size);
    CHECK(deflate(&stream, Z_FINISH) == Z_STREAM_END);
    *out_size = stream.total_out;
    deflateEnd(&stream);
}

static void M_WriteZip(
    const char *const path, const M_ITEM *const items, const size_t count,
    const M_QUIRKS quirks)
{
    FILE *const fp = fopen(path, "wb");
    CHECK_NOT_NULL(fp);

    uint32_t *const offsets = Memory_Alloc(sizeof(uint32_t) * (count + 1));
    uint32_t *const packed = Memory_Alloc(sizeof(uint32_t) * (count + 1));
    for (size_t i = 0; i < count; i++) {
        const size_t size = strlen(items[i].data);
        uint8_t *body = nullptr;
        size_t body_size = size;
        if (items[i].deflate) {
            M_Deflate(items[i].data, size, &body, &body_size);
        }
        offsets[i] = (uint32_t)ftell(fp);
        packed[i] = (uint32_t)body_size;
        M_Put32(fp, 0x04034B50);
        M_Put16(fp, 20);
        M_Put16(fp, quirks.flags);
        M_Put16(fp, items[i].deflate ? 8 : 0);
        M_Put32(fp, 0);
        M_Put32(fp, crc32(0, (const Bytef *)items[i].data, (uInt)size));
        M_Put32(fp, (uint32_t)body_size);
        M_Put32(fp, (uint32_t)size);
        M_Put16(fp, (uint16_t)strlen(items[i].name));
        M_Put16(fp, 0);
        fputs(items[i].name, fp);
        fwrite(
            items[i].deflate ? (const void *)body : items[i].data, 1, body_size,
            fp);
        Memory_Free(body);
    }

    const uint32_t directory = (uint32_t)ftell(fp);
    for (size_t i = 0; i < count; i++) {
        const size_t size = strlen(items[i].data);
        M_Put32(fp, 0x02014B50);
        M_Put16(fp, 20);
        M_Put16(fp, 20);
        M_Put16(fp, quirks.flags);
        M_Put16(fp, items[i].deflate ? 8 : 0);
        M_Put32(fp, 0);
        M_Put32(fp, crc32(0, (const Bytef *)items[i].data, (uInt)size));
        M_Put32(fp, quirks.zip64 ? 0xFFFFFFFF : packed[i]);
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
    M_Put32(fp, quirks.cut_signature ? 0 : 0x06054B50);
    M_Put16(fp, 0);
    M_Put16(fp, 0);
    M_Put16(fp, (uint16_t)count);
    M_Put16(fp, (uint16_t)count);
    M_Put32(fp, directory_size);
    M_Put32(fp, directory);
    M_Put16(fp, 0);
    fclose(fp);
    Memory_Free(offsets);
    Memory_Free(packed);
}

static void M_Begin(void)
{
    CHECK(IGNORE(FS_CreateDirectory(M_ROOT)));
}

static void M_End(void)
{
    remove(M_ZIP);
    rmdir(M_ROOT);
}

static VFS *M_MountZip(
    const M_ITEM *const items, const size_t count, const M_QUIRKS quirks)
{
    M_WriteZip(M_ZIP, items, count, quirks);
    VFS *const vfs = Vfs_Create();
    CHECK(IGNORE(Vfs_MountZip(vfs, "", M_ZIP, 0)));
    return vfs;
}

static void M_CheckContent(
    VFS *const vfs, const char *const path, const char *const expected)
{
    TRX_FILE *file = nullptr;
    CHECK(IGNORE(Vfs_OpenFrom(vfs, path, &file)));
    CHECK_EQ_INT((int32_t)File_Size(file), (int32_t)strlen(expected));
    char *const buffer = Memory_Alloc(File_Size(file) + 1);
    File_ReadData(file, buffer, File_Size(file));
    CHECK_EQ_STR(buffer, expected);
    Memory_Free(buffer);
    File_Close(file);
}

static void M_CheckSameListing(
    VFS *const left, VFS *const right, const char *const path)
{
    VECTOR *const a = Vfs_ListFrom(left, path);
    VECTOR *const b = Vfs_ListFrom(right, path);
    CHECK_NOT_NULL(a);
    CHECK_NOT_NULL(b);
    CHECK_EQ_INT(a->count, b->count);
    for (int32_t i = 0; i < a->count && i < b->count; i++) {
        const VFS_ENTRY *const x = Vector_Get(a, i);
        const VFS_ENTRY *const y = Vector_Get(b, i);
        CHECK_EQ_STR(x->name, y->name);
        CHECK(x->is_dir == y->is_dir);
    }
    Vfs_FreeListing(a);
    Vfs_FreeListing(b);
}

TEST(a_zip_and_a_directory_with_the_same_tree_list_and_read_the_same)
{
    M_Begin();
    for (size_t i = 0; i < sizeof(m_TreeDirs) / sizeof(m_TreeDirs[0]); i++) {
        CHECK(IGNORE(FS_CreateDirectory(m_TreeDirs[i])));
    }
    for (size_t i = 0; i < sizeof(m_Tree) / sizeof(m_Tree[0]); i++) {
        char path[128];
        snprintf(path, sizeof(path), M_ROOT "/tree/%s", m_Tree[i].name);
        FILE *const fp = fopen(path, "wb");
        CHECK_NOT_NULL(fp);
        fputs(m_Tree[i].data, fp);
        fclose(fp);
    }

    VFS *const from_dir = Vfs_Create();
    CHECK(IGNORE(Vfs_MountDir(from_dir, "", M_ROOT "/tree", 0)));
    VFS *const from_zip =
        M_MountZip(m_Tree, sizeof(m_Tree) / sizeof(m_Tree[0]), (M_QUIRKS) {});

    M_CheckSameListing(from_dir, from_zip, "");
    M_CheckSameListing(from_dir, from_zip, "sub");
    M_CheckSameListing(from_dir, from_zip, "SUB\\deep");
    for (size_t i = 0; i < sizeof(m_Tree) / sizeof(m_Tree[0]); i++) {
        CHECK(Vfs_ExistsFrom(from_zip, m_Tree[i].name));
        M_CheckContent(from_dir, m_Tree[i].name, m_Tree[i].data);
        M_CheckContent(from_zip, m_Tree[i].name, m_Tree[i].data);
    }
    CHECK(!Vfs_ExistsFrom(from_zip, "sub"));
    CHECK(Vfs_LocateFrom(from_zip, "a.txt") == nullptr);
    CHECK_NULL(Vfs_ListFrom(from_zip, "missing"));
    CHECK_NULL(Vfs_ListFrom(from_zip, "a.txt"));

    Vfs_Destroy(from_dir);
    Vfs_Destroy(from_zip);
    for (size_t i = sizeof(m_Tree) / sizeof(m_Tree[0]); i > 0; i--) {
        char path[128];
        snprintf(path, sizeof(path), M_ROOT "/tree/%s", m_Tree[i - 1].name);
        remove(path);
    }
    for (size_t i = sizeof(m_TreeDirs) / sizeof(m_TreeDirs[0]); i > 0; i--) {
        rmdir(m_TreeDirs[i - 1]);
    }
    M_End();
}

TEST(a_name_that_appears_twice_resolves_to_the_later_entry)
{
    M_Begin();
    const M_ITEM items[] = {
        { "A.txt", "first", false },
        { "a.TXT", "second", true },
    };
    VFS *const vfs = M_MountZip(items, 2, (M_QUIRKS) {});
    M_CheckContent(vfs, "a.txt", "second");
    VECTOR *const entries = Vfs_ListFrom(vfs, "");
    CHECK_EQ_INT(entries->count, 1);
    Vfs_FreeListing(entries);
    Vfs_Destroy(vfs);
    M_End();
}

TEST(the_meta_of_an_entry_is_its_size)
{
    M_Begin();
    const M_ITEM items[] = {
        { "a.txt", "stored", false },
        { "b.txt", "deflated", true },
    };
    VFS *const vfs = M_MountZip(items, 2, (M_QUIRKS) {});
    for (int32_t i = 0; i < 2; i++) {
        VFS_META meta;
        CHECK(IGNORE(Vfs_GetMetaFrom(vfs, items[i].name, &meta)));
        CHECK_EQ_INT(meta.size, strlen(items[i].data));
        CHECK_EQ_INT(meta.mtime, 0);
    }
    VFS_META missing;
    CHECK(!IGNORE(Vfs_GetMetaFrom(vfs, "missing.txt", &missing)));
    Vfs_Destroy(vfs);
    M_End();
}

TEST(the_stamp_of_an_entry_is_its_size_and_crc)
{
    M_Begin();
    const M_ITEM items[] = {
        { "a.txt", "stored", false },
        { "b.txt", "deflated", true },
    };
    VFS *const vfs = M_MountZip(items, 2, (M_QUIRKS) {});
    for (int32_t i = 0; i < 2; i++) {
        const VFS_STAMP stamp = Vfs_GetStampFrom(vfs, items[i].name);
        const size_t size = strlen(items[i].data);
        CHECK_EQ_INT(stamp.size, size);
        CHECK_EQ_INT(
            stamp.stamp,
            VFS_STAMP_CRC_FLAG
                | crc32(0, (const Bytef *)items[i].data, (uInt)size));
    }
    const VFS_STAMP missing = Vfs_GetStampFrom(vfs, "missing.txt");
    CHECK_EQ_INT(missing.size, 0);
    CHECK_EQ_INT(missing.stamp, 0);
    Vfs_Destroy(vfs);
    M_End();
}

TEST(an_empty_entry_has_a_crc_stamp)
{
    M_Begin();
    const M_ITEM items[] = { { "empty.txt", "", false } };
    VFS *const vfs = M_MountZip(items, 1, (M_QUIRKS) {});
    const VFS_STAMP stamp = Vfs_GetStampFrom(vfs, "empty.txt");
    CHECK_EQ_INT(stamp.size, 0);
    CHECK(stamp.stamp == VFS_STAMP_CRC_FLAG);
    Vfs_Destroy(vfs);
    M_End();
}

TEST(the_folder_that_holds_mod_txt_is_the_root_and_the_rest_is_ignored)
{
    M_Begin();
    const M_ITEM items[] = {
        { "readme.txt", "outside", false },     { "pack/mod.txt", "m", false },
        { "pack/levels/x.phd", "level", true }, { "dir/", "", false },
        { "other/y.txt", "outside", false },
    };
    VFS *const vfs = M_MountZip(items, 5, (M_QUIRKS) {});
    CHECK(Vfs_ExistsFrom(vfs, "mod.txt"));
    M_CheckContent(vfs, "levels/x.phd", "level");
    CHECK(!Vfs_ExistsFrom(vfs, "readme.txt"));
    CHECK(!Vfs_ExistsFrom(vfs, "pack/mod.txt"));
    CHECK(!Vfs_ExistsFrom(vfs, "other/y.txt"));
    VECTOR *const entries = Vfs_ListFrom(vfs, "");
    CHECK_EQ_INT(entries->count, 2);
    Vfs_FreeListing(entries);
    Vfs_Destroy(vfs);
    M_End();
}

TEST(a_mod_txt_at_the_top_makes_the_top_the_root)
{
    M_Begin();
    const M_ITEM items[] = {
        { "mod.txt", "m", false },
        { "pack/mod.txt", "inner", false },
    };
    VFS *const vfs = M_MountZip(items, 2, (M_QUIRKS) {});
    M_CheckContent(vfs, "mod.txt", "m");
    M_CheckContent(vfs, "pack/mod.txt", "inner");
    Vfs_Destroy(vfs);
    M_End();
}

TEST(an_encrypted_archive_is_refused_at_mount)
{
    M_Begin();
    const M_ITEM items[] = { { "a.txt", "alpha", false } };
    M_WriteZip(M_ZIP, items, 1, (M_QUIRKS) { .flags = 1 });
    VFS *const vfs = Vfs_Create();
    CHECK(!IS_OK(Vfs_MountZip(vfs, "", M_ZIP, 0)));
    Vfs_Destroy(vfs);
    M_End();
}

TEST(a_zip64_archive_is_refused_at_mount)
{
    M_Begin();
    const M_ITEM items[] = { { "a.txt", "alpha", false } };
    M_WriteZip(M_ZIP, items, 1, (M_QUIRKS) { .zip64 = true });
    VFS *const vfs = Vfs_Create();
    CHECK(!IS_OK(Vfs_MountZip(vfs, "", M_ZIP, 0)));
    Vfs_Destroy(vfs);
    M_End();
}

TEST(a_file_that_is_not_a_zip_is_refused_at_mount)
{
    M_Begin();
    const M_ITEM items[] = { { "a.txt", "alpha", false } };
    M_WriteZip(M_ZIP, items, 1, (M_QUIRKS) { .cut_signature = true });
    VFS *const vfs = Vfs_Create();
    CHECK(!IS_OK(Vfs_MountZip(vfs, "", M_ZIP, 0)));
    CHECK(!IS_OK(Vfs_MountZip(vfs, "", M_ROOT "/missing.zip", 0)));
    Vfs_Destroy(vfs);
    M_End();
}
