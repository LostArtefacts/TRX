#include <trx/game/game_strings/layers.h>

#include <trx/core/filesystem.h>
#include <trx/core/memory.h>
#include <trx/core/strings.h>
#include <trx/core/vfs.h>

#include <string.h>

#define M_BASE_LANG "en"

static bool M_GetLanguage(
    const char *const name, const char *const stem, const size_t stem_len,
    const char *const ext, char **const out_lang)
{
    const size_t name_len = strlen(name);
    const size_t ext_len = strlen(ext);
    if (name_len < stem_len + ext_len || strncmp(name, stem, stem_len) != 0
        || strcmp(name + name_len - ext_len, ext) != 0) {
        return false;
    }
    if (name_len == stem_len + ext_len) {
        *out_lang = Memory_DupStr(M_BASE_LANG);
        return true;
    }
    if (name[stem_len] != '-' || name_len == stem_len + ext_len + 1) {
        return false;
    }
    *out_lang = String_Format(
        "%.*s", (int32_t)(name_len - stem_len - ext_len - 1),
        name + stem_len + 1);
    return true;
}

static bool M_HasPath(const VECTOR *const paths, const char *const path)
{
    for (int32_t i = 0; paths != nullptr && i < paths->count; i++) {
        if (strcmp(*(char **)Vector_Get(paths, i), path) == 0) {
            return true;
        }
    }
    return false;
}

static VECTOR *M_LocateInGameDir(
    const char *const game_dir, const char *const name)
{
    if (game_dir == nullptr) {
        return nullptr;
    }
    char *const tree_path = String_Format("%s/%s", game_dir, name);
    VECTOR *const result = Vfs_LocateAllFrom(Vfs_GetGameTree(), tree_path);
    Memory_Free(tree_path);
    return result;
}

static void M_FreePaths(VECTOR *const paths)
{
    if (paths == nullptr) {
        return;
    }
    for (int32_t i = 0; i < paths->count; i++) {
        Memory_Free(*(char **)Vector_Get(paths, i));
    }
    Vector_Free(paths);
}

VECTOR *GameStringLayers_Find(
    const char *const path, const char *const game_dir)
{
    VECTOR *const result = Vector_Create(sizeof(GAME_STRING_LAYER_FILE));
    char *const dir = FS_GetParentDirectory(path);
    const char *const base = FS_GetBaseName(path);
    const char *const ext = strrchr(base, '.');
    if (ext == nullptr) {
        Memory_Free(dir);
        return result;
    }
    const size_t stem_len = (size_t)(ext - base);

    VECTOR *const entries = Vfs_List(dir != nullptr ? dir : "");
    for (int32_t i = 0; entries != nullptr && i < entries->count; i++) {
        const VFS_ENTRY *const entry = Vector_Get(entries, i);
        char *lang = nullptr;
        if (entry->is_dir
            || !M_GetLanguage(entry->name, base, stem_len, ext, &lang)) {
            continue;
        }
        char *const tree_path = dir != nullptr && !String_IsEmpty(dir)
            ? String_Format("%s/%s", dir, entry->name)
            : Memory_DupStr(entry->name);
        VECTOR *const own = M_LocateInGameDir(game_dir, entry->name);
        VECTOR *layers = nullptr;
        if (SHOULD(Vfs_LoadAll(tree_path, &layers))) {
            for (int32_t j = layers->count - 1; j >= 0; j--) {
                VFS_LAYER *const layer = Vector_Get(layers, j);
                const GAME_STRING_LAYER_FILE file = {
                    .lang = Memory_DupStr(lang),
                    .path = layer->disk_path != nullptr
                        ? layer->disk_path
                        : Memory_DupStr(tree_path),
                    .data = layer->data,
                    .size = layer->size,
                    .in_game_dir = layer->disk_path != nullptr
                        && M_HasPath(own, layer->disk_path),
                };
                layer->disk_path = nullptr;
                layer->data = nullptr;
                Vector_Add(result, &file);
            }
            Vfs_FreeLayers(layers);
        }
        M_FreePaths(own);
        Memory_Free(tree_path);
        Memory_Free(lang);
    }
    if (entries != nullptr) {
        Vfs_FreeListing(entries);
    }
    Memory_Free(dir);
    return result;
}

void GameStringLayers_Free(VECTOR *const files)
{
    for (int32_t i = 0; i < files->count; i++) {
        const GAME_STRING_LAYER_FILE *const file = Vector_Get(files, i);
        Memory_Free(file->lang);
        Memory_Free(file->path);
        Memory_Free(file->data);
    }
    Vector_Free(files);
}
