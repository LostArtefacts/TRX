// Exposes the d_type field values of readdir under strict C2x.
#define _DEFAULT_SOURCE

#include <trx/core/filesystem.h>

#include <trx/core/file.h>
#include <trx/core/filesystem/priv.h>
#include <trx/core/log.h>
#include <trx/core/memory.h>
#include <trx/core/strings.h>
#include <trx/core/utils.h>
#include <trx/debug.h>

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
    #include <direct.h>
    #include <io.h>
    #include <sys/stat.h>
    #define PATH_SEPARATOR "\\"
#else
    #include <sys/stat.h>
    #include <unistd.h>
    #define PATH_SEPARATOR "/"
#endif

#define M_NS_PER_SEC 1000000000

typedef struct {
#if defined(_WIN32)
    _WDIR *handle;
    char *name;
#else
    DIR *handle;
#endif
    char *path;
} M_DIR;

#if defined(_WIN32)
    #include <wchar.h>
    #include <stdlib.h>
    #include <string.h>
    #include <windows.h>

static wchar_t *M_UTF8ToWide(const char *const utf8_str)
{
    if (utf8_str == nullptr) {
        return nullptr;
    }
    const size_t len = strlen(utf8_str);
    const size_t wide_len =
        MultiByteToWideChar(CP_UTF8, 0, utf8_str, len, nullptr, 0);
    wchar_t *wide_str = Memory_Alloc((wide_len + 1) * sizeof(wchar_t));
    MultiByteToWideChar(CP_UTF8, 0, utf8_str, len, wide_str, wide_len);
    wide_str[wide_len] = L'\0';
    return wide_str;
}

static char *M_WideToUTF8(const wchar_t *const wide_str)
{
    if (wide_str == nullptr) {
        return nullptr;
    }
    const int32_t len = WideCharToMultiByte(
        CP_UTF8, 0, wide_str, -1, nullptr, 0, nullptr, nullptr);
    if (len <= 0) {
        return nullptr;
    }
    char *const utf8_str = Memory_Alloc(len);
    WideCharToMultiByte(
        CP_UTF8, 0, wide_str, -1, utf8_str, len, nullptr, nullptr);
    return utf8_str;
}

static FILE *M_UTF8Fopen(const char *path, const char *mode)
{
    if (path == nullptr || mode == nullptr) {
        return nullptr;
    }
    wchar_t *const wide_path = M_UTF8ToWide(path);
    wchar_t *const wide_mode = M_UTF8ToWide(mode);
    FILE *const file = _wfopen(wide_path, wide_mode);
    Memory_Free(wide_path);
    Memory_Free(wide_mode);
    return file;
}

#else
static FILE *M_UTF8Fopen(const char *path, const char *mode)
{
    if (path == nullptr || mode == nullptr) {
        return nullptr;
    }
    return fopen(path, mode);
}
#endif

static bool M_ExistsRaw(const char *path)
{
    if (path == nullptr) {
        return false;
    }
    FILE *fp = FS_PlatformFopen(path, "rb");
    if (fp) {
        fclose(fp);
        return true;
    }
    return false;
}

FILE *FS_PlatformFopen(const char *const path, const char *const mode)
{
    return M_UTF8Fopen(path, mode);
}

bool FS_IsAbsolute(const char *path)
{
    return path && (path[0] == '/' || strstr(path, ":\\"));
}

bool FS_IsRelative(const char *path)
{
    return path && !FS_IsAbsolute(path);
}

