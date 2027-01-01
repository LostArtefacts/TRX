#include <harness/harness.h>

#include <trx/core/json.h>
#include <trx/core/json/util/read_io.h>
#include <trx/core/memory.h>

#include <string.h>

static JSON_VALUE *M_Parse(const char *const text)
{
    return JSON_Parse(text, strlen(text));
}

static char *M_Write(const JSON_VALUE *const value)
{
    size_t size = 0;
    return JSON_WriteMinified(value, &size);
}

TEST(the_log_keeps_the_keys_nothing_asked_for)
{
    JSON_VALUE *const root =
        M_Parse("{\"a\":1,\"b\":{\"c\":2},\"d\":3,\"e\":4}");
    JSON_READ_IO *const io = JSON_ReadIO_Create(root, 0, "test");
    JSON_ReadIO_StartKeyLog(io);
    CHECK(JSON_ReadIO_HasKey(io, "a"));
    CHECK(!JSON_ReadIO_HasKey(io, "missing"));
    int32_t value = 0;
    CHECK(IS_OK(JSON_READ(io, "d", &value)));
    CHECK(IS_OK(JSON_ReadIO_PushObject(io, "b")));
    CHECK(JSON_ReadIO_HasKey(io, "c"));
    CHECK(IS_OK(JSON_ReadIO_Pop(io)));
    JSON_VALUE *const unread = JSON_ReadIO_EndKeyLog(io);
    char *const written = M_Write(unread);
    CHECK_EQ_STR(written, "{\"e\":4}");
    Memory_Free(written);
    JSON_ValueFree(unread);
    JSON_ReadIO_Destroy(io);
    JSON_ValueFree(root);
}

TEST(the_log_gives_nothing_where_every_key_was_asked_for)
{
    JSON_VALUE *const root = M_Parse("{\"a\":1}");
    JSON_READ_IO *const io = JSON_ReadIO_Create(root, 0, "test");
    JSON_ReadIO_StartKeyLog(io);
    CHECK(JSON_ReadIO_HasKey(io, "a"));
    CHECK_NULL(JSON_ReadIO_EndKeyLog(io));
    JSON_ReadIO_Destroy(io);
    JSON_ValueFree(root);
}
