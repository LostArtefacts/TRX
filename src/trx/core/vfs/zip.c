#include <trx/core/file.h>
#include <trx/core/log.h>
#include <trx/core/memory.h>
#include <trx/core/strings.h>
#include <trx/core/vector.h>
#include <trx/core/vfs/priv.h>

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#define M_EOCD_SIZE 22
#define M_EOCD_SIGNATURE 0x06054B50u
#define M_ZIP64_LOCATOR_SIGNATURE 0x07064B50u
#define M_CENTRAL_SIGNATURE 0x02014B50u
#define M_LOCAL_SIGNATURE 0x04034B50u
#define M_CENTRAL_SIZE 46
#define M_LOCAL_SIZE 30
#define M_MAX_COMMENT 65535
#define M_FLAG_ENCRYPTED 0x0001u
#define M_FLAG_STRONG_ENCRYPTION 0x0040u
#define M_METHOD_STORED 0
#define M_METHOD_DEFLATED 8
#define M_LARGE_DEFLATED_SIZE (16u * 1024u * 1024u)

typedef struct {
    char *path;
    uint32_t local_offset;
    uint32_t packed_size;
    uint32_t size;
    uint32_t crc;
    uint16_t method;
    int32_t index;
} M_ENTRY;

typedef struct {
    VFS_SOURCE base;
    char *archive;
    M_ENTRY *entries;
    int32_t count;
} M_ZIP_SOURCE;

static uint16_t M_U16(const uint8_t *const data)
{
    return (uint16_t)(data[0] | (data[1] << 8));
}

static uint32_t M_U32(const uint8_t *const data)
{
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8)
        | ((uint32_t)data[2] << 16) | ((uint32_t)data[3] << 24);
}

static int M_CompareEntries(const void *const a, const void *const b)
{
    const M_ENTRY *const left = a;
    const M_ENTRY *const right = b;
    const int order = strcmp(left->path, right->path);
    if (order != 0) {
        return order;
    }
    return (left->index > right->index) - (left->index < right->index);
}

static int M_CompareKey(const void *const key, const void *const element)
{
    return strcmp(key, ((const M_ENTRY *)element)->path);
}

static const M_ENTRY *M_Find(
    const M_ZIP_SOURCE *const zip, const char *const path)
{
    return bsearch(
        path, zip->entries, (size_t)zip->count, sizeof(M_ENTRY), M_CompareKey);
}

// Reads the end-of-central-directory record, which lies in the last 64 KiB
// of the archive, and returns where the central directory starts.
static RESULT M_ReadDirectoryBounds(
    TRX_FILE *const file, const char *const name, uint32_t *const out_offset,
    uint32_t *const out_size, uint16_t *const out_count)
{
    const size_t file_size = File_Size(file);
    FAIL_IF(file_size < M_EOCD_SIZE, "%s: not a zip archive", name);

    const size_t tail_size = MIN(file_size, M_EOCD_SIZE + M_MAX_COMMENT);
    uint8_t *const tail = Memory_Alloc(tail_size);
    if (!File_TrySeek(file, file_size - tail_size, FILE_SEEK_SET)
        || !File_TryReadData(file, tail, tail_size)) {
        Memory_Free(tail);
        return FAIL("%s: the archive could not be read", name);
    }

    const uint8_t *eocd = nullptr;
    size_t at = tail_size - M_EOCD_SIZE;
    for (;; at--) {
        if (M_U32(tail + at) == M_EOCD_SIGNATURE) {
            eocd = tail + at;
            break;
        }
        if (at == 0) {
            break;
        }
    }

    RESULT result = OK;
    if (eocd == nullptr) {
        result = FAIL("%s: not a zip archive", name);
    } else if (
        (at >= 20 && M_U32(tail + at - 20) == M_ZIP64_LOCATOR_SIGNATURE)
        || M_U16(eocd + 10) == 0xFFFFu || M_U32(eocd + 12) == 0xFFFFFFFFu
        || M_U32(eocd + 16) == 0xFFFFFFFFu) {
        result = FAIL("%s: ZIP64 archives are not supported", name);
    } else if (M_U16(eocd + 4) != 0 || M_U16(eocd + 6) != 0) {
        result = FAIL("%s: archives in several parts are not supported", name);
    } else {
        *out_count = M_U16(eocd + 10);
        *out_size = M_U32(eocd + 12);
        *out_offset = M_U32(eocd + 16);
        if ((size_t)*out_offset + *out_size > file_size) {
            result = FAIL("%s: the central directory is damaged", name);
        }
    }
    Memory_Free(tail);
    return result;
}

