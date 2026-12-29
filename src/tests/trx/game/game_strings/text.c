#include <harness/harness.h>

#include <trx/core/memory.h>
#include <trx/game/game_strings/text.h>

#include <stdint.h>
#include <string.h>

#define M_MAX_ENTRIES 8

typedef struct {
    int32_t count;
    char *keys[M_MAX_ENTRIES];
    char *values[M_MAX_ENTRIES];
} M_ENTRIES;

static void M_Collect(
    const char *const key, const char *const value, void *const user_data)
{
    M_ENTRIES *const entries = user_data;
    if (entries->count >= M_MAX_ENTRIES) {
        return;
    }
    entries->keys[entries->count] = Memory_DupStr(key);
    entries->values[entries->count] = Memory_DupStr(value);
    entries->count++;
}

static M_ENTRIES M_Parse(const char *const data)
{
    M_ENTRIES entries = {};
    GS_Text_Parse("test.txt", data, strlen(data), M_Collect, &entries);
    return entries;
}

static void M_Free(M_ENTRIES *const entries)
{
    for (int32_t i = 0; i < entries->count; i++) {
        Memory_FreePointer(&entries->keys[i]);
        Memory_FreePointer(&entries->values[i]);
    }
}

TEST(key_and_value_are_trimmed)
{
    M_ENTRIES entries = M_Parse("  general/key  =  Some text \t\n");
    CHECK_EQ_INT(entries.count, 1);
    CHECK_EQ_STR(entries.keys[0], "general/key");
    CHECK_EQ_STR(entries.values[0], "Some text");
    M_Free(&entries);
}

TEST(comments_and_blank_lines_are_skipped)
{
    M_ENTRIES entries = M_Parse("# comment\n\n   \n  # indented\na = 1\n");
    CHECK_EQ_INT(entries.count, 1);
    CHECK_EQ_STR(entries.keys[0], "a");
    CHECK_EQ_STR(entries.values[0], "1");
    M_Free(&entries);
}

TEST(value_keeps_text_after_the_first_equals_sign)
{
    M_ENTRIES entries = M_Parse("a = b = c");
    CHECK_EQ_INT(entries.count, 1);
    CHECK_EQ_STR(entries.keys[0], "a");
    CHECK_EQ_STR(entries.values[0], "b = c");
    M_Free(&entries);
}

TEST(escapes_become_newlines_and_backslashes)
{
    M_ENTRIES entries = M_Parse("a = one\\ntwo \\\\n \\{review}x");
    CHECK_EQ_INT(entries.count, 1);
    CHECK_EQ_STR(entries.values[0], "one\ntwo \\n \\{review}x");
    M_Free(&entries);
}

TEST(page_break_escape_becomes_a_form_feed)
{
    M_ENTRIES entries = M_Parse("a = one\\ftwo");
    CHECK_EQ_INT(entries.count, 1);
    CHECK_EQ_STR(entries.values[0], "one\ftwo");
    M_Free(&entries);
}

TEST(quotes_keep_outer_spaces)
{
    M_ENTRIES entries = M_Parse("a = \" padded \"\nb = Key \"B\"");
    CHECK_EQ_INT(entries.count, 2);
    CHECK_EQ_STR(entries.values[0], " padded ");
    CHECK_EQ_STR(entries.values[1], "Key \"B\"");
    M_Free(&entries);
}

TEST(empty_value_is_kept)
{
    M_ENTRIES entries = M_Parse("a =\nb = \"\"");
    CHECK_EQ_INT(entries.count, 2);
    CHECK_EQ_STR(entries.values[0], "");
    CHECK_EQ_STR(entries.values[1], "");
    M_Free(&entries);
}

TEST(lines_without_a_key_are_skipped)
{
    M_ENTRIES entries = M_Parse("no equals sign\n = no key\na = 1");
    CHECK_EQ_INT(entries.count, 1);
    CHECK_EQ_STR(entries.keys[0], "a");
    M_Free(&entries);
}

TEST(crlf_line_ends_and_bom_are_accepted)
{
    M_ENTRIES entries = M_Parse(
        "\xEF\xBB\xBF"
        "a = 1\r\nb = 2\r\n");
    CHECK_EQ_INT(entries.count, 2);
    CHECK_EQ_STR(entries.keys[0], "a");
    CHECK_EQ_STR(entries.values[0], "1");
    CHECK_EQ_STR(entries.values[1], "2");
    M_Free(&entries);
}

TEST(last_line_without_newline_is_read)
{
    M_ENTRIES entries = M_Parse("a = 1");
    CHECK_EQ_INT(entries.count, 1);
    M_Free(&entries);
}

TEST(get_value_returns_the_last_entry)
{
    const char *const data = "language_name = One\nlanguage_name = Two\n";
    char *const value = GS_Text_GetValue(data, strlen(data), "language_name");
    CHECK_EQ_STR(value, "Two");
    Memory_Free(value);
}

TEST(get_value_returns_null_for_a_missing_key)
{
    const char *const data = "a = 1\n";
    CHECK_NULL(GS_Text_GetValue(data, strlen(data), "b"));
}

TEST(get_value_does_not_match_a_key_prefix)
{
    const char *const data = "extends_more = x\n";
    CHECK_NULL(GS_Text_GetValue(data, strlen(data), "extends"));
}
