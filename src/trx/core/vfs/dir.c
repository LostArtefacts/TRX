#include <trx/core/filesystem.h>
#include <trx/core/memory.h>
#include <trx/core/strings.h>
#include <trx/core/vector.h>
#include <trx/core/vfs/priv.h>

#include <SDL2/SDL_mutex.h>
#include <string.h>

typedef struct {
    char *spelled;
    char *normalized;
    bool is_dir;
} M_ENTRY;

typedef struct {
    char *path;
    VECTOR *entries; // M_ENTRY
} M_LISTING;

typedef struct {
    VFS_SOURCE base;
    char *root;
    VECTOR *listings; // M_LISTING
    SDL_mutex *listings_mutex;
} M_DIR_SOURCE;

static char *M_Join(const char *const dir, const char *const name)
{
    return dir[0] == '\0' ? Memory_DupStr(name)
                          : String_Format("%s/%s", dir, name);
}

// The caller holds listings_mutex until it has finished using the listing
// and its entries: adding a listing may move the vector's storage.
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
        bool is_dir = false;
        while ((name = FS_ReadDirectoryEntry(handle, &is_dir)) != nullptr) {
            if (strcmp(name, ".") == 0 || strchr(name, '\\') != nullptr) {
                continue;
            }
            M_ENTRY entry = { .spelled = Memory_DupStr(name),
                              .is_dir = is_dir };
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

// Returns the entry whose normalized name is part, or nullptr. A name spelled
// exactly as part wins over one that differs in case, so that a
// case-sensitive disk with both resolves to the same entry each time.
static const M_ENTRY *M_FindEntry(
    const M_LISTING *const listing, const char *const part)
{
    const M_ENTRY *found = nullptr;
    for (int32_t i = 0; i < listing->entries->count; i++) {
        const M_ENTRY *const entry = Vector_Get(listing->entries, i);
        if (strcmp(entry->normalized, part) != 0) {
            continue;
        }
        if (strcmp(entry->spelled, part) == 0) {
            return entry;
        }
        if (found == nullptr) {
            found = entry;
        }
    }
    return found;
}

// Returns the disk path of the file or directory at path, or nullptr when the
// disk has nothing there. Path "" names the root, which is a directory. Sets
// *out_is_dir from the cached listing, so a lookup that finds an entry reads
// the disk only for listings not yet cached.
static char *M_Walk(
    const M_DIR_SOURCE *const dir, const char *const path,
    bool *const out_is_dir)
{
    SDL_LockMutex(dir->listings_mutex);
    char *disk = Memory_DupStr(dir->root);
    char *walked = Memory_DupStr("");
    bool is_dir = true;
    const char *part = path;
    while (disk != nullptr && *part != '\0') {
        const size_t length = strcspn(part, "/");
        char *const name = Memory_Alloc(length + 1);
        memcpy(name, part, length);

        const M_ENTRY *entry = nullptr;
        if (is_dir) {
            const M_LISTING *const listing = M_GetListing(dir, walked, disk);
            entry = M_FindEntry(listing, name);
        }
        char *const next_disk =
            entry != nullptr ? M_Join(disk, entry->spelled) : nullptr;
        is_dir = entry != nullptr && entry->is_dir;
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
    if (out_is_dir != nullptr) {
        *out_is_dir = disk != nullptr && is_dir;
    }
    SDL_UnlockMutex(dir->listings_mutex);
    return disk;
}

// Returns the disk path of the file at path, or nullptr when the disk has no
// file there.
static char *M_Resolve(const M_DIR_SOURCE *const dir, const char *const path)
{
    if (path[0] == '\0') {
        return nullptr;
    }
    bool is_dir = false;
    char *disk = M_Walk(dir, path, &is_dir);
    if (is_dir) {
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

static RESULT M_GetMeta(
    const VFS_SOURCE *const source, const char *const path,
    VFS_META *const out_meta)
{
    const M_DIR_SOURCE *const dir = (const M_DIR_SOURCE *)source;
    char *const disk = M_Resolve(dir, path);
    FAIL_IF(disk == nullptr, "%s: not found in %s", path, dir->root);
    const bool found = FS_GetMeta(disk, &out_meta->size, &out_meta->mtime);
    Memory_Free(disk);
    FAIL_IF(!found, "%s: cannot read the size and time in %s", path, dir->root);
    return OK;
}

static VECTOR *M_List(const VFS_SOURCE *const source, const char *const path)
{
    const M_DIR_SOURCE *const dir = (const M_DIR_SOURCE *)source;
    bool is_dir = false;
    char *const disk = M_Walk(dir, path, &is_dir);
    if (!is_dir || (path[0] == '\0' && !FS_DirExists(disk))) {
        Memory_Free(disk);
        return nullptr;
    }

    SDL_LockMutex(dir->listings_mutex);
    const M_LISTING *const listing = M_GetListing(dir, path, disk);
    VECTOR *const entries = Vector_Create(sizeof(VFS_ENTRY));
    for (int32_t i = 0; i < listing->entries->count; i++) {
        const M_ENTRY *const entry = Vector_Get(listing->entries, i);
        if (M_FindEntry(listing, entry->normalized) != entry) {
            continue;
        }
        const VFS_ENTRY listed = {
            .name = Memory_DupStr(entry->normalized),
            .is_dir = entry->is_dir,
        };
        Vector_Add(entries, &listed);
    }
    SDL_UnlockMutex(dir->listings_mutex);
    Memory_Free(disk);
    return entries;
}

static void M_Refresh(VFS_SOURCE *const source)
{
    M_DIR_SOURCE *const dir = (M_DIR_SOURCE *)source;
    SDL_LockMutex(dir->listings_mutex);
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
    Vector_Clear(dir->listings);
    SDL_UnlockMutex(dir->listings_mutex);
}

// Returns the disk path for writing the file at path, and makes the
// directories that lead to it, the root included. Each component takes the
// spelling of an existing entry that matches it, or the spelling of spelled
// otherwise.
static RESULT M_PrepareWrite(
    M_DIR_SOURCE *const dir, const char *const path, const char *const spelled,
    char **const out_disk)
{
    *out_disk = nullptr;
    FAIL_IF(path[0] == '\0', "%s: a directory cannot be written", dir->root);
    SDL_LockMutex(dir->listings_mutex);
    char *disk = Memory_DupStr(dir->root);
    char *walked = Memory_DupStr("");
    const char *part = path;
    const char *spelled_part = spelled;
    while (*part != '\0') {
        const size_t length = strcspn(part, "/");
        const size_t spelled_length = strcspn(spelled_part, "/");
        char *const name = Memory_Alloc(length + 1);
        memcpy(name, part, length);
        char *const given = Memory_Alloc(spelled_length + 1);
        memcpy(given, spelled_part, spelled_length);

        const M_LISTING *const listing = M_GetListing(dir, walked, disk);
        const M_ENTRY *const found = M_FindEntry(listing, name);
        char *const next_disk =
            M_Join(disk, found != nullptr ? found->spelled : given);
        char *const next_walked = M_Join(walked, name);
        Memory_Free(name);
        Memory_Free(given);
        Memory_FreePointer(&disk);
        Memory_FreePointer(&walked);
        disk = next_disk;
        walked = next_walked;

        part += length;
        spelled_part += spelled_length;
        if (*part == '/') {
            part++;
            spelled_part += *spelled_part == '/' ? 1 : 0;
        }
    }
    Memory_FreePointer(&walked);
    SDL_UnlockMutex(dir->listings_mutex);
    const RESULT result = FS_EnsureParentDirectories(disk);
    if (IS_OK(result)) {
        *out_disk = disk;
    } else {
        Memory_Free(disk);
    }
    return result;
}

static RESULT M_OpenWritable(
    VFS_SOURCE *const source, const char *const path, const char *const spelled,
    const FILE_OPEN_MODE mode, TRX_FILE **const out_file)
{
    M_DIR_SOURCE *const dir = (M_DIR_SOURCE *)source;
    char *disk;
    MUST(M_PrepareWrite(dir, path, spelled, &disk));
    const RESULT result = File_OpenPath(disk, mode, out_file);
    Memory_Free(disk);
    M_Refresh(source);
    return result;
}

static RESULT M_Delete(VFS_SOURCE *const source, const char *const path)
{
    const M_DIR_SOURCE *const dir = (const M_DIR_SOURCE *)source;
    char *const disk = M_Resolve(dir, path);
    FAIL_IF(disk == nullptr, "%s: not found in %s", path, dir->root);
    const RESULT result = FS_Delete(disk);
    Memory_Free(disk);
    M_Refresh(source);
    return result;
}

static RESULT M_Rename(
    VFS_SOURCE *const source, const char *const from, const char *const to,
    const char *const to_spelled)
{
    M_DIR_SOURCE *const dir = (M_DIR_SOURCE *)source;
    char *const from_disk = M_Resolve(dir, from);
    FAIL_IF(from_disk == nullptr, "%s: not found in %s", from, dir->root);
    char *to_disk = nullptr;
    RESULT result = M_PrepareWrite(dir, to, to_spelled, &to_disk);
    if (IS_OK(result)) {
        result = FS_Move(from_disk, to_disk);
    }
    Memory_Free(from_disk);
    Memory_Free(to_disk);
    M_Refresh(source);
    return result;
}

static void M_Close(VFS_SOURCE *const source)
{
    M_DIR_SOURCE *const dir = (M_DIR_SOURCE *)source;
    M_Refresh(source);
    Vector_Free(dir->listings);
    SDL_DestroyMutex(dir->listings_mutex);
    Memory_FreePointer(&dir->root);
    Memory_Free(dir);
}

static const VFS_SOURCE_FUNCS m_Funcs = {
    .contains = M_Contains,
    .open = M_Open,
    .locate = M_Locate,
    .get_meta = M_GetMeta,
    .list = M_List,
    .refresh = M_Refresh,
    .close = M_Close,
};

static const VFS_SOURCE_FUNCS m_WritableFuncs = {
    .contains = M_Contains,
    .open = M_Open,
    .locate = M_Locate,
    .get_meta = M_GetMeta,
    .list = M_List,
    .refresh = M_Refresh,
    .close = M_Close,
    .open_writable = M_OpenWritable,
    .delete = M_Delete,
    .rename = M_Rename,
};

RESULT Vfs_CreateDirSource(
    const char *const path, const bool writable, VFS_SOURCE **const out_source)
{
    *out_source = nullptr;
    FAIL_IF(
        writable ? FS_Exists(path) && !FS_DirExists(path) : !FS_DirExists(path),
        "%s: not a directory", path);
    M_DIR_SOURCE *const dir = Memory_Alloc(sizeof(M_DIR_SOURCE));
    dir->root = Memory_DupStr(path);
    dir->listings = Vector_Create(sizeof(M_LISTING));
    dir->listings_mutex = SDL_CreateMutex();
    dir->base.funcs = writable ? &m_WritableFuncs : &m_Funcs;
    dir->base.name = dir->root;
    *out_source = &dir->base;
    return OK;
}
