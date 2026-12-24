#pragma once

#include <trx/core/result.h>
#include <trx/core/vfs.h>

#include <string.h>

// Normalizes path into *out_path, an owning string: '\' becomes '/', ASCII
// letters are lowercased, and repeated or leading '/' are dropped. Reports
// failure for a path with a ".." component or a drive letter, and leaves
// *out_path at nullptr.
RESULT Vfs_NormalizePath(const char *path, char **out_path);

// Returns the part of path below dir, both normalized, or nullptr when path
// does not lie below dir. Returns "" when path is dir, and path itself when
// dir is "".
static inline const char *Vfs_PathBelow(const char *path, const char *dir)
{
    const size_t length = strlen(dir);
    if (length == 0) {
        return path;
    }
    if (strncmp(path, dir, length) != 0) {
        return nullptr;
    }
    if (path[length] == '\0') {
        return path + length;
    }
    return path[length] == '/' ? path + length + 1 : nullptr;
}

// Builds the source that Vfs_MountDir or Vfs_MountWritableDir mounts. A
// writable source accepts a missing directory and makes it on the first
// write. Reports failure when path is not a directory, or for a writable
// source when path is a file.
RESULT Vfs_CreateDirSource(
    const char *path, bool writable, VFS_SOURCE **out_source);

// Builds the source that Vfs_MountFile mounts. Reports failure when path is
// not a file or tree_path is not a valid tree path.
RESULT Vfs_CreateFileSource(
    const char *tree_path, const char *path, VFS_SOURCE **out_source);
