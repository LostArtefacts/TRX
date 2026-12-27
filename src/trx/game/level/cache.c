#include <trx/game/level/cache.h>

#include <trx/core/file.h>
#include <trx/core/filesystem.h>
#include <trx/core/hash.h>
#include <trx/core/json/util/file.h>
#include <trx/core/memory.h>
#include <trx/core/strings.h>
#include <trx/core/vfs.h>
#include <trx/game/inject.h>
#include <trx/game/paths.h>
#include <trx/game/shell.h>

#include <inttypes.h>
#include <stdlib.h>
#include <string.h>
#include <uthash.h>

#define M_CACHE_MAGIC UINT32_C(0x4C434831)

typedef struct {
    uint32_t magic;
    uint64_t checksum;
} M_CACHE_HEADER;

typedef struct M_LEVEL_HASH_ENTRY {
    const GF_LEVEL *level;
    uint64_t hash;
    UT_hash_handle hh;
} M_LEVEL_HASH_ENTRY;

static M_LEVEL_HASH_ENTRY *m_LevelHashMap = nullptr;

static void M_ClearLevelHashMap(void)
{
    M_LEVEL_HASH_ENTRY *current = nullptr;
    M_LEVEL_HASH_ENTRY *tmp = nullptr;
    HASH_ITER(hh, m_LevelHashMap, current, tmp)
    {
        HASH_DEL(m_LevelHashMap, current);
        Memory_FreePointer(&current);
    }
}

static __attribute__((constructor)) void M_Initialise(void)
{
    m_LevelHashMap = nullptr;
}

static __attribute__((destructor)) void M_Shutdown(void)
{
    M_ClearLevelHashMap();
}

// Fills the size of the file at path and a stamp that changes when its
// content changes, both zero for a missing file. The stamp is the
// modification time of a file on disk, and a hash of the content for a file
// that its source keeps off disk.
static void M_GetMeta(
    const char *const path, uint64_t *const out_size, uint64_t *const out_stamp)
{
    *out_size = 0;
    *out_stamp = 0;
    VFS_META meta;
    if (!IGNORE(Vfs_GetMeta(path, &meta))) {
        return;
    }
    *out_size = meta.size;
    *out_stamp = meta.mtime;
    if (meta.mtime != 0) {
        return;
    }

    TRX_FILE *file = nullptr;
    if (!IGNORE(Vfs_OpenInMemory(path, &file))) {
        return;
    }
    size_t size = 0;
    const char *const data = File_PeekBytes(file, &size);
    *out_stamp = Hash_FNV1a64_Update(Hash_FNV1a64_Init(), data, size);
    File_Close(file);
}

static uint64_t M_ComputeLevelHash(const GF_LEVEL *const level)
{
    uint64_t checksum = Hash_FNV1a64_Init();
    checksum = Hash_FNV1a64_UpdateU32(checksum, (uint32_t)level->num);
    checksum = Hash_FNV1a64_UpdateU32(checksum, (uint32_t)level->type);
    checksum = Hash_FNV1a64_UpdateString(checksum, level->path);
    Inject_CollectDeclarations();
    const int32_t declared_count = Inject_GetDeclaredCount();
    checksum = Hash_FNV1a64_UpdateU32(
        checksum, (uint32_t)(level->injections.count + declared_count));

    if (level->path != nullptr) {
        uint64_t file_size = 0;
        uint64_t file_mtime = 0;
        M_GetMeta(level->path, &file_size, &file_mtime);
        checksum = Hash_FNV1a64_UpdateU64(checksum, file_size);
        checksum = Hash_FNV1a64_UpdateU64(checksum, file_mtime);
    }

    for (int32_t i = 0; i < level->injections.count; i++) {
        const char *const path = level->injections.data_paths[i];
        uint64_t file_size = 0;
        uint64_t file_mtime = 0;
        checksum = Hash_FNV1a64_UpdateString(checksum, path);
        if (path != nullptr) {
            M_GetMeta(path, &file_size, &file_mtime);
            checksum = Hash_FNV1a64_UpdateU64(checksum, file_size);
            checksum = Hash_FNV1a64_UpdateU64(checksum, file_mtime);
        }
    }

    // What a script declares is named but not weighed. A mod's blob is
    // rewritten every time it is built, and weighing it would throw away what
    // every level was counted for whenever a mod author changed anything.
    for (int32_t i = 0; i < declared_count; i++) {
        checksum =
            Hash_FNV1a64_UpdateString(checksum, Inject_GetDeclaredPath(i));
    }

    return checksum;
}

static uint64_t M_GetLevelHash(const GF_LEVEL *const level)
{
    M_LEVEL_HASH_ENTRY *entry = nullptr;
    HASH_FIND_PTR(m_LevelHashMap, &level, entry);
    if (entry != nullptr) {
        return entry->hash;
    }

    const uint64_t hash = M_ComputeLevelHash(level);
    entry = Memory_Alloc(sizeof(*entry));
    entry->level = level;
    entry->hash = hash;
    HASH_ADD_PTR(m_LevelHashMap, level, entry);
    return entry->hash;
}

