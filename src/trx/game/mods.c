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

typedef struct {
    // nullptr for the text that every other language falls back to.
    char *lang;
    char *text;
} M_TEXT;

typedef struct {
    char *name;
    bool default_value;
} M_OPTION;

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
    VECTOR *names;
    VECTOR *descriptions;
    VECTOR *options;
    // The names of the options that all have to be on for the mod to mount.
    VECTOR *conditions;
} M_MANIFEST;

typedef struct {
    char *id;
    M_MANIFEST manifest;
} M_MOD;

typedef struct {
    const M_MOD *mod;
    int32_t option;
    char *key;
} M_SETTING;

static VECTOR *m_Mods = nullptr;
static VECTOR *m_Settings = nullptr;
static GAME_MODS_SETTINGS_FUNC m_SettingsFunc = nullptr;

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

// Returns the keyword argument key, or nullptr if there is none.
static const char *M_GetKeyword(const M_CALL *const call, const char *const key)
{
    for (int32_t i = 0; i < call->arg_count; i++) {
        if (call->args[i].key != nullptr
            && strcmp(call->args[i].key, key) == 0) {
            return call->args[i].value;
        }
    }
    return nullptr;
}

static bool M_IsIdentifier(const char *const name)
{
    if (name == nullptr || *name == '\0') {
        return false;
    }
    for (const char *c = name; *c != '\0'; c++) {
        if (!islower((unsigned char)*c) && !isdigit((unsigned char)*c)
            && *c != '_') {
            return false;
        }
    }
    return true;
}

static void M_AddText(VECTOR *const texts, const M_CALL *const call)
{
    const char *const text = M_GetArg(call, 0);
    if (text == nullptr) {
        return;
    }
    const char *const lang = M_GetKeyword(call, "lang");
    const M_TEXT entry = {
        .lang = lang != nullptr ? Memory_DupStr(lang) : nullptr,
        .text = Memory_DupStr(text),
    };
    Vector_Add(texts, (void *)&entry);
}

static void M_AddOption(
    M_MANIFEST *const manifest, const M_CALL *const call,
    const char *const mod_name)
{
    const char *const name = M_GetArg(call, 0);
    const char *const default_text = M_GetKeyword(call, "default");
    M_OPTION option = {};
    if (!M_IsIdentifier(name)) {
        LOG_WARNING(
            "Mod %s: an option name takes lowercase letters, digits and "
            "underscores only",
            mod_name);
        return;
    }
    if (default_text != nullptr
        && !String_ParseBool(default_text, &option.default_value)) {
        LOG_WARNING(
            "Mod %s: the default of option %s is not true or false", mod_name,
            name);
        return;
    }
    option.name = Memory_DupStr(name);
    Vector_Add(manifest->options, &option);
}

static void M_ApplyCall(
    const M_CALL *const call, M_MANIFEST *const manifest,
    const char *const mod_name)
{
    if (strcmp(call->verb, "name") == 0) {
        M_AddText(manifest->names, call);
    } else if (strcmp(call->verb, "description") == 0) {
        M_AddText(manifest->descriptions, call);
    } else if (strcmp(call->verb, "option") == 0) {
        M_AddOption(manifest, call, mod_name);
    } else if (strcmp(call->verb, "when") == 0) {
        for (int32_t i = 0; M_GetArg(call, i) != nullptr; i++) {
            char *const name = Memory_DupStr(M_GetArg(call, i));
            Vector_Add(manifest->conditions, &name);
        }
    } else if (strcmp(call->verb, "game") == 0) {
        const char *const name = M_GetArg(call, 0);
        if (name != nullptr && strlen(name) == 3 && strncmp(name, "tr", 2) == 0
            && name[2] >= '1' && name[2] <= '0' + M_MAX_ENGINES) {
            manifest->games |= 1 << (name[2] - '1');
        }
    }
}

// Reads mod.txt, one call per line. A call that this build does not know is
// left out, so that a mod written for a later build still loads.
static M_MANIFEST M_ReadManifest(
    const char *const text, const char *const mod_name)
{
    M_MANIFEST manifest = {
        .names = Vector_Create(sizeof(M_TEXT)),
        .descriptions = Vector_Create(sizeof(M_TEXT)),
        .options = Vector_Create(sizeof(M_OPTION)),
        .conditions = Vector_Create(sizeof(char *)),
    };
    const char *line = text;
    while (*line != '\0') {
        const char *const eol = strchr(line, '\n');
        const size_t length =
            eol != nullptr ? (size_t)(eol - line) : strlen(line);
        M_CALL call;
        if (M_ParseCall(line, length, &call)) {
            M_ApplyCall(&call, &manifest, mod_name);
            Memory_Free(call.buffer);
        }
        line += length + (eol != nullptr ? 1 : 0);
    }
    return manifest;
}

