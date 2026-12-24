#include <trx/game/shell/tombstones.h>

#include <trx/core/filesystem.h>
#include <trx/core/hash.h>
#include <trx/core/json.h>
#include <trx/core/json/util/file.h>
#include <trx/core/log.h>
#include <trx/core/memory.h>
#include <trx/core/result.h>
#include <trx/core/vfs.h>
#include <trx/game/paths.h>

#include <stdlib.h>

#define M_TOMBSTONES_PATH MOUNT_CFG "/tombstones.json5"

static RESULT M_HashFile(const char *const path, uint64_t *const out_hash)
{
    AUTO_FREE char *data = nullptr;
    size_t size = 0;
    MUST(FS_Load(path, &data, &size));
    *out_hash = Hash_FNV1a64_Update(Hash_FNV1a64_Init(), data, size);
    return OK;
}

static bool M_IsShipped(const JSON_ARRAY *const hashes, const uint64_t hash)
{
    for (const JSON_ARRAY_ELEMENT *elem = hashes->start; elem != nullptr;
         elem = elem->next) {
        const char *const hex = JSON_ValueGetString(elem->value, nullptr);
        if (hex != nullptr && strtoull(hex, nullptr, 16) == hash) {
            return true;
        }
    }
    return false;
}

// Deletes the file at rel in dir when its hash is one of the shipped ones.
// Returns whether it deleted the file.
static bool M_Sweep(
    const VFS *const dir, const char *const rel, const JSON_ARRAY *const hashes)
{
    AUTO_FREE char *path = Vfs_LocateFrom(dir, rel);
    if (path == nullptr) {
        return false;
    }

    uint64_t hash = 0;
    if (!SHOULD(M_HashFile(path, &hash), "The obsolete file stays in place")) {
        return false;
    }
    if (!M_IsShipped(hashes, hash)) {
        LOG_WARNING(
            "%s is no longer part of TRX and has local changes, so it stays "
            "in place. Remove it if TRX misbehaves.",
            path);
        return false;
    }
    if (!SHOULD(FS_Delete(path), "The obsolete file stays in place")) {
        return false;
    }
    LOG_INFO("Removed obsolete file: %s", path);
    return true;
}

void Shell_SweepTombstones(void)
{
    const char *const ship_dir = GamePath_GetShipDir();
    VFS *const ship = Vfs_Create();
    JSON_VALUE *root = nullptr;
    const bool read = Result_Absorb(Vfs_MountDir(ship, "", ship_dir, 0))
        && SHOULD(JSONFile_ReadFrom(ship, M_TOMBSTONES_PATH, &root),
                  "Obsolete files stay in place");
    if (!read || root == nullptr) {
        Vfs_Destroy(ship);
        return;
    }

    bool removed = false;
    const JSON_OBJECT *const root_obj = JSON_ValueAsObject(root);
    for (const JSON_OBJECT_ELEMENT *elem = root_obj != nullptr ? root_obj->start
                                                               : nullptr;
         elem != nullptr; elem = elem->next) {
        const JSON_ARRAY *const hashes = JSON_ValueAsArray(elem->value);
        if (hashes == nullptr) {
            continue;
        }
        const char *const rel = elem->name->string;
        removed |= M_Sweep(ship, rel, hashes);
    }
    JSON_ValueFree(root);
    Vfs_Destroy(ship);

    if (removed) {
        GamePath_Refresh();
    }
}
