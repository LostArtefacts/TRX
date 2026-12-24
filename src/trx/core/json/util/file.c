#include <trx/core/json/util/file.h>

#include <trx/core/file.h>
#include <trx/core/json.h>
#include <trx/core/log.h>
#include <trx/core/memory.h>
#include <trx/core/vfs.h>

#include <string.h>

#define M_PARSE_FLAGS                                                          \
    (JSON_PARSE_FLAGS_ALLOW_JSON5 | JSON_PARSE_FLAGS_ALLOW_LOCATION_INFORMATION)

RESULT JSONFile_ReadFrom(
    VFS *const vfs, const char *const path, JSON_VALUE **const out_value)
{
    *out_value = nullptr;
    if (!Vfs_ExistsFrom(vfs, path)) {
        return OK;
    }

    char *file_data = nullptr;
    size_t file_size = 0;
    MUST(Vfs_LoadFrom(vfs, path, &file_data, &file_size));
    const RESULT result = JSONFile_Parse(path, file_data, file_size, out_value);
    Memory_Free(file_data);
    return result;
}

RESULT JSONFile_Parse(
    const char *const name, const char *const data, const size_t size,
    JSON_VALUE **const out_value)
{
    *out_value = nullptr;
    JSON_PARSE_RESULT pr;
    JSON_VALUE *const value =
        JSON_ParseEx(data, size, M_PARSE_FLAGS, nullptr, nullptr, &pr);
    if (value == nullptr) {
        return FAIL(
            "%s (line %zu, col %zu): %s", name, pr.error_line_no,
            pr.error_row_no, JSON_GetErrorDescription(pr.error));
    }

    *out_value = value;
    return OK;
}

RESULT JSONFile_Read(const char *const path, JSON_VALUE **const out_value)
{
    return JSONFile_ReadFrom(Vfs_GetGameTree(), path, out_value);
}

RESULT JSONFile_ReadRequired(
    const char *const path, JSON_VALUE **const out_value)
{
    MUST(JSONFile_Read(path, out_value));
    FAIL_IF(*out_value == nullptr, "%s: the file is not there", path);
    return OK;
}

RESULT JSONFile_Write(const char *path, JSON_VALUE *const value)
{
    RESULT result = OK;
    char *old_data = nullptr;
    size_t old_size = 0;
    if (Vfs_Exists(path)) {
        IGNORE(Vfs_Load(path, &old_data, &old_size));
    }

    size_t out_len;
    char *out_data = JSON_WritePretty(value, "  ", "\n", &out_len);

    if (old_data == nullptr || strcmp(old_data, out_data) != 0) {
        TRX_FILE *fp = nullptr;
        result = Vfs_OpenWritable(path, FILE_OPEN_WRITE, &fp);
        if (IS_OK(result)) {
            LOG_DEBUG("saving JSON to %s", path);
            File_WriteData(fp, out_data, out_len - 1); // w/o \0
            File_Close(fp);
        }
    }

    Memory_FreePointer(&old_data);
    Memory_FreePointer(&out_data);
    return result;
}
