// The files of the game. The assertions live in files.lua; this stands up the
// world they run against.

#include <harness/lua_surface.h>

static void M_PushFake(lua_State *const L)
{
}

int main(void)
{
    const LUA_SURFACE_TEST test = {
        .module = "files",
        .deps = { "path" },
        .tests = "trx/files",
        .push_fake = M_PushFake,
    };
    return LuaSurface_Run(&test);
}
