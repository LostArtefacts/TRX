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
// MUST(Vfs_OpenFrom(vfs, "game/images/title.webp", &file));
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

// The copy of a file that one source holds. data ends with a zero byte that
// size does not count. disk_path is nullptr for a source that keeps the file
// off disk.
typedef struct {
    char *data;
    size_t size;
    char *disk_path;
} VFS_LAYER;

// The size of a file, its modification time on disk in nanoseconds, and the
// CRC32 that a zip archive keeps for its entry. mtime is zero for a file that
// its source keeps off disk. has_crc is set only for a zip entry.
typedef struct {
    uint64_t size;
    uint64_t mtime;
    uint32_t crc;
    bool has_crc;
} VFS_META;

// Marks a stamp that holds a CRC32. The bit is above every modification
// time, so a CRC32 stamp never equals a modification time.
#define VFS_STAMP_CRC_FLAG ((uint64_t)1 << 63)

// The size of a file and a stamp that changes when its content changes. Each
// source reports either a modification time or a CRC32: a file on disk gives
// its modification time, and a zip entry gives its CRC32 with
// VFS_STAMP_CRC_FLAG set. A memory source keeps neither, so its stamp is zero;
// it serves the same bytes for as long as it exists.
typedef struct {
    uint64_t size;
    uint64_t stamp;
} VFS_STAMP;