static RESULT M_ReadEntries(
    M_ZIP_SOURCE *const zip, TRX_FILE *const file, const uint32_t offset,
    const uint32_t size, const uint16_t count)
{
    const char *const name = zip->archive;
    uint8_t *const directory = Memory_Alloc(size + 1);
    if (!File_TrySeek(file, offset, FILE_SEEK_SET)
        || !File_TryReadData(file, directory, size)) {
        Memory_Free(directory);
        return FAIL("%s: the central directory could not be read", name);
    }

    RESULT result = OK;
    zip->entries = Memory_Alloc(sizeof(M_ENTRY) * (count + 1));
    size_t at = 0;
    for (uint16_t i = 0; i < count && IS_OK(result); i++) {
        if (at + M_CENTRAL_SIZE > size
            || M_U32(directory + at) != M_CENTRAL_SIGNATURE) {
            result = FAIL("%s: the central directory is damaged", name);
            break;
        }
        const uint8_t *const head = directory + at;
        const uint16_t flags = M_U16(head + 8);
        const uint16_t method = M_U16(head + 10);
        const uint16_t name_length = M_U16(head + 28);
        const size_t advance =
            M_CENTRAL_SIZE + name_length + M_U16(head + 30) + M_U16(head + 32);
        if (at + advance > size) {
            result = FAIL("%s: the central directory is damaged", name);
            break;
        }

        char *spelled = Memory_Alloc(name_length + 1);
        memcpy(spelled, head + M_CENTRAL_SIZE, name_length);
        at += advance;

        if (name_length == 0 || spelled[name_length - 1] == '/') {
            Memory_Free(spelled);
            continue;
        }
        if ((flags & (M_FLAG_ENCRYPTED | M_FLAG_STRONG_ENCRYPTION)) != 0) {
            result = FAIL("%s: encrypted archives are not supported", name);
        } else if (
            M_U32(head + 20) == 0xFFFFFFFFu || M_U32(head + 24) == 0xFFFFFFFFu
            || M_U32(head + 42) == 0xFFFFFFFFu) {
            result = FAIL("%s: ZIP64 archives are not supported", name);
        } else if (method != M_METHOD_STORED && method != M_METHOD_DEFLATED) {
            result = FAIL(
                "%s: %s uses compression method %d, which is not supported; "
                "use stored or deflated",
                name, spelled, method);
        }
        if (IS_OK(result)) {
            char *normalized = nullptr;
            if (!IGNORE(Vfs_NormalizePath(spelled, &normalized))) {
                LOG_WARNING(
                    "%s: %s has an invalid name; skipped", name, spelled);
            } else {
                zip->entries[zip->count++] = (M_ENTRY) {
                    .path = normalized,
                    .local_offset = M_U32(head + 42),
                    .packed_size = M_U32(head + 20),
                    .size = M_U32(head + 24),
                    .crc = M_U32(head + 16),
                    .method = method,
                    .index = i,
                };
            }
        }
        Memory_Free(spelled);
    }
    Memory_Free(directory);
    return result;
}

