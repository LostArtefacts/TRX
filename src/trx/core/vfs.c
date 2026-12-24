#include <trx/core/vfs.h>

#include <trx/core/memory.h>
#include <trx/core/strings.h>
#include <trx/core/vector.h>
#include <trx/core/vfs/priv.h>

#include <stdlib.h>
#include <string.h>

typedef struct {
    VFS_SOURCE *source;
    char *mount_at;
    int32_t priority;
} M_MOUNT;

struct VFS {
    VECTOR *mounts; // M_MOUNT
};

static bool M_IsAsciiLetter(const char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

// Returns the highest-priority mount whose source has path, preferring the
// later of two at the same priority, or nullptr.
static const M_MOUNT *M_Find(const VFS *const vfs, const char *const path)
{
    const M_MOUNT *best = nullptr;
    for (int32_t i = 0; i < vfs->mounts->count; i++) {
        const M_MOUNT *const mount = Vector_Get(vfs->mounts, i);
        const char *const below = Vfs_PathBelow(path, mount->mount_at);
        if (below == nullptr
            || !mount->source->funcs->contains(mount->source, below)) {
            continue;
        }
        if (best == nullptr || mount->priority >= best->priority) {
            best = mount;
        }
    }
    return best;
}

static RESULT M_NotFound(
    const VFS *const vfs, const char *const path, const char *const normalized)
{
    char *names = Memory_DupStr("");
    for (int32_t i = 0; i < vfs->mounts->count; i++) {
        const M_MOUNT *const mount = Vector_Get(vfs->mounts, i);
        char *const next = String_Format(
            "%s%s%s", names, i == 0 ? "" : ", ", mount->source->name);
        Memory_FreePointer(&names);
        names = next;
    }
    const RESULT result = strcmp(path, normalized) == 0
        ? FAIL("%s: not found, searched: %s", path, names)
        : FAIL(
              "%s (normalized %s): not found, searched: %s", path, normalized,
              names);
    Memory_FreePointer(&names);
    return result;
}

static int M_CompareEntries(const void *const a, const void *const b)
{
    return strcmp(((const VFS_ENTRY *)a)->name, ((const VFS_ENTRY *)b)->name);
}

static int32_t M_FindName(const VECTOR *const entries, const char *const name)
{
    for (int32_t i = 0; i < entries->count; i++) {
        const VFS_ENTRY *const entry = Vector_Get(entries, i);
        if (strcmp(entry->name, name) == 0) {
            return i;
        }
    }
    return -1;
}

static void M_AddEntry(
    VECTOR *const entries, const char *const name, const bool is_dir)
{
    if (M_FindName(entries, name) != -1) {
        return;
    }
    const VFS_ENTRY entry = { .name = Memory_DupStr(name), .is_dir = is_dir };
    Vector_Add(entries, &entry);
}

// Returns the index of the mount that a lookup prefers most among those not
// yet visited, so that listing in this order lets the first source to name an
// entry decide its kind.
static int32_t M_NextMount(const VFS *const vfs, const bool *const visited)
{
    int32_t best = -1;
    for (int32_t i = 0; i < vfs->mounts->count; i++) {
        if (visited[i]) {
            continue;
        }
        const M_MOUNT *const mount = Vector_Get(vfs->mounts, i);
        const M_MOUNT *const best_mount =
            best == -1 ? nullptr : Vector_Get(vfs->mounts, best);
        if (best_mount == nullptr || mount->priority >= best_mount->priority) {
            best = i;
        }
    }
    return best;
}

// Adds what mount has in the directory at path to entries, and returns
// whether mount has a directory there.
static bool M_ListMount(
    const M_MOUNT *const mount, const char *const path, VECTOR *const entries)
{
    const char *const below = Vfs_PathBelow(path, mount->mount_at);
    if (below == nullptr) {
        const char *const above = Vfs_PathBelow(mount->mount_at, path);
        if (above == nullptr || above[0] == '\0') {
            return false;
        }
        const size_t length = strcspn(above, "/");
        char *const name = Memory_Alloc(length + 1);
        memcpy(name, above, length);
        M_AddEntry(entries, name, true);
        Memory_Free(name);
        return true;
    }

    if (mount->source->funcs->list == nullptr) {
        return false;
    }
    VECTOR *const listed = mount->source->funcs->list(mount->source, below);
    if (listed == nullptr) {
        return false;
    }
    for (int32_t i = 0; i < listed->count; i++) {
        const VFS_ENTRY *const entry = Vector_Get(listed, i);
        M_AddEntry(entries, entry->name, entry->is_dir);
    }
    Vfs_FreeListing(listed);
    return true;
}

RESULT Vfs_NormalizePath(const char *const path, char **const out_path)
{
    *out_path = nullptr;
    const size_t length = strlen(path);
    if (length >= 2 && M_IsAsciiLetter(path[0]) && path[1] == ':') {
        return FAIL("%s: a drive letter is not allowed", path);
    }

    char *const buffer = Memory_Alloc(length + 1);
    char *write = buffer;
    const char *read = path;
    while (*read != '\0') {
        while (*read == '/' || *read == '\\') {
            read++;
        }
        const char *const part = read;
        while (*read != '\0' && *read != '/' && *read != '\\') {
            read++;
        }
        const size_t part_length = (size_t)(read - part);
        if (part_length == 2 && part[0] == '.' && part[1] == '.') {
            Memory_Free(buffer);
            return FAIL("%s: a \"..\" component is not allowed", path);
        }
        if (part_length == 0 || (part_length == 1 && part[0] == '.')) {
            continue;
        }
        if (write != buffer) {
            *write++ = '/';
        }
        for (size_t i = 0; i < part_length; i++) {
            const char c = part[i];
            *write++ = c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
        }
    }
    *write = '\0';
    *out_path = buffer;
    return OK;
}

VFS *Vfs_Create(void)
{
    VFS *const vfs = Memory_Alloc(sizeof(VFS));
    vfs->mounts = Vector_Create(sizeof(M_MOUNT));
    return vfs;
}

void Vfs_Destroy(VFS *const vfs)
{
    if (vfs == nullptr) {
        return;
    }
    for (int32_t i = 0; i < vfs->mounts->count; i++) {
        M_MOUNT *const mount = Vector_Get(vfs->mounts, i);
        mount->source->funcs->close(mount->source);
        Memory_FreePointer(&mount->mount_at);
    }
    Vector_Free(vfs->mounts);
    Memory_Free(vfs);
}

void Vfs_MountSource(
    VFS *const vfs, const char *const mount_at, VFS_SOURCE *const source,
    const int32_t priority)
{
    char *normalized = nullptr;
    if (!IGNORE(Vfs_NormalizePath(mount_at, &normalized))) {
        normalized = Memory_DupStr("");
    }
    const M_MOUNT mount = {
        .source = source,
        .mount_at = normalized,
        .priority = priority,
    };
    Vector_Add(vfs->mounts, &mount);
}

RESULT Vfs_MountDir(
    VFS *const vfs, const char *const mount_at, const char *const path,
    const int32_t priority)
{
    VFS_SOURCE *source;
    MUST(Vfs_CreateDirSource(path, &source));
    Vfs_MountSource(vfs, mount_at, source, priority);
    return OK;
}

bool Vfs_Exists(const VFS *const vfs, const char *const path)
{
    char *normalized;
    if (!IGNORE(Vfs_NormalizePath(path, &normalized))) {
        return false;
    }
    const bool found = M_Find(vfs, normalized) != nullptr;
    Memory_Free(normalized);
    return found;
}

RESULT Vfs_Open(
    VFS *const vfs, const char *const path, TRX_FILE **const out_file)
{
    *out_file = nullptr;
    char *normalized;
    MUST(Vfs_NormalizePath(path, &normalized));
    const M_MOUNT *const mount = M_Find(vfs, normalized);
    RESULT result;
    if (mount == nullptr) {
        result = M_NotFound(vfs, path, normalized);
    } else {
        result = Result_Prefix(
            mount->source->funcs->open(
                mount->source, Vfs_PathBelow(normalized, mount->mount_at),
                out_file),
            "%s", path);
    }
    Memory_Free(normalized);
    return result;
}

char *Vfs_Locate(const VFS *const vfs, const char *const path)
{
    char *normalized;
    if (!IGNORE(Vfs_NormalizePath(path, &normalized))) {
        return nullptr;
    }
    const M_MOUNT *const mount = M_Find(vfs, normalized);
    char *const located =
        mount != nullptr && mount->source->funcs->locate != nullptr
        ? mount->source->funcs->locate(
              mount->source, Vfs_PathBelow(normalized, mount->mount_at))
        : nullptr;
    Memory_Free(normalized);
    return located;
}

VECTOR *Vfs_List(const VFS *const vfs, const char *const path)
{
    char *normalized;
    if (!IGNORE(Vfs_NormalizePath(path, &normalized))) {
        return nullptr;
    }

    VECTOR *const entries = Vector_Create(sizeof(VFS_ENTRY));
    bool found = false;
    bool *const visited =
        Memory_Alloc(sizeof(bool) * (size_t)(vfs->mounts->count + 1));
    for (int32_t step = 0; step < vfs->mounts->count; step++) {
        const int32_t next = M_NextMount(vfs, visited);
        visited[next] = true;
        if (M_ListMount(Vector_Get(vfs->mounts, next), normalized, entries)) {
            found = true;
        }
    }
    Memory_Free(visited);
    Memory_Free(normalized);

    if (!found) {
        Vfs_FreeListing(entries);
        return nullptr;
    }
    qsort(
        Vector_GetData(entries), (size_t)entries->count, sizeof(VFS_ENTRY),
        M_CompareEntries);
    return entries;
}

void Vfs_FreeListing(VECTOR *const entries)
{
    if (entries == nullptr) {
        return;
    }
    for (int32_t i = 0; i < entries->count; i++) {
        VFS_ENTRY *const entry = Vector_Get(entries, i);
        Memory_FreePointer(&entry->name);
    }
    Vector_Free(entries);
}
