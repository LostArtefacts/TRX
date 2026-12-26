#include <trx/core/filesystem.h>
#include <trx/core/memory.h>
#include <trx/core/vector.h>
#include <trx/core/vfs/priv.h>

#include <string.h>

typedef struct {
    VFS_SOURCE base;
    char *tree_path;
    char *disk_path;
} M_FILE_SOURCE;

static bool M_Contains(const VFS_SOURCE *const source, const char *const path)
{
    return strcmp(((const M_FILE_SOURCE *)source)->tree_path, path) == 0;
}

static RESULT M_Open(
    VFS_SOURCE *const source, const char *const path, TRX_FILE **const out_file)
{
    const M_FILE_SOURCE *const file = (const M_FILE_SOURCE *)source;
    FAIL_IF(
        !M_Contains(source, path), "%s: not found in %s", path,
        file->disk_path);
    return File_OpenPath(file->disk_path, FILE_OPEN_READ, out_file);
}

static char *M_Locate(const VFS_SOURCE *const source, const char *const path)
{
    return M_Contains(source, path)
        ? Memory_DupStr(((const M_FILE_SOURCE *)source)->disk_path)
        : nullptr;
}

static RESULT M_GetMeta(
    const VFS_SOURCE *const source, const char *const path,
    VFS_META *const out_meta)
{
    const M_FILE_SOURCE *const file = (const M_FILE_SOURCE *)source;
    FAIL_IF(
        !M_Contains(source, path), "%s: not found in %s", path,
        file->disk_path);
    FAIL_IF(
        !FS_GetMeta(file->disk_path, &out_meta->size, &out_meta->mtime),
        "%s: cannot read the size and time", file->disk_path);
    return OK;
}

static VECTOR *M_List(const VFS_SOURCE *const source, const char *const path)
{
    const M_FILE_SOURCE *const file = (const M_FILE_SOURCE *)source;
    const char *const below = Vfs_PathBelow(file->tree_path, path);
    if (below == nullptr || below[0] == '\0') {
        return nullptr;
    }
    const size_t length = strcspn(below, "/");
    char *const name = Memory_Alloc(length + 1);
    memcpy(name, below, length);
    const VFS_ENTRY entry = {
        .name = name,
        .is_dir = below[length] == '/',
    };
    VECTOR *const entries = Vector_Create(sizeof(VFS_ENTRY));
    Vector_Add(entries, &entry);
    return entries;
}

static void M_Close(VFS_SOURCE *const source)
{
    M_FILE_SOURCE *const file = (M_FILE_SOURCE *)source;
    Memory_FreePointer(&file->tree_path);
    Memory_FreePointer(&file->disk_path);
    Memory_Free(file);
}

static const VFS_SOURCE_FUNCS m_Funcs = {
    .contains = M_Contains,
    .open = M_Open,
    .locate = M_Locate,
    .get_meta = M_GetMeta,
    .list = M_List,
    .refresh = nullptr,
    .close = M_Close,
};

RESULT Vfs_CreateFileSource(
    const char *const tree_path, const char *const path,
    VFS_SOURCE **const out_source)
{
    *out_source = nullptr;
    FAIL_IF(!FS_Exists(path) || FS_DirExists(path), "%s: not a file", path);
    char *normalized;
    MUST(Vfs_NormalizePath(tree_path, &normalized));
    M_FILE_SOURCE *const file = Memory_Alloc(sizeof(M_FILE_SOURCE));
    file->base.funcs = &m_Funcs;
    file->tree_path = normalized;
    file->disk_path = Memory_DupStr(path);
    file->base.name = file->disk_path;
    *out_source = &file->base;
    return OK;
}