// The functions a mounted source implements. Each receives a path that the
// VFS has normalized and made relative to the mount point, so a source only
// compares normalized paths. locate is nullptr in a source whose files have no
// path on disk. get_meta is mandatory; it reports failure when the source does
// not have the file. list returns the entries of the directory at path as a
// vector of VFS_ENTRY, which Vfs_FreeListing frees, or nullptr when the source
// has no directory there. refresh drops what the source has cached about its
// contents, and is nullptr in a source that caches nothing. close releases
// the source and everything it holds.
//
// open_writable, delete and rename are nullptr in a read-only source. A
// writable source receives, beside each normalized path it writes to, the same
// path as the caller spelled it, so that a new file or directory keeps the
// case the caller gave it.
typedef struct {
    bool (*contains)(const VFS_SOURCE *source, const char *path);
    RESULT (*open)(VFS_SOURCE *source, const char *path, TRX_FILE **out_file);
    char *(*locate)(const VFS_SOURCE *source, const char *path);
    RESULT (*get_meta)(
        const VFS_SOURCE *source, const char *path, VFS_META *out_meta);
    VECTOR *(*list)(const VFS_SOURCE *source, const char *path);
    void (*refresh)(VFS_SOURCE *source);
    void (*close)(VFS_SOURCE *source);
    RESULT (*open_writable)(
        VFS_SOURCE *source, const char *path, const char *spelled,
        FILE_OPEN_MODE mode, TRX_FILE **out_file);
    RESULT (*delete)(VFS_SOURCE *source, const char *path);
    RESULT (*rename)(
        VFS_SOURCE *source, const char *from, const char *to,
        const char *to_spelled);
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

// Logs the mounts of vfs, one line each, from the one that lookups prefer most
// to the one they prefer least.
void Vfs_LogMounts(const VFS *vfs);

// Mounts source over the paths below mount_at, or over every path when
// mount_at is "". The VFS takes ownership of the source and closes it in
// Vfs_Destroy.
void Vfs_MountSource(
    VFS *vfs, const char *mount_at, VFS_SOURCE *source, int32_t priority);

// Mounts the directory at path as Vfs_MountSource does. The directory is read
// lazily, one listing per subdirectory, and each listing is kept until
// Vfs_Refresh or Vfs_Destroy. Reports failure when path is not a directory.
RESULT Vfs_MountDir(
    VFS *vfs, const char *mount_at, const char *path, int32_t priority);

// Mounts the directory at path as Vfs_MountDir does, and lets the writing
// functions below write to it. A missing directory is made on the first
// write.
RESULT Vfs_MountWritableDir(
    VFS *vfs, const char *mount_at, const char *path, int32_t priority);

// Mounts the file at path so that it appears at tree_path, and nothing else.
// Reports failure when path is not a file.
RESULT Vfs_MountFile(
    VFS *vfs, const char *tree_path, const char *path, int32_t priority);

// Mounts the zip archive at path as Vfs_MountSource does. The archive root is
// the top of the archive, or the one top-level folder that holds mod.txt when
// the top has none; entries outside that folder are ignored. Stored and
// deflated files are read; a deflated file is unpacked in memory when it is
// opened, so large files such as video and music must be stored. Directory
// entries are ignored, and a name that appears twice resolves to the later
// one. Reports failure when path is not a readable zip archive, and for an
// encrypted or ZIP64 archive.
RESULT Vfs_MountZip(
    VFS *vfs, const char *mount_at, const char *path, int32_t priority);

// Returns whether a lookup of path finds a file.
bool Vfs_ExistsFrom(const VFS *vfs, const char *path);

// Returns path when a lookup finds a file there. Otherwise tries path with
// each of extensions, a list that ends with nullptr, in place of its own
// extension, and returns the first that a lookup finds. Returns nullptr on a
// miss. The result must be freed.
char *Vfs_FindExtFrom(
    const VFS *vfs, const char *path, const char *const *extensions);

// Returns Vfs_FindExtFrom of path when it finds a file. Otherwise tries each
// of prefixes, a list that ends with nullptr, in front of path, and returns
// the first match. Returns nullptr on a miss. The result must be freed.
char *Vfs_FindPrefixedFrom(
    const VFS *vfs, const char *path, const char *const *prefixes,
    const char *const *extensions);
// Returns whether a writable source is mounted over path, so that
// Vfs_OpenWritableFrom can write there.
bool Vfs_IsWritableFrom(const VFS *vfs, const char *path);
// Opens path for reading from the highest-priority source that has it.
// Reports failure when no source has it, naming the path and every source
// searched.
RESULT Vfs_OpenFrom(VFS *vfs, const char *path, TRX_FILE **out_file);

// As Vfs_OpenFrom, but reads the whole file into memory, so that the handle
// supports views and peeking.
RESULT Vfs_OpenInMemoryFrom(VFS *vfs, const char *path, TRX_FILE **out_file);

// Returns the disk path of the file that Vfs_OpenFrom would open, spelled as
// the disk spells it, or nullptr when no source has it or the source that has
// it keeps it off disk. The result must be freed.
char *Vfs_LocateFrom(const VFS *vfs, const char *path);

// Fills the size and the modification time of the file that Vfs_OpenFrom
// would open. Reports failure when no source has it, or when the source that
// has it cannot report them.
RESULT Vfs_GetMetaFrom(const VFS *vfs, const char *path, VFS_META *out_meta);

// Returns the stamp of the file that Vfs_OpenFrom would open, or a zero stamp
// when no source has it.
VFS_STAMP Vfs_GetStampFrom(const VFS *vfs, const char *path);

// Returns the disk path of the file at path in every source that has it and
// keeps it on disk, highest priority first. Each string and the vector must
// be freed. Returns nullptr for a path that names nothing.
VECTOR *Vfs_LocateAllFrom(const VFS *vfs, const char *path);

// Lists the directory at path over every source that has it, as a vector of
// VFS_ENTRY sorted by name, with each name once. An entry takes its kind from
// the highest-priority source that has it, and a mount point below path is
// listed as a directory. Returns nullptr when no source has a directory at
// path. Path "" lists the root.
VECTOR *Vfs_ListFrom(const VFS *vfs, const char *path);

// Opens path for writing in the highest-priority writable source mounted over
// it, whether or not that source has the file yet, and makes the directories
// that lead to it. mode is FILE_OPEN_WRITE, which empties the file, or
// FILE_OPEN_READ_WRITE, which keeps it. Reports failure when no writable
// source is mounted over path.
RESULT Vfs_OpenWritableFrom(
    VFS *vfs, const char *path, FILE_OPEN_MODE mode, TRX_FILE **out_file);

// Deletes the file at path from the highest-priority writable source that has
// it. Reports failure when no writable source has it.
RESULT Vfs_DeleteFrom(VFS *vfs, const char *path);

// Renames the file at from to to, replacing any file at to. Both paths must
// lie in the writable source that Vfs_OpenWritableFrom picks for to, and that
// source must have from.
RESULT Vfs_RenameFrom(VFS *vfs, const char *from, const char *to);

// Reads the whole file at path into *out_data, which the caller frees, and
// its size into *out_size. The data ends with a zero byte that the size does
// not count.
RESULT Vfs_LoadFrom(
    VFS *vfs, const char *path, char **out_data, size_t *out_size);

// Releases a listing that Vfs_ListFrom or a source's list function returned.
// Reads the file at path from every source that has it, highest priority
// first, into *out_layers, a vector of VFS_LAYER. A path that names nothing
// gives an empty vector. Release it with Vfs_FreeLayers.
RESULT Vfs_LoadAllFrom(VFS *vfs, const char *path, VECTOR **out_layers);

void Vfs_FreeLayers(VECTOR *layers);

void Vfs_FreeListing(VECTOR *entries);

// Drops what every source has cached about its contents, so that later
// lookups see files added or removed since.
void Vfs_Refresh(VFS *vfs);

// Returns the game tree: the one VFS that holds every game file. It is
// created empty on first use, and game/paths mounts the game layers into it.
VFS *Vfs_GetGameTree(void);

// Destroys the game tree. The next Vfs_GetGameTree creates an empty one.
void Vfs_ClearGameTree(void);

// Opens path for reading from the game tree. A file in a zip mount opens as
// well as a file in a folder.
RESULT Vfs_Open(const char *path, TRX_FILE **out_file);

// As Vfs_Open, but reads the whole file into memory.
RESULT Vfs_OpenInMemory(const char *path, TRX_FILE **out_file);

// Vfs_ExistsFrom, Vfs_FindExtFrom, Vfs_FindPrefixedFrom, Vfs_IsWritableFrom,
// Vfs_LocateFrom, Vfs_GetMetaFrom, Vfs_ListFrom, Vfs_OpenWritableFrom,
// Vfs_DeleteFrom, Vfs_RenameFrom, Vfs_LoadFrom and Vfs_LoadAllFrom on the game
// tree.
bool Vfs_Exists(const char *path);
char *Vfs_FindExt(const char *path, const char *const *extensions);
char *Vfs_FindPrefixed(
    const char *path, const char *const *prefixes,
    const char *const *extensions);
bool Vfs_IsWritable(const char *path);
char *Vfs_Locate(const char *path);
RESULT Vfs_GetMeta(const char *path, VFS_META *out_meta);
VFS_STAMP Vfs_GetStamp(const char *path);
VECTOR *Vfs_List(const char *path);
RESULT Vfs_OpenWritable(
    const char *path, FILE_OPEN_MODE mode, TRX_FILE **out_file);
RESULT Vfs_Delete(const char *path);
RESULT Vfs_Rename(const char *from, const char *to);
RESULT Vfs_Load(const char *path, char **out_data, size_t *out_size);
RESULT Vfs_LoadAll(const char *path, VECTOR **out_layers);
