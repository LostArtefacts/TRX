#include <trx/core/vfs/memory.h>

#include <trx/core/file.h>
#include <trx/core/memory.h>
#include <trx/core/vector.h>
#include <trx/core/vfs/priv.h>

#include <string.h>

typedef struct {
    VFS_SOURCE base;
    const VFS_MEMORY_FILE *files;
    size_t count;
} M_SOURCE;

static const VFS_MEMORY_FILE *M_Find(
    const M_SOURCE *const source, const char *const path)
{
    for (size_t i = 0; i < source->count; i++) {
        if (strcmp(source->files[i].path, path) == 0) {
            return &source->files[i];
        }
    }
    return nullptr;
}

static bool M_Contains(const VFS_SOURCE *const source, const char *const path)
{
    return M_Find((const M_SOURCE *)source, path) != nullptr;
}

static RESULT M_Open(
    VFS_SOURCE *const source, const char *const path, TRX_FILE **const out_file)
{
    const VFS_MEMORY_FILE *const file = M_Find((const M_SOURCE *)source, path);
    FAIL_IF(file == nullptr, "%s: not found in memory", path);
    *out_file = File_OpenBuffer(file->data, file->size);
    return OK;
}

static RESULT M_GetMeta(
    const VFS_SOURCE *const source, const char *const path,
    VFS_META *const out_meta)
{
    const VFS_MEMORY_FILE *const file = M_Find((const M_SOURCE *)source, path);
    FAIL_IF(file == nullptr, "%s: not found in memory", path);
    *out_meta = (VFS_META) { .size = file->size };
    return OK;
}

static VECTOR *M_List(const VFS_SOURCE *const source, const char *const path)
{
    const M_SOURCE *const memory = (const M_SOURCE *)source;
    VECTOR *const entries = Vector_Create(sizeof(VFS_ENTRY));
    bool found = path[0] == '\0';
    for (size_t i = 0; i < memory->count; i++) {
        const char *const below = Vfs_PathBelow(memory->files[i].path, path);
        if (below == nullptr || *below == '\0') {
            continue;
        }
        found = true;
        const size_t length = strcspn(below, "/");
        bool seen = false;
        for (int32_t j = 0; j < entries->count; j++) {
            const VFS_ENTRY *const entry = Vector_Get(entries, j);
            seen |= strlen(entry->name) == length
                && strncmp(entry->name, below, length) == 0;
        }
        if (!seen) {
            char *const name = Memory_Alloc(length + 1);
            memcpy(name, below, length);
            const VFS_ENTRY entry = {
                .name = name,
                .is_dir = below[length] == '/',
            };
            Vector_Add(entries, &entry);
        }
    }
    if (!found) {
        Vfs_FreeListing(entries);
        return nullptr;
    }
    return entries;
}

static void M_Close(VFS_SOURCE *const source)
{
    Memory_Free(source);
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

VFS_SOURCE *Vfs_CreateMemorySource(
    const VFS_MEMORY_FILE *const files, size_t count)
{
    M_SOURCE *const source = Memory_Alloc(sizeof(M_SOURCE));
    source->base.funcs = &m_Funcs;
    source->base.name = "memory";
    source->files = files;
    source->count = count;
    return &source->base;
}
