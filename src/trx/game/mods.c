#include <trx/game/mods.h>

#include <trx/core/file.h>
#include <trx/core/filesystem.h>
#include <trx/core/log.h>
#include <trx/core/memory.h>
#include <trx/core/result.h>
#include <trx/core/strings.h>
#include <trx/core/vector.h>
#include <trx/game/game_strings/text.h>
#include <trx/game/paths.h>

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#define M_MAX_ENGINES 4
#define M_MAX_ARGS 8

typedef struct {
    char *name;
    char *path;
    bool is_zip;
    // The position of the entry among the entries of every mods folder, in
    // folder order and then in name order. Of two mods with the same id, the
    // mod with the higher order wins and the other is left out.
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
    // The settings tab of the switch, or nullptr for the mods tab.
    char *tab;
    // The setting that the switch sits below, or nullptr.
    char *after;
    // The key that an older release saved the switch under, or nullptr.
    char *old_key;
    bool has_switch;
} M_MANIFEST;

typedef struct {
    char *id;
    char *setting_key;
    // The folder or archive of the mod. Its order decides which of two mods
    // with the same id wins.
    M_ENTRY entry;
    M_MANIFEST manifest;
    bool enabled;
    bool script_failed;
    // The mod alone, or nullptr while it is switched off.
    VFS *vfs;
} M_MOD;

static VECTOR *m_Mods = nullptr;
static GAME_MODS_SETTINGS_FUNC m_SettingsFunc = nullptr;

// Orders the entries of one mods folder by name, with a zip archive before a
// folder of the same name. No two entries of one folder compare equal.
static int M_CompareListed(const void *const a, const void *const b)
{
    const M_ENTRY *const entry_a = a;
    const M_ENTRY *const entry_b = b;
    const int result = strcmp(entry_a->name, entry_b->name);
    if (result != 0) {
        return result;
    }
    return entry_a->is_zip == entry_b->is_zip ? 0 : entry_a->is_zip ? -1 : 1;
}

// Orders the entries of every mods folder by name, then by order.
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
        Vector_GetData(found), found->count, sizeof(M_ENTRY), M_CompareListed);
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
    } else if (strcmp(call->verb, "setting") == 0) {
        for (int32_t i = 0; i < call->arg_count; i++) {
            const M_ARG *const arg = &call->args[i];
            if (arg->key == nullptr) {
                continue;
            }
            char **target = nullptr;
            if (strcmp(arg->key, "switch") == 0) {
                if (strcmp(arg->value, "no") == 0) {
                    manifest->has_switch = false;
                } else if (strcmp(arg->value, "yes") == 0) {
                    manifest->has_switch = true;
                }
            } else if (strcmp(arg->key, "tab") == 0) {
                target = &manifest->tab;
            } else if (strcmp(arg->key, "after") == 0) {
                target = &manifest->after;
            } else if (strcmp(arg->key, "old") == 0) {
                target = &manifest->old_key;
            }
            if (target != nullptr) {
                Memory_FreePointer(target);
                *target = Memory_DupStr(arg->value);
            }
        }
    }
}

