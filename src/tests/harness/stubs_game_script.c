// The game tree that require() and LUA_RunGameScript reach for. Standing the
// real one up would bring the path policy with it, so the one here looks in a
// single directory per source that a test points it at.

#include <harness/stubs_game_script.h>

#include <trx/core/file.h>
#include <trx/core/memory.h>
#include <trx/core/strings.h>
#include <trx/game/lua/startup.h>
#include <trx/game/paths.h>

#include <ctype.h>
#include <stdio.h>
#include <string.h>

struct TRX_FILE {
    char *data;
    size_t size;
};

static const char *m_ScriptDirs[FAKE_SCRIPT_NUMBER_OF] = {};
static const char *m_OwnDir = nullptr;
static const char *const m_DefaultChain[] = { "tr1" };
static const char *const *m_Chain = m_DefaultChain;
static int32_t m_ChainCount = 1;

// Returns the disk path that a tree path of a fake source stands for, or the
// path itself, which then names a file on disk.
static const char *M_ToDisk(const char *const path)
{
    static char disk[512];
    const struct {
        const char *prefix;
        FAKE_SCRIPT_SOURCE source;
    } roots[] = {
        { "lua/common/", FAKE_SCRIPT_COMMON_MODULE },
        { "scripts/", FAKE_SCRIPT_ENGINE_SCRIPT },
        { MOUNT_GAMES "/", FAKE_SCRIPT_GAME_MODULE },
    };
    for (size_t i = 0; i < sizeof(roots) / sizeof(roots[0]); i++) {
        const size_t len = strlen(roots[i].prefix);
        if (strncmp(path, roots[i].prefix, len) != 0) {
            continue;
        }
        const char *const dir = m_ScriptDirs[roots[i].source];
        if (dir == nullptr) {
            return path;
        }
        snprintf(disk, sizeof(disk), "%s/%s", dir, path + len);
        return disk;
    }
    return path;
}

void FakeGameScript_SetScriptDir(
    const FAKE_SCRIPT_SOURCE source, const char *const dir)
{
    m_ScriptDirs[source] = dir;
}

void FakeGameScript_SetGameChain(
    const char *const *const chain, const int32_t count)
{
    m_Chain = chain != nullptr ? chain : m_DefaultChain;
    m_ChainCount = chain != nullptr ? count : 1;
}

void FakeGameScript_SetOwnDir(const char *const dir)
{
    m_OwnDir = dir;
}

__attribute__((weak)) bool String_Equivalent(
    const char *const a, const char *const b)
{
    size_t i = 0;
    while (a[i] != '\0'
           && tolower((unsigned char)a[i]) == tolower((unsigned char)b[i])) {
        i++;
    }
    return tolower((unsigned char)a[i]) == tolower((unsigned char)b[i]);
}

const char *LUA_GetStartupScriptDir(void)
{
    return m_OwnDir;
}

bool Vfs_Exists(const char *const path)
{
    FILE *const fp = fopen(M_ToDisk(path), "rb");
    if (fp == nullptr) {
        return false;
    }
    fclose(fp);
    return true;
}

RESULT Vfs_OpenInMemory(const char *const path, TRX_FILE **const out_file)
{
    *out_file = nullptr;
    FILE *const fp = fopen(M_ToDisk(path), "rb");
    FAIL_IF(fp == nullptr, "%s: the file could not be opened", path);
    fseek(fp, 0, SEEK_END);
    const long size = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    TRX_FILE *const file = Memory_Alloc(sizeof(TRX_FILE));
    file->data = Memory_Alloc((size_t)size + 1);
    file->size = fread(file->data, 1, (size_t)size, fp);
    fclose(fp);
    *out_file = file;
    return OK;
}

const char *File_PeekBytes(const TRX_FILE *const file, size_t *const size)
{
    *size = file->size;
    return file->data;
}

TRX_FILE *FakeGameScript_NewFile(const char *const text)
{
    TRX_FILE *const file = Memory_Alloc(sizeof(TRX_FILE));
    file->data = Memory_DupStr(text);
    file->size = strlen(text);
    return file;
}

size_t File_Size(const TRX_FILE *const file)
{
    return file->size;
}

void File_ReadData(TRX_FILE *const file, void *const data, const size_t size)
{
    memcpy(data, file->data, size < file->size ? size : file->size);
}

void File_Close(TRX_FILE *const file)
{
    Memory_Free(file->data);
    Memory_Free(file);
}

const char *const *GamePath_GetGameChain(int32_t *const count)
{
    *count = m_ChainCount;
    return m_Chain;
}
