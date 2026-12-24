#include <trx/core/filesystem.h>
#include <trx/core/memory.h>
#include <trx/core/strings.h>
#include <trx/core/vector.h>
#include <trx/core/vfs/priv.h>

#include <string.h>

typedef struct {
    char *spelled;
    char *normalized;
} M_ENTRY;

typedef struct {
    char *path;
    VECTOR *entries; // M_ENTRY
} M_LISTING;

typedef struct {
    VFS_SOURCE base;
    char *root;
    VECTOR *listings; // M_LISTING
} M_DIR_SOURCE;

static char *M_Join(const char *const dir, const char *const name)
{
    return dir[0] == '\0' ? Memory_DupStr(name)
                          : String_Format("%s/%s", dir, name);
}

static const M_LISTING *M_GetListing(
    const M_DIR_SOURCE *const dir, const char *const path,
    const char *const disk)
{
    for (int32_t i = 0; i < dir->listings->count; i++) {
        const M_LISTING *const listing = Vector_Get(dir->listings, i);
        if (strcmp(listing->path, path) == 0) {
            return listing;
        }
    }

    M_LISTING listing = {
        .path = Memory_DupStr(path),
        .entries = Vector_Create(sizeof(M_ENTRY)),
    };
    FS_DIR *const handle = FS_OpenDirectory(disk);
    if (handle != nullptr) {
        const char *name;
        while ((name = FS_ReadDirectory(handle)) != nullptr) {
            if (strcmp(name, ".") == 0 || strchr(name, '\\') != nullptr) {
                continue;
            }
            M_ENTRY entry = { .spelled = Memory_DupStr(name) };
            if (!IGNORE(Vfs_NormalizePath(name, &entry.normalized))) {
                Memory_FreePointer(&entry.spelled);
                continue;
            }
            Vector_Add(listing.entries, &entry);
        }
        FS_CloseDirectory(handle);
    }
    Vector_Add(dir->listings, &listing);
    return Vector_Get(dir->listings, dir->listings->count - 1);
}

// Returns the disk spelling of the entry whose normalized name is part, or
// nullptr. A name spelled exactly as part wins over one that differs in case,
// so that a case-sensitive disk with both resolves to the same entry each
// time.
static const char *M_FindEntry(
    const M_LISTING *const listing, const char *const part)
{
    const char *found = nullptr;
    for (int32_t i = 0; i < listing->entries->count; i++) {
        const M_ENTRY *const entry = Vector_Get(listing->entries, i);
        if (strcmp(entry->normalized, part) != 0) {
            continue;
        }
        if (strcmp(entry->spelled, part) == 0) {
            return entry->spelled;
        }
        if (found == nullptr) {
            found = entry->spelled;
        }
    }
    return found;
}

// Returns the disk path of the file or directory at path, or nullptr when the
// disk has nothing there. Path "" names the root.
static char *M_Walk(const M_DIR_SOURCE *const dir, const char *const path)
{
    char *disk = Memory_DupStr(dir->root);
    char *walked = Memory_DupStr("");
    const char *part = path;
    while (disk != nullptr && *part != '\0') {
        const size_t length = strcspn(part, "/");
        char *const name = Memory_Alloc(length + 1);
        memcpy(name, part, length);

        const M_LISTING *const listing = M_GetListing(dir, walked, disk);
        const char *const spelled = M_FindEntry(listing, name);
        char *const next_disk =
            spelled != nullptr ? M_Join(disk, spelled) : nullptr;
        char *const next_walked = M_Join(walked, name);
        Memory_Free(name);
        Memory_FreePointer(&disk);
        Memory_FreePointer(&walked);
        disk = next_disk;
        walked = next_walked;

        part += length;
        if (*part == '/') {
            part++;
        }
    }
    Memory_FreePointer(&walked);
    return disk;
}

// Returns the disk path of the file at path, or nullptr when the disk has no
// file there.
static char *M_Resolve(const M_DIR_SOURCE *const dir, const char *const path)
{
    if (path[0] == '\0') {
        return nullptr;
    }
    char *disk = M_Walk(dir, path);
    if (disk != nullptr && FS_DirExists(disk)) {
        Memory_FreePointer(&disk);
    }
    return disk;
}

static bool M_Contains(const VFS_SOURCE *const source, const char *const path)
{
    char *const disk = M_Resolve((const M_DIR_SOURCE *)source, path);
    const bool found = disk != nullptr;
    Memory_Free(disk);
    return found;
}

static RESULT M_Open(
    VFS_SOURCE *const source, const char *const path, TRX_FILE **const out_file)
{
    const M_DIR_SOURCE *const dir = (const M_DIR_SOURCE *)source;
    char *const disk = M_Resolve(dir, path);
    FAIL_IF(disk == nullptr, "%s: not found in %s", path, dir->root);
    const RESULT result = File_OpenPath(disk, FILE_OPEN_READ, out_file);
    Memory_Free(disk);
    return result;
}

static char *M_Locate(const VFS_SOURCE *const source, const char *const path)
{
    return M_Resolve((const M_DIR_SOURCE *)source, path);
}

static VECTOR *M_List(const VFS_SOURCE *const source, const char *const path)
{
    const M_DIR_SOURCE *const dir = (const M_DIR_SOURCE *)source;
    char *const disk = M_Walk(dir, path);
    if (disk == nullptr || !FS_DirExists(disk)) {
        Memory_Free(disk);
        return nullptr;
    }

    const M_LISTING *const listing = M_GetListing(dir, path, disk);
    VECTOR *const entries = Vector_Create(sizeof(VFS_ENTRY));
    for (int32_t i = 0; i < listing->entries->count; i++) {
        const M_ENTRY *const entry = Vector_Get(listing->entries, i);
        if (M_FindEntry(listing, entry->normalized) != entry->spelled) {
            continue;
        }
        char *const child = M_Join(disk, entry->spelled);
        const VFS_ENTRY listed = {
            .name = Memory_DupStr(entry->normalized),
            .is_dir = FS_DirExists(child),
        };
        Memory_Free(child);
        Vector_Add(entries, &listed);
    }
    Memory_Free(disk);
    return entries;
}

static void M_Close(VFS_SOURCE *const source)
{
    M_DIR_SOURCE *const dir = (M_DIR_SOURCE *)source;
    for (int32_t i = 0; i < dir->listings->count; i++) {
        M_LISTING *const listing = Vector_Get(dir->listings, i);
        for (int32_t j = 0; j < listing->entries->count; j++) {
            M_ENTRY *const entry = Vector_Get(listing->entries, j);
            Memory_FreePointer(&entry->spelled);
            Memory_FreePointer(&entry->normalized);
        }
        Vector_Free(listing->entries);
        Memory_FreePointer(&listing->path);
    }
    Vector_Free(dir->listings);
    Memory_FreePointer(&dir->root);
    Memory_Free(dir);
}

static const VFS_SOURCE_FUNCS m_Funcs = {
    .contains = M_Contains,
    .open = M_Open,
    .locate = M_Locate,
    .list = M_List,
    .close = M_Close,
};

RESULT Vfs_CreateDirSource(
    const char *const path, VFS_SOURCE **const out_source)
{
    *out_source = nullptr;
    FAIL_IF(!FS_DirExists(path), "%s: not a directory", path);
    M_DIR_SOURCE *const dir = Memory_Alloc(sizeof(M_DIR_SOURCE));
    dir->root = Memory_DupStr(path);
    dir->listings = Vector_Create(sizeof(M_LISTING));
    dir->base.funcs = &m_Funcs;
    dir->base.name = dir->root;
    *out_source = &dir->base;
    return OK;
}