static void M_FreeTexts(VECTOR *const texts)
{
    for (int32_t i = 0; i < texts->count; i++) {
        M_TEXT *const entry = Vector_Get(texts, i);
        Memory_Free(entry->lang);
        Memory_Free(entry->text);
    }
    Vector_Free(texts);
}

static void M_FreeManifest(M_MANIFEST *const manifest)
{
    M_FreeTexts(manifest->names);
    M_FreeTexts(manifest->descriptions);
    for (int32_t i = 0; i < manifest->options->count; i++) {
        M_OPTION *const option = Vector_Get(manifest->options, i);
        Memory_Free(option->name);
    }
    Vector_Free(manifest->options);
    for (int32_t i = 0; i < manifest->conditions->count; i++) {
        Memory_Free(*(char **)Vector_Get(manifest->conditions, i));
    }
    Vector_Free(manifest->conditions);
}

static void M_FreeMods(void)
{
    for (int32_t i = 0; m_Settings != nullptr && i < m_Settings->count; i++) {
        M_SETTING *const setting = Vector_Get(m_Settings, i);
        Memory_Free(setting->key);
    }
    for (int32_t i = 0; m_Mods != nullptr && i < m_Mods->count; i++) {
        M_MOD *const mod = *(M_MOD **)Vector_Get(m_Mods, i);
        Memory_Free(mod->id);
        M_FreeManifest(&mod->manifest);
        Memory_Free(mod);
    }
    if (m_Settings != nullptr) {
        Vector_Free(m_Settings);
        m_Settings = nullptr;
    }
    if (m_Mods != nullptr) {
        Vector_Free(m_Mods);
        m_Mods = nullptr;
    }
}