bool FS_DirExists(const char *path)
{
    if (path == nullptr) {
        return false;
    }
#if defined(_WIN32)
    wchar_t *const wide_path = M_UTF8ToWide(path);
    const DWORD attrs = GetFileAttributesW(wide_path);
    Memory_Free(wide_path);
    return attrs != INVALID_FILE_ATTRIBUTES
        && (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
#else
    DIR *dir = opendir(path);
    if (dir != nullptr) {
        closedir(dir);
        return true;
    }
    return false;
#endif
}

bool FS_Exists(const char *path)
{
    if (path == nullptr) {
        return false;
    }
    return M_ExistsRaw(path);
}

char *FS_GetCurrentDirectory(void)
{
#if defined(_WIN32)
    wchar_t *const wide_cwd = _wgetcwd(nullptr, 0);
    if (wide_cwd == nullptr) {
        return nullptr;
    }
    char *const cwd = M_WideToUTF8(wide_cwd);
    free(wide_cwd);
    return cwd;
#else
    char *const raw_cwd = getcwd(nullptr, 0);
    if (raw_cwd == nullptr) {
        return nullptr;
    }
    char *const cwd = Memory_DupStr(raw_cwd);
    free(raw_cwd);
    return cwd;
#endif
}

char *FS_GetParentDirectory(const char *path)
{
    if (path == nullptr) {
        return nullptr;
    }

    const char *const last_delim = MAX(strrchr(path, '/'), strrchr(path, '\\'));
    if (last_delim != nullptr) {
        return String_Format("%.*s", (int32_t)(last_delim - path), path);
    }

    return nullptr;
}

const char *FS_GetBaseName(const char *const path)
{
    if (path == nullptr) {
        return nullptr;
    }

    const char *const last_delim = MAX(strrchr(path, '/'), strrchr(path, '\\'));
    return last_delim != nullptr ? last_delim + 1 : path;
}

char *FS_GetStem(const char *const path)
{
    if (path == nullptr) {
        return nullptr;
    }

    const char *const name = FS_GetBaseName(path);
    const char *const dot = strrchr(name, '.');
    const size_t len = dot != nullptr ? (size_t)(dot - name) : strlen(name);
    return String_Format("%.*s", (int)len, name);
}

bool FS_GetMeta(
    const char *const path, uint64_t *const out_size, uint64_t *const out_mtime)
{
#if defined(_WIN32)
    wchar_t *wide_path = M_UTF8ToWide(path);
    if (wide_path == nullptr) {
        return false;
    }
    struct _stat64 st;
    const bool ok = _wstat64(wide_path, &st) == 0;
    Memory_FreePointer(&wide_path);
#else
    struct stat st;
    const bool ok = stat(path, &st) == 0;
#endif
    if (!ok) {
        return false;
    }

    if (out_size != nullptr) {
        *out_size = (uint64_t)st.st_size;
    }
    if (out_mtime != nullptr) {
#if defined(_WIN32)
        const int64_t sec = st.st_mtime;
        const int64_t nsec = 0;
#elif defined(__APPLE__)
        const int64_t sec = st.st_mtimespec.tv_sec;
        const int64_t nsec = st.st_mtimespec.tv_nsec;
#else
        const int64_t sec = st.st_mtim.tv_sec;
        const int64_t nsec = st.st_mtim.tv_nsec;
#endif
        *out_mtime =
            sec < 0 ? 0 : (uint64_t)sec * M_NS_PER_SEC + (uint64_t)nsec;
    }
    return true;
}

RESULT FS_Load(const char *path, char **output_data, size_t *output_size)
{
    ASSERT(output_data != nullptr);
    *output_data = nullptr;

    TRX_FILE *fp = nullptr;
    MUST(File_OpenPath(path, FILE_OPEN_READ, &fp));

    size_t data_size = File_Size(fp);
    char *data = Memory_Alloc(data_size + 1);
    File_ReadData(fp, data, data_size);
    if (File_Pos(fp) != data_size) {
        Memory_FreePointer(&data);
        File_Close(fp);
        return FAIL(
            "%s: the file ended after %zu of %zu bytes", path,
            (size_t)File_Pos(fp), data_size);
    }
    File_Close(fp);
    data[data_size] = '\0';

    *output_data = data;
    if (output_size != nullptr) {
        *output_size = data_size;
    }
    return OK;
}

RESULT FS_CreateDirectory(const char *path)
{
    FAIL_IF(path == nullptr, "no directory was named");
#if defined(_WIN32)
    wchar_t *const wide_path = M_UTF8ToWide(path);
    const bool made = _wmkdir(wide_path) == 0 || errno == EEXIST;
    Memory_Free(wide_path);
#else
    const bool made = mkdir(path, 0775) == 0 || errno == EEXIST;
#endif
    FAIL_IF(
        !made, "%s: the directory could not be made: %s", path,
        strerror(errno));
    return OK;
}

RESULT FS_Delete(const char *const path)
{
    FAIL_IF(path == nullptr, "no file was named");
#if defined(_WIN32)
    wchar_t *const wide_path = M_UTF8ToWide(path);
    const bool removed = _wremove(wide_path) == 0;
    Memory_Free(wide_path);
#else
    const bool removed = remove(path) == 0;
#endif
    FAIL_IF(
        !removed, "%s: the file could not be deleted: %s", path,
        strerror(errno));
    return OK;
}

RESULT FS_Move(const char *const from, const char *const to)
{
    FAIL_IF(from == nullptr || to == nullptr, "no file was named");
#if defined(_WIN32)
    wchar_t *const wide_from = M_UTF8ToWide(from);
    wchar_t *const wide_to = M_UTF8ToWide(to);
    const bool moved = _wrename(wide_from, wide_to) == 0;
    Memory_Free(wide_from);
    Memory_Free(wide_to);
#else
    const bool moved = rename(from, to) == 0;
#endif
    FAIL_IF(
        !moved, "%s: the file could not be moved to %s: %s", from, to,
        strerror(errno));
    return OK;
}

RESULT FS_DeleteDirectory(const char *const path)
{
    FAIL_IF(path == nullptr, "no directory was named");
#if defined(_WIN32)
    wchar_t *const wide_path = M_UTF8ToWide(path);
    const bool removed = _wrmdir(wide_path) == 0;
    Memory_Free(wide_path);
#else
    const bool removed = rmdir(path) == 0;
#endif
    FAIL_IF(
        !removed, "%s: the directory could not be deleted: %s", path,
        strerror(errno));
    return OK;
}

RESULT FS_EnsureParentDirectories(const char *path)
{
    ASSERT(path != nullptr);
    AUTO_FREE char *parent = FS_GetParentDirectory(path);
    if (parent == nullptr) {
        return OK;
    }
    // Only recurse/create if there is a distinct, non-empty parent
    if (parent[0] == '\0' || strcmp(parent, path) == 0
        || FS_DirExists(parent)) {
        return OK;
    }
    MUST(FS_EnsureParentDirectories(parent));
    return FS_CreateDirectory(parent);
}

FS_DIR *FS_OpenDirectory(const char *const path)
{
    ASSERT(path != nullptr);
#if defined(_WIN32)
    wchar_t *const wide_path = M_UTF8ToWide(path);
    _WDIR *const handle = _wopendir(wide_path);
    Memory_Free(wide_path);
#else
    DIR *const handle = opendir(path);
#endif
    if (handle == nullptr) {
        return nullptr;
    }
    M_DIR *const dir = Memory_Alloc(sizeof(M_DIR));
    dir->handle = handle;
    dir->path = Memory_DupStr(path);
    return (FS_DIR *)dir;
}

const char *FS_ReadDirectory(FS_DIR *const dir)
{
    return FS_ReadDirectoryEntry(dir, nullptr);
}

const char *FS_ReadDirectoryEntry(FS_DIR *const dir, bool *const out_is_dir)
{
    M_DIR *const handle = (M_DIR *)dir;
#if defined(_WIN32)
    Memory_FreePointer(&handle->name);
    const struct _wdirent *const cur_file = _wreaddir(handle->handle);
    if (cur_file == nullptr) {
        return nullptr;
    }
    handle->name = M_WideToUTF8(cur_file->d_name);
    const char *const name = handle->name;
    const bool known = false;
    const bool is_dir = false;
#else
    const struct dirent *const cur_file = readdir(handle->handle);
    if (cur_file == nullptr) {
        return nullptr;
    }
    const char *const name = cur_file->d_name;
    const bool known = cur_file->d_type == DT_DIR || cur_file->d_type == DT_REG;
    const bool is_dir = cur_file->d_type == DT_DIR;
#endif
    if (out_is_dir != nullptr) {
        if (known) {
            *out_is_dir = is_dir;
        } else {
            char *const full =
                String_Format("%s" PATH_SEPARATOR "%s", handle->path, name);
            *out_is_dir = FS_DirExists(full);
            Memory_Free(full);
        }
    }
    return name;
}

void FS_CloseDirectory(FS_DIR *const dir)
{
    ASSERT(dir != nullptr);
    M_DIR *const handle = (M_DIR *)dir;
#if defined(_WIN32)
    _wclosedir(handle->handle);
    Memory_FreePointer(&handle->name);
#else
    closedir(handle->handle);
#endif
    Memory_FreePointer(&handle->path);
    Memory_Free(handle);
}
