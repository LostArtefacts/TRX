#define _XOPEN_SOURCE 700

#include <harness/harness.h>

#include <trx/core/memory.h>
#include <trx/core/result.h>
#include <trx/core/strings.h>
#include <trx/core/vfs.h>
#include <trx/game/lua/common.h>
#include <trx/game/lua/events/manager.h>
#include <trx/game/lua/startup.h>
#include <trx/game/mods.h>

#include <ftw.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static char m_RunDir[] = "startup_run_XXXXXX";
static char m_Log[512];

static char *M_Path(const char *const rel)
{
    return String_Format("%s/%s", m_RunDir, rel);
}

static void M_Write(const char *const rel, const char *const content)
{
    char *const path = M_Path(rel);
    for (char *c = path + 1; *c != '\0'; c++) {
        if (*c == '/') {
            *c = '\0';
            mkdir(path, 0755);
            *c = '/';
        }
    }
    FILE *const fp = fopen(path, "wb");
    CHECK_NOT_NULL(fp);
    fputs(content, fp);
    fclose(fp);
    Memory_Free(path);
}

static int M_RemoveEntry(
    const char *const path, const struct stat *const sb, const int flag,
    struct FTW *const ftw)
{
    return remove(path);
}

static void M_Begin(void)
{
    CHECK_NOT_NULL(mkdtemp(m_RunDir));
    m_Log[0] = '\0';
}

static void M_End(void)
{
    GameMods_Shutdown();
    Vfs_ClearGameTree();
    nftw(m_RunDir, M_RemoveEntry, 16, FTW_DEPTH | FTW_PHYS);
    strcpy(m_RunDir, "startup_run_XXXXXX");
}

static void M_Mount(const int32_t count)
{
    VFS *const tree = Vfs_GetGameTree();
    char *const game = M_Path("game");
    CHECK(Result_Absorb(Vfs_MountDir(tree, "", game, 1)));
    Memory_Free(game);
    char *const mods = M_Path("mods");
    const char *const dirs[] = { mods };
    CHECK_EQ_INT(GameMods_Mount(tree, dirs, 1, 1, 2), count);
    Memory_Free(mods);
}

static int32_t M_FindById(const char *const id)
{
    for (int32_t i = 0; i < GameMods_GetCount(); i++) {
        if (strcmp(GameMods_GetId(i), id) == 0) {
            return i;
        }
    }
    return GAME_MOD_NONE;
}

bool LUA_FireEvent(const LUA_EVENT_TYPE ev)
{
    return true;
}

LUA_RESULT LUA_EvalFile(const char *const path)
{
    strcat(m_Log, "tree:");
    strcat(m_Log, path);
    strcat(m_Log, ";");
    if (strstr(path, "raise") != nullptr) {
        return (LUA_RESULT) {
            .code = LUA_ERRRUN,
            .message = String_Format("raised"),
        };
    }
    return (LUA_RESULT) { .code = LUA_OK, .message = nullptr };
}

LUA_RESULT LUA_EvalModScript(
    const char *const code, const size_t size, const char *const name,
    const char *const mod_id)
{
    strcat(m_Log, mod_id);
    strcat(m_Log, ":");
    strncat(m_Log, code, size);
    strcat(m_Log, ";");
    if (size == 5 && strncmp(code, "raise", size) == 0) {
        return (LUA_RESULT) {
            .code = LUA_ERRRUN,
            .message = String_Format("raised"),
        };
    }
    return (LUA_RESULT) { .code = LUA_OK, .message = nullptr };
}

void LUA_FreeResult(LUA_RESULT *const result)
{
    Memory_FreePointer(&result->message);
}

TEST(two_mods_with_a_script_of_the_same_name_both_run_with_their_own_mod)
{
    M_Begin();
    M_Write("game/lua/startup/own.lua", "");
    M_Write("mods/a/mod.txt", "");
    M_Write("mods/a/lua/startup/shared.lua", "from a");
    M_Write("mods/b/mod.txt", "");
    M_Write("mods/b/lua/startup/shared.lua", "from b");
    M_Mount(2);
    CHECK(Result_Absorb(LUA_RunStartupScripts()));
    CHECK_EQ_STR(m_Log, "tree:lua/startup/own.lua;a:from a;b:from b;");
    M_End();
}

TEST(a_mod_script_in_a_folder_runs_once_from_its_mod)
{
    M_Begin();
    M_Write("game/keep", "");
    M_Write("mods/a/mod.txt", "");
    M_Write("mods/a/lua/startup/dir/init.lua", "init");
    M_Write("mods/b/mod.txt", "");
    M_Mount(2);
    CHECK(Result_Absorb(LUA_RunStartupScripts()));
    CHECK_EQ_STR(m_Log, "a:init;");
    M_End();
}

TEST(a_failed_mod_script_skips_only_the_rest_of_its_mod)
{
    M_Begin();
    M_Write("game/keep", "");
    M_Write("mods/a/mod.txt", "");
    M_Write("mods/a/lua/startup/1.lua", "raise");
    M_Write("mods/a/lua/startup/2.lua", "after");
    M_Write("mods/b/mod.txt", "");
    M_Write("mods/b/lua/startup/1.lua", "from b");
    M_Mount(2);
    CHECK(Result_Absorb(LUA_RunStartupScripts()));
    CHECK_EQ_STR(m_Log, "a:raise;b:from b;");
    CHECK(GameMods_HasScriptFailed(0));
    CHECK(!GameMods_HasScriptFailed(1));
    CHECK(GameMods_IsEnabled(0));
    CHECK(GameMods_IsEnabled(1));
    M_End();
}

TEST(a_failed_game_script_stops_every_script_after_it)
{
    M_Begin();
    M_Write("game/lua/startup/raise.lua", "");
    M_Write("mods/a/mod.txt", "");
    M_Write("mods/a/lua/startup/1.lua", "from a");
    M_Write("mods/b/mod.txt", "");
    M_Mount(2);
    CHECK(!Result_Absorb(LUA_RunStartupScripts()));
    CHECK_EQ_STR(m_Log, "tree:lua/startup/raise.lua;");
    CHECK(!GameMods_HasScriptFailed(0));
    M_End();
}

TEST(a_failed_mod_script_skips_the_mods_that_require_the_mod)
{
    M_Begin();
    M_Write("game/keep", "");
    M_Write("mods/a/mod.txt", "");
    M_Write("mods/a/lua/startup/1.lua", "raise");
    M_Write("mods/b/mod.txt", "requires(a)\n");
    M_Write("mods/b/lua/startup/1.lua", "from b");
    M_Write("mods/c/mod.txt", "requires(b)\n");
    M_Write("mods/c/lua/startup/1.lua", "from c");
    M_Write("mods/d/mod.txt", "");
    M_Write("mods/d/lua/startup/1.lua", "from d");
    M_Mount(4);
    CHECK(Result_Absorb(LUA_RunStartupScripts()));
    CHECK_EQ_STR(m_Log, "a:raise;d:from d;");
    CHECK_EQ_STR(GameMods_GetMissing(M_FindById("c"))->id, "b");
    M_End();
}