// Sorts the entries and keeps the last of each name. When mod.txt is not at
// the top, the root is the one folder that holds it: the entries outside that
// folder are dropped and the folder is cut off the front of the others.
static void M_Arrange(M_ZIP_SOURCE *const zip)
{
    qsort(zip->entries, (size_t)zip->count, sizeof(M_ENTRY), M_CompareEntries);

    int32_t kept = 0;
    for (int32_t i = 0; i < zip->count; i++) {
        if (i + 1 < zip->count
            && strcmp(zip->entries[i].path, zip->entries[i + 1].path) == 0) {
            LOG_WARNING(
                "%s: %s appears twice; the later one is used", zip->archive,
                zip->entries[i].path);
            Memory_FreePointer(&zip->entries[i].path);
            continue;
        }
        zip->entries[kept++] = zip->entries[i];
    }
    zip->count = kept;

    if (M_Find(zip, "mod.txt") != nullptr) {
        return;
    }
    const char *folder = nullptr;
    size_t folder_length = 0;
    for (int32_t i = 0; i < zip->count; i++) {
        const char *const path = zip->entries[i].path;
        const char *const slash = strchr(path, '/');
        if (slash == nullptr || strcmp(slash, "/mod.txt") != 0) {
            continue;
        }
        if (folder != nullptr) {
            return;
        }
        folder = path;
        folder_length = (size_t)(slash - path);
    }
    if (folder == nullptr) {
        return;
    }

    char *const root = Memory_Alloc(folder_length + 1);
    memcpy(root, folder, folder_length);
    int32_t moved = 0;
    for (int32_t i = 0; i < zip->count; i++) {
        const char *const below = Vfs_PathBelow(zip->entries[i].path, root);
        if (below == nullptr || below[0] == '\0') {
            Memory_FreePointer(&zip->entries[i].path);
            continue;
        }
        char *const stripped = Memory_DupStr(below);
        Memory_Free(zip->entries[i].path);
        zip->entries[moved] = zip->entries[i];
        zip->entries[moved++].path = stripped;
    }
    zip->count = moved;
    Memory_Free(root);
}

static bool M_Contains(const VFS_SOURCE *const source, const char *const path)
{
    return M_Find((const M_ZIP_SOURCE *)source, path) != nullptr;
}

static RESULT M_GetMeta(
    const VFS_SOURCE *const source, const char *const path,
    VFS_META *const out_meta)
{
    const M_ZIP_SOURCE *const zip = (const M_ZIP_SOURCE *)source;
    const M_ENTRY *const entry = M_Find(zip, path);
    FAIL_IF(entry == nullptr, "%s: not found in %s", path, zip->archive);
    *out_meta = (VFS_META) {
        .size = entry->size,
        .crc = entry->crc,
        .has_crc = true,
    };
    return OK;
}

static RESULT M_Unpack(
    const M_ZIP_SOURCE *const zip, const M_ENTRY *const entry,
    const char *const name, TRX_FILE *const packed, TRX_FILE **const out_file)
{
    TRX_FILE *memory = nullptr;
    MUST(File_IntoMemory(packed, &memory));
    size_t packed_size = 0;
    const char *const packed_data = File_PeekBytes(memory, &packed_size);

    char *const data = Memory_Alloc(entry->size + 1);
    z_stream stream = {
        .next_in = (Bytef *)packed_data,
        .avail_in = (uInt)packed_size,
        .next_out = (Bytef *)data,
        .avail_out = entry->size,
    };
    bool ok = inflateInit2(&stream, -MAX_WBITS) == Z_OK;
    if (ok) {
        const int status = inflate(&stream, Z_FINISH);
        ok = status == Z_STREAM_END && stream.total_out == entry->size;
        inflateEnd(&stream);
    }
    File_Close(memory);

    if (!ok || crc32(0, (const Bytef *)data, entry->size) != entry->crc) {
        Memory_Free(data);
        return FAIL("%s: %s is damaged", zip->archive, entry->path);
    }
    *out_file = File_OpenOwnedBuffer(data, entry->size, name);
    return OK;
}

static RESULT M_Open(
    VFS_SOURCE *const source, const char *const path, TRX_FILE **const out_file)
{
    const M_ZIP_SOURCE *const zip = (const M_ZIP_SOURCE *)source;
    *out_file = nullptr;
    const M_ENTRY *const entry = M_Find(zip, path);
    FAIL_IF(entry == nullptr, "%s: not found in %s", path, zip->archive);

    TRX_FILE *archive = nullptr;
    MUST(File_OpenPath(zip->archive, FILE_OPEN_READ, &archive));
    uint8_t head[M_LOCAL_SIZE];
    if (!File_TrySeek(archive, entry->local_offset, FILE_SEEK_SET)
        || !File_TryReadData(archive, head, sizeof(head))
        || M_U32(head) != M_LOCAL_SIGNATURE) {
        File_Close(archive);
        return FAIL("%s: %s is damaged", zip->archive, entry->path);
    }
    File_Close(archive);

    const size_t data_offset = (size_t)entry->local_offset + M_LOCAL_SIZE
        + M_U16(head + 26) + M_U16(head + 28);
    char *const name = String_Format("%s/%s", zip->archive, entry->path);
    TRX_FILE *packed = nullptr;
    RESULT result = File_OpenPathRange(
        zip->archive, data_offset, entry->packed_size, name, &packed);
    if (IS_OK(result)) {
        if (entry->method == M_METHOD_STORED) {
            *out_file = packed;
        } else {
            result = M_Unpack(zip, entry, name, packed, out_file);
        }
    }
    Memory_Free(name);
    return result;
}

