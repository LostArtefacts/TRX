#pragma once

#include <trx/core/vfs.h>

#include <stddef.h>

// One file of a source in memory. path is a normalized path below the mount
// point.
typedef struct {
    const char *path;
    const char *data;
    size_t size;
} VFS_MEMORY_FILE;

// Builds a source that serves files from memory. The files must outlive the
// source. The source has no disk path for any file.
VFS_SOURCE *Vfs_CreateMemorySource(const VFS_MEMORY_FILE *files, size_t count);
