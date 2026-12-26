#include <trx/core/memory.h>
#include <trx/core/vfs.h>

char *Vfs_FindExt(const char *const path, const char *const *const extensions)
{
    return Memory_DupStr(path);
}
