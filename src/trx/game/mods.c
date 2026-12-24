#include <trx/game/mods.h>

#include <trx/core/file.h>
#include <trx/core/filesystem.h>
#include <trx/core/log.h>
#include <trx/core/memory.h>
#include <trx/core/result.h>
#include <trx/core/strings.h>
#include <trx/core/vector.h>

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#define M_MAX_ENGINES 4
#define M_MAX_ARGS 8

typedef struct {
    char *name;
    char *path;
    bool is_zip;
    int32_t order;
} M_ENTRY;

typedef struct {
    char *key;
    char *value;
} M_ARG;

// One line of mod.txt, such as game(tr1). The verb and the arguments point
// into buffer.
typedef struct {
    char *buffer;
    char *verb;
    int32_t arg_count;
    M_ARG args[M_MAX_ARGS];
} M_CALL;

// What mod.txt says about its mod.
typedef struct {
    // A bit mask of the engine versions the mod is for, 0 for all.
    int32_t games;
} M_MANIFEST;

static int M_CompareEntries(const void *const a, const void *const b)
{
    const M_ENTRY *const entry_a = a;
    const M_ENTRY *const entry_b = b;
    const int result = strcmp(entry_a->name, entry_b->name);
    return result != 0 ? result : entry_a->order - entry_b->order;
}

static void M_FreeEntries(VECTOR *const entries)
{
    for (int32_t i = 0; i < entries->count; i++) {
        M_ENTRY *const entry = Vector_Get(entries, i);
        Memory_Free(entry->name);
        Memory_Free(entry->path);
    }
    Vector_Free(entries);
}

// Collects the folders and the zip archives of a mods folder, in name order.
static void M_ListEntries(const char *const dir, VECTOR *const entries)
{
    FS_DIR *const handle = FS_OpenDirectory(dir);
    if (handle == nullptr) {
        return;
    }
    VECTOR *const found = Vector_Create(sizeof(M_ENTRY));
    const char *name;
    while ((name = FS_ReadDirectory(handle)) != nullptr) {
        if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) {
            continue;
        }
        char *const path = String_Format("%s/%s", dir, name);
        const bool is_dir = FS_DirExists(path);
        const bool is_zip = !is_dir && String_EndsWith(name, ".zip");
        if (!is_dir && !is_zip) {
            Memory_Free(path);
            continue;
        }
        M_ENTRY entry = {
            .name = is_zip
                ? String_Format("%.*s", (int)(strlen(name) - 4), name)
                : Memory_DupStr(name),
            .path = path,
            .is_zip = is_zip,
        };
        Vector_Add(found, &entry);
    }
    FS_CloseDirectory(handle);
    qsort(
        Vector_GetData(found), found->count, sizeof(M_ENTRY), M_CompareEntries);
    for (int32_t i = 0; i < found->count; i++) {
        Vector_Add(entries, Vector_Get(found, i));
    }
    Vector_Free(found);
}

static RESULT M_MountEntry(
    VFS *const vfs, const M_ENTRY *const entry, const int32_t priority)
{
    return entry->is_zip ? Vfs_MountZip(vfs, "", entry->path, priority)
                         : Vfs_MountDir(vfs, "", entry->path, priority);
}

static char *M_SkipSpace(char *c)
{
    while (*c != '\0' && isspace((unsigned char)*c)) {
        c++;
    }
    return c;
}

// Reads a quoted string or a bare word at *cursor and moves the cursor past
// it. Stores in *out_end the position at which the token is to be ended once
// the whole line has been read, because a bare word is followed directly by
// the delimiter that the caller still has to see. Returns nullptr if there is
// neither.
static char *M_ReadToken(char **const cursor, char **const out_end)
{
    char *c = *cursor;
    if (*c == '"') {
        char *const start = ++c;
        char *out = start;
        while (*c != '\0' && *c != '"') {
            if (*c == '\\' && c[1] != '\0') {
                c++;
            }
            *out++ = *c++;
        }
        if (*c != '"') {
            return nullptr;
        }
        *out_end = out;
        *cursor = c + 1;
        return start;
    }
    char *const start = c;
    while (isalnum((unsigned char)*c) || *c == '_' || *c == '-' || *c == '.') {
        c++;
    }
    if (c == start) {
        return nullptr;
    }
    *out_end = c;
    *cursor = c;
    return start;
}

// Parses one line into out. Returns false for a blank line, a comment, or a
// line that is not a call.
static bool M_ParseCall(
    const char *const line, const size_t length, M_CALL *const out)
{
    *out = (M_CALL) { .buffer = String_Format("%.*s", (int)length, line) };
    char *ends[M_MAX_ARGS * 2 + 1];
    int32_t end_count = 0;
    char *c = M_SkipSpace(out->buffer);
    if (*c == '\0' || *c == '#') {
        goto fail;
    }
    out->verb = c;
    while (isalnum((unsigned char)*c) || *c == '_') {
        c++;
    }
    ends[end_count++] = c;
    if (c == out->verb) {
        goto fail;
    }
    c = M_SkipSpace(c);
    if (*c != '(') {
        goto fail;
    }
    c = M_SkipSpace(c + 1);
    while (*c != ')') {
        if (out->arg_count == M_MAX_ARGS) {
            goto fail;
        }
        M_ARG *const arg = &out->args[out->arg_count++];
        arg->value = M_ReadToken(&c, &ends[end_count]);
        if (arg->value == nullptr) {
            goto fail;
        }
        end_count++;
        c = M_SkipSpace(c);
        if (*c == '=') {
            arg->key = arg->value;
            c = M_SkipSpace(c + 1);
            arg->value = M_ReadToken(&c, &ends[end_count]);
            if (arg->value == nullptr) {
                goto fail;
            }
            end_count++;
            c = M_SkipSpace(c);
        }
        if (*c == ',') {
            c = M_SkipSpace(c + 1);
        } else if (*c != ')') {
            goto fail;
        }
    }
    for (int32_t i = 0; i < end_count; i++) {
        *ends[i] = '\0';
    }
    return true;

fail:
    Memory_FreePointer(&out->buffer);
    return false;
}

