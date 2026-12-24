#pragma once

#include <trx/core/file.h>
#include <trx/core/result.h>
#include <trx/core/vector.h>

#include <stdint.h>

// Virtual filesystem module.
// Mounts directories into one namespace, so that game files are opened by a
// path such as "game/images/title.webp" without knowing which directory holds
// them. Each source is mounted at a priority, and a lookup goes to the
// highest-priority source that has the file. Between sources mounted at the
// same priority, the one mounted later wins.
//
// Paths are read without regard to the case of ASCII letters, '\' is read as
// '/', and repeated or leading '/' and "." components are ignored, so
// "Game\\Images\\Title.webp" and "game/images/title.webp" name the same file. A
// path with a ".." component or a drive letter names nothing.
//
// Example:
// VFS *vfs = Vfs_Create();
// MUST(Vfs_MountDir(vfs, "", "/path/to/trx", 0));
// MUST(Vfs_MountDir(vfs, "game", "/path/to/trx/games/tr1", 1));
// TRX_FILE *file;
// MUST(Vfs_Open(vfs, "game/images/title.webp", &file));
// // use file
// File_Close(file);
// Vfs_Destroy(vfs);

typedef struct VFS VFS;
typedef struct VFS_SOURCE VFS_SOURCE;

// One entry of a directory listing. name is a single normalized path
// component.
typedef struct {
    char *name;
    bool is_dir;
} VFS_ENTRY;

// The functions a mounted source implements. Each receives a path that the
// VFS has normalized and made relative to the mount point, so a source only
// compares normalized paths. locate is nullptr in a source whose files have no
// path on disk. list returns the entries of the directory at path as a vector
// of VFS_ENTRY, which Vfs_FreeListing frees, or nullptr when the source has no
// directory there. close releases the source and everything it holds.
typedef struct {
    bool (*contains)(const VFS_SOURCE *source, const char *path);
    RESULT (*open)(VFS_SOURCE *source, const char *path, TRX_FILE **out_file);
    char *(*locate)(const VFS_SOURCE *source, const char *path);
    VECTOR *(*list)(const VFS_SOURCE *source, const char *path);
    void (*close)(VFS_SOURCE *source);
} VFS_SOURCE_FUNCS;

// The part that every source implementation shares. A source embeds it as its
// first member, so that the functions above can cast a VFS_SOURCE pointer back
// to the whole implementation.
struct VFS_SOURCE {
    const VFS_SOURCE_FUNCS *funcs;
    // Names the source in messages, such as the directory it reads.
    const char *name;
};

// Creates a VFS with nothing mounted.
VFS *Vfs_Create(void);

// Closes every mounted source and releases the VFS.
void Vfs_Destroy(VFS *vfs);

// Mounts source over the paths below mount_at, or over every path when
// mount_at is "". The VFS takes ownership of the source and closes it in
// Vfs_Destroy.
void Vfs_MountSource(
    VFS *vfs, const char *mount_at, VFS_SOURCE *source, int32_t priority);

// Mounts the directory at path as Vfs_MountSource does. The directory is read
// lazily, one listing per subdirectory, and each listing is kept until
// Vfs_Destroy. Reports failure when path is not a directory.
RESULT Vfs_MountDir(
    VFS *vfs, const char *mount_at, const char *path, int32_t priority);

// Returns whether a lookup of path finds a file.
bool Vfs_Exists(const VFS *vfs, const char *path);

// Opens path for reading from the highest-priority source that has it.
// Reports failure when no source has it, naming the path and every source
// searched.
RESULT Vfs_Open(VFS *vfs, const char *path, TRX_FILE **out_file);

// Returns the disk path of the file that Vfs_Open would open, spelled as the
// disk spells it, or nullptr when no source has it or the source that has it
// keeps it off disk. The result must be freed.
char *Vfs_Locate(const VFS *vfs, const char *path);

// Lists the directory at path over every source that has it, as a vector of
// VFS_ENTRY sorted by name, with each name once. An entry takes its kind from
// the highest-priority source that has it, and a mount point below path is
// listed as a directory. Returns nullptr when no source has a directory at
// path. Path "" lists the root.
VECTOR *Vfs_List(const VFS *vfs, const char *path);

// Releases a listing that Vfs_List or a source's list function returned.
void Vfs_FreeListing(VECTOR *entries);
