#include <trx/core/vfs.h>

#include <trx/core/filesystem.h>
#include <trx/core/log.h>
#include <trx/core/memory.h>
#include <trx/core/strings.h>
#include <trx/core/vector.h>
#include <trx/core/vfs/priv.h>
#include <trx/debug.h>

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

static VFS *m_GameTree = nullptr;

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

// Returns the highest-priority writable mount over path, whether or not it
// has the file, preferring the later of two at the same priority, or nullptr.
static const M_MOUNT *M_FindWritable(
    const VFS *const vfs, const char *const path)
{
    const M_MOUNT *best = nullptr;
    for (int32_t i = 0; i < vfs->mounts->count; i++) {
        const M_MOUNT *const mount = Vector_Get(vfs->mounts, i);
        if (mount->source->funcs->open_writable == nullptr
            || Vfs_PathBelow(path, mount->mount_at) == nullptr) {
            continue;
        }
        if (best == nullptr || mount->priority >= best->priority) {
            best = mount;
        }
    }
    return best;
}

// Returns the highest-priority writable mount that has path, or nullptr.
static const M_MOUNT *M_FindWritableHolder(
    const VFS *const vfs, const char *const path)
{
    const M_MOUNT *best = nullptr;
    for (int32_t i = 0; i < vfs->mounts->count; i++) {
        const M_MOUNT *const mount = Vector_Get(vfs->mounts, i);
        const char *const below = Vfs_PathBelow(path, mount->mount_at);
        if (mount->source->funcs->delete == nullptr || below == nullptr
            || !mount->source->funcs->contains(mount->source, below)) {
            continue;
        }
        if (best == nullptr || mount->priority >= best->priority) {
            best = mount;
        }
    }
    return best;
}