// Reads mod.txt, one call per line. A call that this build does not know is
// left out, so that a mod written for a later build still loads.
static M_MANIFEST M_ReadManifest(const char *const text)
{
    M_MANIFEST manifest = { .has_switch = true };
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

static void M_FreeMod(M_MOD *const mod)
{
    Memory_Free(mod->id);
    Memory_Free(mod->setting_key);
    Memory_Free(mod->manifest.tab);
    Memory_Free(mod->manifest.after);
    Memory_Free(mod->manifest.old_key);
    Memory_Free(mod->entry.name);
    Memory_Free(mod->entry.path);
    if (mod->vfs != nullptr) {
        Vfs_Destroy(mod->vfs);
    }
    Memory_Free(mod);
}

static M_MOD *M_GetMod(const int32_t index)
{
    return *(M_MOD **)Vector_Get(m_Mods, index);
}

static int32_t M_FindMod(const char *const id)
{
    for (int32_t i = 0; i < m_Mods->count; i++) {
        if (strcmp(M_GetMod(i)->id, id) == 0) {
            return i;
        }
    }
    return -1;
}

static void M_FreeMods(void)
{
    for (int32_t i = 0; m_Mods != nullptr && i < m_Mods->count; i++) {
        M_FreeMod(M_GetMod(i));
    }
    if (m_Mods != nullptr) {
        Vector_Free(m_Mods);
        m_Mods = nullptr;
    }
}

// Returns the mod's name as the settings key takes it: lowercase letters,
// digits and underscores.
static char *M_MakeId(const char *const name)
{
    char *const id = Memory_DupStr(name);
    for (char *c = id; *c != '\0'; c++) {
        *c =
            isalnum((unsigned char)*c) ? (char)tolower((unsigned char)*c) : '_';
    }
    return id;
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

// Returns a field of the setting with key in one strings file of the mod, for
// the caller to free, or nullptr if the file gives none.
static char *M_ReadSettingText(
    VFS *const vfs, const char *const path, const char *const key,
    const char *const field)
{
    TRX_FILE *file = nullptr;
    if (!Vfs_ExistsFrom(vfs, path)
        || !Result_Absorb(Vfs_OpenInMemoryFrom(vfs, path, &file))) {
        return nullptr;
    }
    const size_t size = File_Size(file);
    char *const data = Memory_Alloc(size + 1);
    File_ReadData(file, data, size);
    File_Close(file);
    char *const entry_key = String_Format("settings/%s/%s", key, field);
    char *const result = GS_Text_GetValue(data, size, entry_key);
    Memory_Free(entry_key);
    Memory_Free(data);
    return result;
}

// Returns a field of the switch of the mod in the language with the code
// lang, such as en-gb, for the caller to free: from the strings file for that
// language, else for its base language, else from cfg/strings.txt. Reads the
// files of the mod itself, so that a mod that is switched off still has a
// name.
static char *M_ReadSwitchText(
    const M_MOD *const mod, const char *const lang, const char *const field)
{
    VFS *const scratch = Vfs_Create();
    char *result = nullptr;
    if (Result_Absorb(M_MountEntry(scratch, &mod->entry, 0))) {
        if (lang != nullptr) {
            char *const path = String_Format(MOUNT_CFG "/strings-%s.txt", lang);
            result = M_ReadSettingText(scratch, path, mod->setting_key, field);
            Memory_Free(path);
        }
        const size_t base_length = lang != nullptr ? strcspn(lang, "-_") : 0;
        if (result == nullptr && lang != nullptr && lang[base_length] != '\0') {
            char *const path = String_Format(
                MOUNT_CFG "/strings-%.*s.txt", (int)base_length, lang);
            result = M_ReadSettingText(scratch, path, mod->setting_key, field);
            Memory_Free(path);
        }
        if (result == nullptr) {
            result = M_ReadSettingText(
                scratch, MOUNT_CFG "/strings.txt", mod->setting_key, field);
        }
    }
    Vfs_Destroy(scratch);
    return result;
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

    M_FreeMods();
    m_Mods = Vector_Create(sizeof(M_MOD *));
    for (int32_t i = 0; i < entries->count; i++) {
        M_ENTRY *const entry = Vector_Get(entries, i);
        char *text = nullptr;
        if (!M_ReadModText(entry, &text)) {
            LOG_WARNING("%s has no mod.txt, so it is not a mod", entry->path);
            continue;
        }
        M_MOD *const mod = Memory_Alloc(sizeof(M_MOD));
        mod->id = M_MakeId(entry->name);
        mod->entry = (M_ENTRY) {
            .name = Memory_DupStr(entry->name),
            .path = Memory_DupStr(entry->path),
            .is_zip = entry->is_zip,
            .order = entry->order,
        };
        mod->manifest = M_ReadManifest(text);
        Memory_Free(text);
        if (mod->manifest.has_switch) {
            mod->setting_key = String_Format("mods.%s.enabled", mod->id);
        }
        const int32_t same = M_FindMod(mod->id);
        if (same != -1) {
            M_MOD *const same_mod = M_GetMod(same);
            const bool replaces = mod->entry.order > same_mod->entry.order;
            const M_MOD *const kept = replaces ? mod : same_mod;
            M_MOD *const dropped = replaces ? same_mod : mod;
            LOG_WARNING(
                "Mod %s (%s) wins over mod %s (%s), which has the same id",
                kept->entry.name, kept->entry.path, dropped->entry.name,
                dropped->entry.path);
            M_FreeMod(dropped);
            if (!replaces) {
                continue;
            }
            Vector_RemoveAt(m_Mods, same);
        }
        Vector_Add(m_Mods, &mod);
    }
    for (int32_t i = 0; i < m_Mods->count;) {
        M_MOD *const mod = M_GetMod(i);
        const int32_t games = mod->manifest.games;
        if (games != 0 && (games & (1 << (engine_version - 1))) == 0) {
            char *const described = M_DescribeGames(games);
            LOG_INFO("Mod %s is for %s only", mod->entry.name, described);
            Memory_Free(described);
            M_FreeMod(mod);
            Vector_RemoveAt(m_Mods, i);
            continue;
        }
        i++;
    }

    GAME_MOD_SETTING *const values = Memory_Alloc(
        sizeof(GAME_MOD_SETTING) * (m_Mods->count > 0 ? m_Mods->count : 1));
    int32_t value_count = 0;
    for (int32_t i = 0; i < m_Mods->count; i++) {
        const M_MOD *const mod = M_GetMod(i);
        if (mod->setting_key != nullptr) {
            values[value_count++] = (GAME_MOD_SETTING) {
                .key = mod->setting_key,
                .old_key = mod->manifest.old_key,
                .value = true,
            };
        }
    }
    if (m_SettingsFunc != nullptr && value_count > 0) {
        m_SettingsFunc(values, value_count);
    }

    int32_t mounted = 0;
    int32_t value_index = 0;
    for (int32_t i = 0; i < m_Mods->count; i++) {
        M_MOD *const mod = M_GetMod(i);
        const M_ENTRY *const entry = &mod->entry;
        const bool switched_on =
            mod->setting_key == nullptr || values[value_index++].value;
        if (!switched_on) {
            LOG_INFO("Mod %s is switched off in the settings", entry->name);
            continue;
        }
        if (Result_Absorb(M_MountEntry(vfs, entry, first_priority + mounted))) {
            char *const described = M_DescribeGames(mod->manifest.games);
            LOG_INFO(
                "Mod %s (%s) applies to %s", entry->name, entry->path,
                described);
            Memory_Free(described);
            mod->enabled = true;
            mod->vfs = Vfs_Create();
            if (!Result_Absorb(M_MountEntry(mod->vfs, entry, 0))) {
                Vfs_Destroy(mod->vfs);
                mod->vfs = nullptr;
            }
            mounted++;
        }
    }
    Memory_Free(values);
    M_FreeEntries(entries);
    return mounted;
}

void GameMods_SetSettingsFunc(const GAME_MODS_SETTINGS_FUNC func)
{
    m_SettingsFunc = func;
}

int32_t GameMods_GetCount(void)
{
    return m_Mods != nullptr ? m_Mods->count : 0;
}

const char *GameMods_GetId(const int32_t index)
{
    const M_MOD *const mod = M_GetMod(index);
    return mod->id;
}

const char *GameMods_GetSettingKey(const int32_t index)
{
    const M_MOD *const mod = M_GetMod(index);
    return mod->setting_key;
}

bool GameMods_HasSwitch(const int32_t index)
{
    const M_MOD *const mod = M_GetMod(index);
    return mod->manifest.has_switch;
}

const char *GameMods_GetTab(const int32_t index)
{
    const M_MOD *const mod = M_GetMod(index);
    return mod->manifest.tab != nullptr ? mod->manifest.tab : "gameplay_mods";
}

const char *GameMods_GetAfter(const int32_t index)
{
    const M_MOD *const mod = M_GetMod(index);
    return mod->manifest.after;
}

void GameMods_MarkScriptFailed(const int32_t index)
{
    M_MOD *const mod = *(M_MOD **)Vector_Get(m_Mods, index);
    mod->script_failed = true;
}

bool GameMods_HasScriptFailed(const int32_t index)
{
    const M_MOD *const mod = *(M_MOD **)Vector_Get(m_Mods, index);
    return mod->script_failed;
}

bool GameMods_IsEnabled(const int32_t index)
{
    const M_MOD *const mod = M_GetMod(index);
    return mod->enabled;
}

VFS *GameMods_GetVfs(const int32_t index)
{
    const M_MOD *const mod = M_GetMod(index);
    return mod->vfs;
}

char *GameMods_GetName(const int32_t index, const char *const lang)
{
    const M_MOD *const mod = M_GetMod(index);
    char *const name = M_ReadSwitchText(mod, lang, "title");
    return name != nullptr ? name : Memory_DupStr(mod->id);
}

char *GameMods_GetDescription(const int32_t index, const char *const lang)
{
    const M_MOD *const mod = M_GetMod(index);
    return M_ReadSwitchText(mod, lang, "description");
}

void GameMods_Shutdown(void)
{
    M_FreeMods();
}
