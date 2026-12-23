#include <trx/core/vfs.h>

#include <trx/core/memory.h>
#include <trx/core/strings.h>
#include <trx/core/vector.h>
#include <trx/core/vfs/priv.h>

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