static const char *M_GetPath(const char *const filename)
{
    const SHELL_ARGS *const args = Shell_GetArgs();
    if (args == nullptr || args->startup.game == nullptr
        || args->startup.game->name == nullptr) {
        return nullptr;
    }

    return String_FormatStatic(
        MOUNT_CACHE "/%s/%s", args->startup.game->name, filename);
}

// Returns the file name of the level that the command line names, so that
// two direct levels do not share one cache entry.
static char *M_GetDirectLevelName(const GF_LEVEL *const level)
{
    const SHELL_ARGS *const args = Shell_GetArgs();
    if (args == nullptr || args->startup.level_request.path == nullptr
        || level->key == nullptr || strcmp(level->key, "direct") != 0) {
        return nullptr;
    }
    return FS_GetStem(args->startup.level_request.path);
}

void LevelCache_Reset(void)
{
    M_ClearLevelHashMap();
}

uint64_t LevelCache_InitChecksum(
    const char *const scope, const uint32_t version)
{
    uint64_t checksum = Hash_FNV1a64_Init();
    checksum = Hash_FNV1a64_UpdateString(checksum, scope);
    checksum = Hash_FNV1a64_UpdateU32(checksum, version);
    return checksum;
}

uint64_t LevelCache_UpdateLevelChecksum(
    uint64_t checksum, const GF_LEVEL *const level)
{
    if (level == nullptr) {
        return checksum;
    }

    checksum = Hash_FNV1a64_UpdateU64(checksum, M_GetLevelHash(level));
    return checksum;
}

const char *LevelCache_GetLevelKey(const GF_LEVEL *const level)
{
    if (level == nullptr) {
        return nullptr;
    }

    char type_key = 'u';
    switch (level->type) {
    case GFL_TITLE:
        type_key = 't';
        break;
    case GFL_NORMAL:
        type_key = 'l';
        break;
    case GFL_CUTSCENE:
        type_key = 'c';
        break;
    case GFL_DEMO:
        type_key = 'd';
        break;
    case GFL_GYM:
        type_key = 'g';
        break;
    case GFL_BONUS:
        type_key = 'b';
        break;
    case GFL_DUMMY:
        type_key = 'x';
        break;
    case GFL_CURRENT:
        type_key = 'r';
        break;
    }

    char *const direct_name = M_GetDirectLevelName(level);
    const char *name = level->key != nullptr ? level->key : "unknown";
    if (direct_name != nullptr) {
        name = direct_name;
    }
    const char *const result =
        String_FormatStatic("%c%d_%s", type_key, level->num, name);
    Memory_Free(direct_name);
    return result;
}

TRX_FILE *LevelCache_OpenBinaryRead(
    const char *const filename, const uint64_t checksum)
{
    const char *const path = M_GetPath(filename);
    if (path == nullptr) {
        return nullptr;
    }

    TRX_FILE *file = nullptr;
    if (!IGNORE(Vfs_Open(path, &file))) {
        return nullptr;
    }

    M_CACHE_HEADER header;
    if (!File_TryReadData(file, &header, sizeof(header))
        || header.magic != M_CACHE_MAGIC || header.checksum != checksum) {
        File_Close(file);
        return nullptr;
    }

    return file;
}

TRX_FILE *LevelCache_OpenBinaryWrite(
    const char *const filename, const uint64_t checksum)
{
    const char *const path = M_GetPath(filename);
    if (path == nullptr) {
        return nullptr;
    }

    TRX_FILE *file = nullptr;
    if (!SHOULD(Vfs_OpenWritable(path, FILE_OPEN_WRITE, &file))) {
        return nullptr;
    }

    const M_CACHE_HEADER header = {
        .magic = M_CACHE_MAGIC,
        .checksum = checksum,
    };
    File_WriteData(file, &header, sizeof(header));

    return file;
}

RESULT LevelCache_ReadJSON(
    const char *const filename, const uint64_t checksum,
    JSON_VALUE **const out_root)
{
    *out_root = nullptr;
    const char *const path = M_GetPath(filename);
    if (path == nullptr) {
        return OK;
    }

    JSON_VALUE *root = nullptr;
    MUST(JSONFile_Read(path, &root));
    if (root == nullptr) {
        return OK;
    }

    // A cache written for other level data is a miss, not a fault.
    JSON_OBJECT *const root_obj = JSON_ValueAsObject(root);
    const char *const checksum_str = root_obj != nullptr
        ? JSON_ObjectGetString(root_obj, "checksum", nullptr)
        : nullptr;
    if (checksum_str == nullptr
        || (uint64_t)strtoull(checksum_str, nullptr, 16) != checksum) {
        JSON_ValueFree(root);
        return OK;
    }

    *out_root = root;
    return OK;
}

RESULT LevelCache_WriteJSON(
    const char *const filename, const uint64_t checksum, JSON_VALUE *const root)
{
    const char *const path = M_GetPath(filename);
    JSON_OBJECT *const root_obj =
        root != nullptr ? JSON_ValueAsObject(root) : nullptr;
    FAIL_IF(
        path == nullptr || root_obj == nullptr,
        "%s: there is nothing to write to the level cache", filename);

    JSON_ObjectAppendString(
        root_obj, "checksum", String_FormatStatic("%016" PRIx64, checksum));

    return JSONFile_Write(path, root);
}