// Returns the positional argument at index, or nullptr if there is none.
static const char *M_GetArg(const M_CALL *const call, const int32_t index)
{
    int32_t position = 0;
    for (int32_t i = 0; i < call->arg_count; i++) {
        if (call->args[i].key == nullptr && position++ == index) {
            return call->args[i].value;
        }
    }
    return nullptr;
}

static void M_ApplyCall(const M_CALL *const call, M_MANIFEST *const manifest)
{
    if (strcmp(call->verb, "game") == 0) {
        const char *const name = M_GetArg(call, 0);
        if (name != nullptr && strlen(name) == 3 && strncmp(name, "tr", 2) == 0
            && name[2] >= '1' && name[2] <= '0' + M_MAX_ENGINES) {
            manifest->games |= 1 << (name[2] - '1');
        }
    }
}

// Reads mod.txt, one call per line. A call that this build does not know is
// left out, so that a mod written for a later build still loads.
static M_MANIFEST M_ReadManifest(const char *const text)
{
    M_MANIFEST manifest = {};
    const char *line = text;
    while (*line != '\0') {
        const char *const eol = strchr(line, '\n');
        const size_t length =
            eol != nullptr ? (size_t)(eol - line) : strlen(line);
        M_CALL call;
        if (M_ParseCall(line, length, &call)) {
            M_ApplyCall(&call, &manifest);
            Memory_Free(call.buffer);
        }
        line += length + (eol != nullptr ? 1 : 0);
    }
    return manifest;
}

static char *M_DescribeGames(const int32_t mask)
{
    if (mask == 0) {
        return Memory_DupStr("all games");
    }
    char *result = Memory_DupStr("");
    for (int32_t i = 0; i < M_MAX_ENGINES; i++) {
        if ((mask & (1 << i)) != 0) {
            char *const next = String_Format(
                "%s%s%s%d", result, result[0] != '\0' ? ", " : "", "tr", i + 1);
            Memory_Free(result);
            result = next;
        }
    }
    return result;
}

// Mounts the entry in a scratch VFS to read mod.txt, whether the entry is a
// folder or a zip archive. Returns false if there is no mod.txt.
static bool M_ReadModText(const M_ENTRY *const entry, char **const out_text)
{
    VFS *const scratch = Vfs_Create();
    bool found = false;
    if (Result_Absorb(M_MountEntry(scratch, entry, 0))
        && Vfs_ExistsFrom(scratch, "mod.txt")) {
        TRX_FILE *file = nullptr;
        if (Result_Absorb(Vfs_OpenInMemoryFrom(scratch, "mod.txt", &file))) {
            const size_t size = File_Size(file);
            char *const text = Memory_Alloc(size + 1);
            File_ReadData(file, text, size);
            File_Close(file);
            *out_text = text;
            found = true;
        }
    }
    Vfs_Destroy(scratch);
    return found;
}

int32_t GameMods_Mount(
    VFS *const vfs, const char *const *const mods_dirs, const int32_t count,
    const int32_t engine_version, const int32_t first_priority)
{
    VECTOR *const entries = Vector_Create(sizeof(M_ENTRY));
    for (int32_t i = 0; i < count; i++) {
        VECTOR *const own = Vector_Create(sizeof(M_ENTRY));
        M_ListEntries(mods_dirs[i], own);
        for (int32_t j = 0; j < own->count; j++) {
            M_ENTRY *const entry = Vector_Get(own, j);
            entry->order = entries->count;
            Vector_Add(entries, entry);
        }
        Vector_Free(own);
    }
    qsort(
        Vector_GetData(entries), entries->count, sizeof(M_ENTRY),
        M_CompareEntries);

    int32_t mounted = 0;
    for (int32_t i = 0; i < entries->count; i++) {
        const M_ENTRY *const entry = Vector_Get(entries, i);
        char *text = nullptr;
        if (!M_ReadModText(entry, &text)) {
            LOG_WARNING("%s has no mod.txt, so it is not a mod", entry->path);
            continue;
        }
        const M_MANIFEST manifest = M_ReadManifest(text);
        Memory_Free(text);
        char *const games = M_DescribeGames(manifest.games);
        const bool applies = manifest.games == 0
            || (manifest.games & (1 << (engine_version - 1))) != 0;
        if (applies
            && Result_Absorb(
                M_MountEntry(vfs, entry, first_priority + mounted))) {
            LOG_INFO(
                "Mod %s (%s) applies to %s", entry->name, entry->path, games);
            mounted++;
        } else if (!applies) {
            LOG_INFO("Mod %s is for %s only", entry->name, games);
        }
        Memory_Free(games);
    }
    M_FreeEntries(entries);
    return mounted;
}