// Returns the text for the language with the code lang, such as en-gb: the
// text for that language, else the text for its base language, else the text
// with no language.
static const char *M_PickText(const VECTOR *const texts, const char *const lang)
{
    const char *fallback = nullptr;
    const char *base = nullptr;
    const size_t base_length = lang != nullptr ? strcspn(lang, "-_") : 0;
    for (int32_t i = 0; i < texts->count; i++) {
        const M_TEXT *const entry = Vector_Get(texts, i);
        if (entry->lang == nullptr) {
            fallback = fallback != nullptr ? fallback : entry->text;
        } else if (lang != nullptr && String_Equivalent(entry->lang, lang)) {
            return entry->text;
        } else if (
            lang != nullptr && strlen(entry->lang) == base_length
            && strncmp(entry->lang, lang, base_length) == 0) {
            base = base != nullptr ? base : entry->text;
        }
    }
    return base != nullptr ? base : fallback;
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

static const M_SETTING *M_FindSetting(
    const M_MOD *const mod, const char *const option_name)
{
    for (int32_t i = 0; i < m_Settings->count; i++) {
        const M_SETTING *const setting = Vector_Get(m_Settings, i);
        const M_OPTION *const option =
            Vector_Get(setting->mod->manifest.options, setting->option);
        if (setting->mod == mod && strcmp(option->name, option_name) == 0) {
            return setting;
        }
    }
    return nullptr;
}

// Returns whether every option that when(...) names is on.
static bool M_IsSwitchedOn(
    const M_MOD *const mod, const GAME_MOD_SETTING *const values)
{
    const VECTOR *const conditions = mod->manifest.conditions;
    for (int32_t i = 0; i < conditions->count; i++) {
        const char *const name = *(char **)Vector_Get(conditions, i);
        const M_SETTING *const setting = M_FindSetting(mod, name);
        if (setting == nullptr) {
            LOG_WARNING("Mod %s: when() names no option %s", mod->id, name);
            return false;
        }
        const int32_t index =
            (int32_t)(setting - (const M_SETTING *)Vector_GetData(m_Settings));
        if (!values[index].value) {
            return false;
        }
    }
    return true;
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

    M_FreeMods();
    m_Mods = Vector_Create(sizeof(M_MOD *));
    m_Settings = Vector_Create(sizeof(M_SETTING));
    VECTOR *const mod_entries = Vector_Create(sizeof(M_ENTRY *));
    for (int32_t i = 0; i < entries->count; i++) {
        M_ENTRY *const entry = Vector_Get(entries, i);
        char *text = nullptr;
        if (!M_ReadModText(entry, &text)) {
            LOG_WARNING("%s has no mod.txt, so it is not a mod", entry->path);
            continue;
        }
        M_MOD *const mod = Memory_Alloc(sizeof(M_MOD));
        mod->id = M_MakeId(entry->name);
        mod->manifest = M_ReadManifest(text, entry->name);
        Memory_Free(text);
        const int32_t games = mod->manifest.games;
        if (games != 0 && (games & (1 << (engine_version - 1))) == 0) {
            char *const described = M_DescribeGames(games);
            LOG_INFO("Mod %s is for %s only", entry->name, described);
            Memory_Free(described);
            Memory_Free(mod->id);
            M_FreeManifest(&mod->manifest);
            Memory_Free(mod);
            continue;
        }
        Vector_Add(m_Mods, &mod);
        Vector_Add(mod_entries, &entry);
        for (int32_t j = 0; j < mod->manifest.options->count; j++) {
            const M_OPTION *const option = Vector_Get(mod->manifest.options, j);
            const M_SETTING setting = {
                .mod = mod,
                .option = j,
                .key = String_Format("mods.%s_%s", mod->id, option->name),
            };
            Vector_Add(m_Settings, (void *)&setting);
        }
    }

    GAME_MOD_SETTING *const values = Memory_Alloc(
        sizeof(GAME_MOD_SETTING)
        * (m_Settings->count > 0 ? m_Settings->count : 1));
    for (int32_t i = 0; i < m_Settings->count; i++) {
        const M_SETTING *const setting = Vector_Get(m_Settings, i);
        const M_OPTION *const option =
            Vector_Get(setting->mod->manifest.options, setting->option);
        values[i] = (GAME_MOD_SETTING) {
            .key = setting->key,
            .default_value = option->default_value,
            .value = option->default_value,
        };
    }
    if (m_SettingsFunc != nullptr && m_Settings->count > 0) {
        m_SettingsFunc(values, m_Settings->count);
    }

    int32_t mounted = 0;
    for (int32_t i = 0; i < m_Mods->count; i++) {
        const M_MOD *const mod = *(M_MOD **)Vector_Get(m_Mods, i);
        const M_ENTRY *const entry = *(M_ENTRY **)Vector_Get(mod_entries, i);
        if (!M_IsSwitchedOn(mod, values)) {
            LOG_INFO("Mod %s is switched off in the settings", entry->name);
            continue;
        }
        if (Result_Absorb(M_MountEntry(vfs, entry, first_priority + mounted))) {
            char *const described = M_DescribeGames(mod->manifest.games);
            LOG_INFO(
                "Mod %s (%s) applies to %s", entry->name, entry->path,
                described);
            Memory_Free(described);
            mounted++;
        }
    }
    Memory_Free(values);
    Vector_Free(mod_entries);
    M_FreeEntries(entries);
    return mounted;
}

void GameMods_SetSettingsFunc(const GAME_MODS_SETTINGS_FUNC func)
{
    m_SettingsFunc = func;
}

int32_t GameMods_GetSettingCount(void)
{
    return m_Settings != nullptr ? m_Settings->count : 0;
}

const char *GameMods_GetSettingKey(const int32_t index)
{
    const M_SETTING *const setting = Vector_Get(m_Settings, index);
    return setting->key;
}

char *GameMods_GetSettingTitle(const int32_t index, const char *const lang)
{
    const M_SETTING *const setting = Vector_Get(m_Settings, index);
    const M_MANIFEST *const manifest = &setting->mod->manifest;
    const char *name = M_PickText(manifest->names, lang);
    if (name == nullptr) {
        name = setting->mod->id;
    }
    if (manifest->options->count == 1) {
        return Memory_DupStr(name);
    }
    const M_OPTION *const option =
        Vector_Get(manifest->options, setting->option);
    return String_Format("%s: %s", name, option->name);
}

const char *GameMods_GetSettingDescription(
    const int32_t index, const char *const lang)
{
    const M_SETTING *const setting = Vector_Get(m_Settings, index);
    return M_PickText(setting->mod->manifest.descriptions, lang);
}

void GameMods_Shutdown(void)
{
    M_FreeMods();
}