static VECTOR *M_List(const VFS_SOURCE *const source, const char *const path)
{
    const M_ZIP_SOURCE *const zip = (const M_ZIP_SOURCE *)source;
    VECTOR *const entries = Vector_Create(sizeof(VFS_ENTRY));
    bool found = path[0] == '\0';
    const char *last = nullptr;
    size_t last_length = 0;
    for (int32_t i = 0; i < zip->count; i++) {
        const char *const below = Vfs_PathBelow(zip->entries[i].path, path);
        if (below == nullptr || (path[0] != '\0' && below[0] == '\0')) {
            continue;
        }
        found = true;
        const char *const slash = strchr(below, '/');
        const size_t length =
            slash != nullptr ? (size_t)(slash - below) : strlen(below);
        if (last != nullptr && last_length == length
            && strncmp(last, below, length) == 0) {
            continue;
        }
        last = below;
        last_length = length;
        char *const name = Memory_Alloc(length + 1);
        memcpy(name, below, length);
        const VFS_ENTRY listed = { .name = name, .is_dir = slash != nullptr };
        Vector_Add(entries, &listed);
    }
    if (!found) {
        Vector_Free(entries);
        return nullptr;
    }
    return entries;
}

static void M_Close(VFS_SOURCE *const source)
{
    M_ZIP_SOURCE *const zip = (M_ZIP_SOURCE *)source;
    for (int32_t i = 0; i < zip->count; i++) {
        Memory_Free(zip->entries[i].path);
    }
    Memory_Free(zip->entries);
    Memory_Free(zip->archive);
    Memory_Free(zip);
}

static const VFS_SOURCE_FUNCS m_Funcs = {
    .contains = M_Contains,
    .open = M_Open,
    .locate = nullptr,
    .get_meta = M_GetMeta,
    .list = M_List,
    .refresh = nullptr,
    .close = M_Close,
};

static RESULT M_CreateSource(
    const char *const path, VFS_SOURCE **const out_source)
{
    *out_source = nullptr;
    TRX_FILE *file = nullptr;
    MUST(File_OpenPath(path, FILE_OPEN_READ, &file));

    M_ZIP_SOURCE *const zip = Memory_Alloc(sizeof(M_ZIP_SOURCE));
    zip->archive = Memory_DupStr(path);
    zip->base.funcs = &m_Funcs;
    zip->base.name = zip->archive;

    uint32_t offset = 0;
    uint32_t size = 0;
    uint16_t count = 0;
    RESULT result = M_ReadDirectoryBounds(file, path, &offset, &size, &count);
    if (IS_OK(result)) {
        result = M_ReadEntries(zip, file, offset, size, count);
    }
    File_Close(file);
    if (!IS_OK(result)) {
        M_Close(&zip->base);
        return result;
    }

    M_Arrange(zip);
    for (int32_t i = 0; i < zip->count; i++) {
        if (zip->entries[i].method == M_METHOD_DEFLATED
            && zip->entries[i].size >= M_LARGE_DEFLATED_SIZE) {
            LOG_WARNING(
                "%s: %s is deflated and large; store it uncompressed so it "
                "does not have to be unpacked in memory",
                path, zip->entries[i].path);
        }
    }
    *out_source = &zip->base;
    return OK;
}

RESULT Vfs_MountZip(
    VFS *const vfs, const char *const mount_at, const char *const path,
    const int32_t priority)
{
    VFS_SOURCE *source;
    MUST(M_CreateSource(path, &source));
    Vfs_MountSource(vfs, mount_at, source, priority);
    return OK;
}