// Returns path as the caller spelled it, with '\' read as '/' and empty and
// "." components dropped, less the first components that the normalized
// mount_at has. The result must be freed.
static char *M_SpelledBelow(const char *const path, const char *const mount_at)
{
    int32_t skip = 0;
    if (mount_at[0] != '\0') {
        skip = 1;
        for (const char *c = mount_at; *c != '\0'; c++) {
            skip += *c == '/' ? 1 : 0;
        }
    }
    char *const result = Memory_Alloc(strlen(path) + 1);
    size_t length = 0;
    const char *part = path;
    while (*part != '\0') {
        const size_t part_length = strcspn(part, "/\\");
        const bool is_empty =
            part_length == 0 || (part_length == 1 && part[0] == '.');
        if (!is_empty) {
            if (skip > 0) {
                skip--;
            } else {
                if (length > 0) {
                    result[length++] = '/';
                }
                memcpy(result + length, part, part_length);
                length += part_length;
            }
        }
        part += part_length;
        if (*part != '\0') {
            part++;
        }
    }
    result[length] = '\0';
    return result;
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

static RESULT M_ReadWhole(
    TRX_FILE *const file, const char *const path, char **const out_data,
    size_t *const out_size)
{
    const size_t size = File_Size(file);
    char *const data = Memory_Alloc(size + 1);
    const bool read = File_TryReadData(file, data, size);
    File_Close(file);
    if (!read) {
        Memory_Free(data);
        return FAIL("%s: could not be read", path);
    }
    data[size] = '\0';
    *out_data = data;
    *out_size = size;
    return OK;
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
    MUST(Vfs_CreateDirSource(path, false, &source));
    Vfs_MountSource(vfs, mount_at, source, priority);
    return OK;
}

RESULT Vfs_MountWritableDir(
    VFS *const vfs, const char *const mount_at, const char *const path,
    const int32_t priority)
{
    VFS_SOURCE *source;
    MUST(Vfs_CreateDirSource(path, true, &source));
    Vfs_MountSource(vfs, mount_at, source, priority);
    return OK;
}

RESULT Vfs_MountFile(
    VFS *const vfs, const char *const tree_path, const char *const path,
    const int32_t priority)
{
    VFS_SOURCE *source;
    MUST(Vfs_CreateFileSource(tree_path, path, &source));
    Vfs_MountSource(vfs, "", source, priority);
    return OK;
}

bool Vfs_ExistsFrom(const VFS *const vfs, const char *const path)
{
    char *normalized;
    if (!IGNORE(Vfs_NormalizePath(path, &normalized))) {
        return false;
    }
    const bool found = M_Find(vfs, normalized) != nullptr;
    Memory_Free(normalized);
    return found;
}

char *Vfs_FindExtFrom(
    const VFS *const vfs, const char *const path,
    const char *const *const extensions)
{
    if (Vfs_ExistsFrom(vfs, path)) {
        return Memory_DupStr(path);
    }
    const char *const dot = strrchr(path, '.');
    if (extensions == nullptr || dot == nullptr || strchr(dot, '/') != nullptr
        || strchr(dot, '\\') != nullptr) {
        return nullptr;
    }
    for (const char *const *ext = extensions; *ext != nullptr; ext++) {
        if (String_Equivalent(dot, *ext)) {
            continue;
        }
        char *const other =
            String_Format("%.*s%s", (int)(dot - path), path, *ext);
        if (Vfs_ExistsFrom(vfs, other)) {
            return other;
        }
        Memory_Free(other);
    }
    return nullptr;
}

char *Vfs_FindPrefixedFrom(
    const VFS *const vfs, const char *const path,
    const char *const *const prefixes, const char *const *const extensions)
{
    char *found = Vfs_FindExtFrom(vfs, path, extensions);
    for (int32_t i = 0;
         found == nullptr && prefixes != nullptr && prefixes[i] != nullptr;
         i++) {
        char *const prefixed = String_Format("%s%s", prefixes[i], path);
        found = Vfs_FindExtFrom(vfs, prefixed, extensions);
        Memory_Free(prefixed);
    }
    return found;
}

bool Vfs_IsWritableFrom(const VFS *const vfs, const char *const path)
{
    char *normalized;
    if (!IGNORE(Vfs_NormalizePath(path, &normalized))) {
        return false;
    }
    const bool writable = M_FindWritable(vfs, normalized) != nullptr;
    Memory_Free(normalized);
    return writable;
}

RESULT Vfs_OpenFrom(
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

RESULT Vfs_OpenInMemoryFrom(
    VFS *const vfs, const char *const path, TRX_FILE **const out_file)
{
    *out_file = nullptr;
    TRX_FILE *file = nullptr;
    MUST(Vfs_OpenFrom(vfs, path, &file));
    return Result_Prefix(File_IntoMemory(file, out_file), "%s", path);
}

char *Vfs_LocateFrom(const VFS *const vfs, const char *const path)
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

RESULT Vfs_GetMetaFrom(
    const VFS *const vfs, const char *const path, VFS_META *const out_meta)
{
    *out_meta = (VFS_META) {};
    char *normalized;
    MUST(Vfs_NormalizePath(path, &normalized));
    const M_MOUNT *const mount = M_Find(vfs, normalized);
    RESULT result;
    if (mount == nullptr) {
        result = M_NotFound(vfs, path, normalized);
    } else {
        result = Result_Prefix(
            mount->source->funcs->get_meta(
                mount->source, Vfs_PathBelow(normalized, mount->mount_at),
                out_meta),
            "%s", path);
    }
    Memory_Free(normalized);
    return result;
}

VFS_STAMP Vfs_GetStampFrom(const VFS *const vfs, const char *const path)
{
    VFS_META meta;
    if (!IGNORE(Vfs_GetMetaFrom(vfs, path, &meta))) {
        return (VFS_STAMP) {};
    }
    return (VFS_STAMP) {
        .size = meta.size,
        .stamp = meta.has_crc ? VFS_STAMP_CRC_FLAG | meta.crc : meta.mtime,
    };
}

VECTOR *Vfs_LocateAllFrom(const VFS *const vfs, const char *const path)
{
    char *normalized;
    if (!IGNORE(Vfs_NormalizePath(path, &normalized))) {
        return nullptr;
    }
    VECTOR *const result = Vector_Create(sizeof(char *));
    bool *const visited =
        Memory_Alloc((size_t)(vfs->mounts->count > 0 ? vfs->mounts->count : 1));
    for (int32_t next; (next = M_NextMount(vfs, visited)) != -1;) {
        visited[next] = true;
        const M_MOUNT *const mount = Vector_Get(vfs->mounts, next);
        const char *const below = Vfs_PathBelow(normalized, mount->mount_at);
        if (below == nullptr || mount->source->funcs->locate == nullptr
            || !mount->source->funcs->contains(mount->source, below)) {
            continue;
        }
        char *const located =
            mount->source->funcs->locate(mount->source, below);
        if (located != nullptr) {
            Vector_Add(result, &located);
        }
    }
    Memory_Free(visited);
    Memory_Free(normalized);
    return result;
}

VECTOR *Vfs_ListFrom(const VFS *const vfs, const char *const path)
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

RESULT Vfs_OpenWritableFrom(
    VFS *const vfs, const char *const path, const FILE_OPEN_MODE mode,
    TRX_FILE **const out_file)
{
    *out_file = nullptr;
    ASSERT(mode != FILE_OPEN_READ);
    char *normalized;
    MUST(Vfs_NormalizePath(path, &normalized));
    const M_MOUNT *const mount = M_FindWritable(vfs, normalized);
    RESULT result;
    if (mount == nullptr) {
        result = FAIL("%s: no writable folder is mounted there", path);
    } else {
        char *const spelled = M_SpelledBelow(path, mount->mount_at);
        result = Result_Prefix(
            mount->source->funcs->open_writable(
                mount->source, Vfs_PathBelow(normalized, mount->mount_at),
                spelled, mode, out_file),
            "%s", path);
        Memory_Free(spelled);
    }
    Memory_Free(normalized);
    return result;
}

RESULT Vfs_DeleteFrom(VFS *const vfs, const char *const path)
{
    char *normalized;
    MUST(Vfs_NormalizePath(path, &normalized));
    const M_MOUNT *const mount = M_FindWritableHolder(vfs, normalized);
    RESULT result;
    if (mount == nullptr) {
        result = FAIL("%s: no writable folder has it", path);
    } else {
        result = Result_Prefix(
            mount->source->funcs->delete(
                mount->source, Vfs_PathBelow(normalized, mount->mount_at)),
            "%s", path);
    }
    Memory_Free(normalized);
    return result;
}

RESULT Vfs_RenameFrom(
    VFS *const vfs, const char *const from, const char *const to)
{
    char *from_normalized;
    MUST(Vfs_NormalizePath(from, &from_normalized));
    char *to_normalized;
    const RESULT normalized = Vfs_NormalizePath(to, &to_normalized);
    if (!IS_OK(normalized)) {
        Memory_Free(from_normalized);
        return normalized;
    }
    const M_MOUNT *const mount = M_FindWritable(vfs, to_normalized);
    const char *const from_below = mount == nullptr
        ? nullptr
        : Vfs_PathBelow(from_normalized, mount->mount_at);
    RESULT result;
    if (from_below == nullptr
        || !mount->source->funcs->contains(mount->source, from_below)) {
        result = FAIL(
            "%s: cannot be renamed to %s, because they lie in different "
            "folders",
            from, to);
    } else {
        char *const spelled = M_SpelledBelow(to, mount->mount_at);
        result = Result_Prefix(
            mount->source->funcs->rename(
                mount->source, from_below,
                Vfs_PathBelow(to_normalized, mount->mount_at), spelled),
            "%s", from);
        Memory_Free(spelled);
    }
    Memory_Free(from_normalized);
    Memory_Free(to_normalized);
    return result;
}

RESULT Vfs_LoadFrom(
    VFS *const vfs, const char *const path, char **const out_data,
    size_t *const out_size)
{
    *out_data = nullptr;
    *out_size = 0;
    TRX_FILE *file = nullptr;
    MUST(Vfs_OpenFrom(vfs, path, &file));
    return M_ReadWhole(file, path, out_data, out_size);
}

RESULT Vfs_LoadAllFrom(
    VFS *const vfs, const char *const path, VECTOR **const out_layers)
{
    *out_layers = nullptr;
    char *normalized;
    MUST(Vfs_NormalizePath(path, &normalized));
    VECTOR *const layers = Vector_Create(sizeof(VFS_LAYER));
    bool *const visited =
        Memory_Alloc((size_t)(vfs->mounts->count > 0 ? vfs->mounts->count : 1));
    RESULT result = OK;
    for (int32_t next;
         IS_OK(result) && (next = M_NextMount(vfs, visited)) != -1;) {
        visited[next] = true;
        const M_MOUNT *const mount = Vector_Get(vfs->mounts, next);
        const char *const below = Vfs_PathBelow(normalized, mount->mount_at);
        if (below == nullptr
            || !mount->source->funcs->contains(mount->source, below)) {
            continue;
        }
        TRX_FILE *file = nullptr;
        VFS_LAYER layer = {
            .disk_path = mount->source->funcs->locate != nullptr
                ? mount->source->funcs->locate(mount->source, below)
                : nullptr,
        };
        result = Result_Prefix(
            mount->source->funcs->open(mount->source, below, &file), "%s",
            path);
        if (IS_OK(result)) {
            result = M_ReadWhole(file, path, &layer.data, &layer.size);
        }
        if (IS_OK(result)) {
            Vector_Add(layers, &layer);
        } else {
            Memory_Free(layer.disk_path);
        }
    }
    Memory_Free(visited);
    Memory_Free(normalized);
    if (!IS_OK(result)) {
        Vfs_FreeLayers(layers);
        return result;
    }
    *out_layers = layers;
    return OK;
}

void Vfs_FreeLayers(VECTOR *const layers)
{
    if (layers == nullptr) {
        return;
    }
    for (int32_t i = 0; i < layers->count; i++) {
        VFS_LAYER *const layer = Vector_Get(layers, i);
        Memory_Free(layer->data);
        Memory_Free(layer->disk_path);
    }
    Vector_Free(layers);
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

void Vfs_Refresh(VFS *const vfs)
{
    for (int32_t i = 0; i < vfs->mounts->count; i++) {
        M_MOUNT *const mount = Vector_Get(vfs->mounts, i);
        if (mount->source->funcs->refresh != nullptr) {
            mount->source->funcs->refresh(mount->source);
        }
    }
}

VFS *Vfs_GetGameTree(void)
{
    if (m_GameTree == nullptr) {
        m_GameTree = Vfs_Create();
    }
    return m_GameTree;
}

void Vfs_ClearGameTree(void)
{
    if (m_GameTree != nullptr) {
        Vfs_Destroy(m_GameTree);
        m_GameTree = nullptr;
    }
}

RESULT Vfs_Open(const char *const path, TRX_FILE **const out_file)
{
    return Vfs_OpenFrom(Vfs_GetGameTree(), path, out_file);
}

RESULT Vfs_OpenInMemory(const char *const path, TRX_FILE **const out_file)
{
    return Vfs_OpenInMemoryFrom(Vfs_GetGameTree(), path, out_file);
}

bool Vfs_Exists(const char *const path)
{
    return Vfs_ExistsFrom(Vfs_GetGameTree(), path);
}

char *Vfs_FindExt(const char *const path, const char *const *const extensions)
{
    return Vfs_FindExtFrom(Vfs_GetGameTree(), path, extensions);
}

char *Vfs_FindPrefixed(
    const char *const path, const char *const *const prefixes,
    const char *const *const extensions)
{
    return Vfs_FindPrefixedFrom(Vfs_GetGameTree(), path, prefixes, extensions);
}

bool Vfs_IsWritable(const char *const path)
{
    return Vfs_IsWritableFrom(Vfs_GetGameTree(), path);
}

char *Vfs_Locate(const char *const path)
{
    return Vfs_LocateFrom(Vfs_GetGameTree(), path);
}

RESULT Vfs_GetMeta(const char *const path, VFS_META *const out_meta)
{
    return Vfs_GetMetaFrom(Vfs_GetGameTree(), path, out_meta);
}

VFS_STAMP Vfs_GetStamp(const char *const path)
{
    return Vfs_GetStampFrom(Vfs_GetGameTree(), path);
}

VECTOR *Vfs_List(const char *const path)
{
    return Vfs_ListFrom(Vfs_GetGameTree(), path);
}

RESULT Vfs_OpenWritable(
    const char *const path, const FILE_OPEN_MODE mode,
    TRX_FILE **const out_file)
{
    return Vfs_OpenWritableFrom(Vfs_GetGameTree(), path, mode, out_file);
}

RESULT Vfs_Delete(const char *const path)
{
    return Vfs_DeleteFrom(Vfs_GetGameTree(), path);
}

RESULT Vfs_Rename(const char *const from, const char *const to)
{
    return Vfs_RenameFrom(Vfs_GetGameTree(), from, to);
}

RESULT Vfs_Load(
    const char *const path, char **const out_data, size_t *const out_size)
{
    return Vfs_LoadFrom(Vfs_GetGameTree(), path, out_data, out_size);
}

RESULT Vfs_LoadAll(const char *const path, VECTOR **const out_layers)
{
    return Vfs_LoadAllFrom(Vfs_GetGameTree(), path, out_layers);
}

void Vfs_LogMounts(const VFS *const vfs)
{
    bool *const visited =
        Memory_Alloc((size_t)(vfs->mounts->count > 0 ? vfs->mounts->count : 1));
    for (int32_t next; (next = M_NextMount(vfs, visited)) != -1;) {
        visited[next] = true;
        const M_MOUNT *const mount = Vector_Get(vfs->mounts, next);
        const bool writable = mount->source->funcs->open_writable != nullptr;
        LOG_INFO(
            "Mount /%s: %s (priority %d%s)", mount->mount_at,
            mount->source->name, mount->priority, writable ? ", writable" : "");
    }
    Memory_Free(visited);
}
