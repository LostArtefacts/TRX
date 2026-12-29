#include <trx/game/game_strings/text.h>

#include <trx/core/log.h>
#include <trx/core/memory.h>
#include <trx/core/strings.h>

#include <stdint.h>
#include <string.h>

typedef struct {
    const char *key;
    char *value;
} M_LOOKUP;

static bool M_IsSpace(const char c)
{
    return c == ' ' || c == '\t' || c == '\r';
}

static void M_Trim(const char **const io_start, const char **const io_end)
{
    while (*io_start < *io_end && M_IsSpace(**io_start)) {
        (*io_start)++;
    }
    while (*io_end > *io_start && M_IsSpace((*io_end)[-1])) {
        (*io_end)--;
    }
}

static char *M_Unescape(const char *start, const char *end)
{
    if (end - start >= 2 && start[0] == '"' && end[-1] == '"') {
        start++;
        end--;
    }
    char *const result = Memory_Alloc(end - start + 1);
    char *out = result;
    for (const char *c = start; c < end; c++) {
        if (c[0] == '\\' && c + 1 < end && c[1] == 'n') {
            *out++ = '\n';
            c++;
        } else if (c[0] == '\\' && c + 1 < end && c[1] == 'f') {
            *out++ = '\f';
            c++;
        } else if (c[0] == '\\' && c + 1 < end && c[1] == '\\') {
            *out++ = '\\';
            c++;
        } else {
            *out++ = *c;
        }
    }
    *out = '\0';
    return result;
}

static void M_Lookup(
    const char *const key, const char *const value, void *const user_data)
{
    M_LOOKUP *const lookup = user_data;
    if (strcmp(key, lookup->key) == 0) {
        Memory_FreePointer(&lookup->value);
        lookup->value = Memory_DupStr(value);
    }
}

void GS_Text_Parse(
    const char *const name, const char *const data, const size_t size,
    const GS_TEXT_ENTRY_FUNC func, void *const user_data)
{
    const char *const end = data + size;
    const char *cur = data;
    if (size >= 3 && memcmp(data, "\xEF\xBB\xBF", 3) == 0) {
        cur += 3;
    }

    int32_t line_num = 0;
    while (cur < end) {
        line_num++;
        const char *eol = memchr(cur, '\n', end - cur);
        if (eol == nullptr) {
            eol = end;
        }
        const char *line = cur;
        const char *line_end = eol;
        cur = eol < end ? eol + 1 : end;

        M_Trim(&line, &line_end);
        if (line == line_end || line[0] == '#') {
            continue;
        }

        const char *const eq = memchr(line, '=', line_end - line);
        const char *key_end = eq != nullptr ? eq : line;
        M_Trim(&line, &key_end);
        if (eq == nullptr || line == key_end) {
            LOG_WARNING("%s:%d: expected 'key = value'", name, line_num);
            continue;
        }

        const char *value = eq + 1;
        M_Trim(&value, &line_end);
        char *const key_copy =
            String_Format("%.*s", (int32_t)(key_end - line), line);
        char *const value_copy = M_Unescape(value, line_end);
        func(key_copy, value_copy, user_data);
        Memory_Free(key_copy);
        Memory_Free(value_copy);
    }
}

char *GS_Text_GetValue(
    const char *const data, const size_t size, const char *const key)
{
    M_LOOKUP lookup = { .key = key };
    GS_Text_Parse("", data, size, M_Lookup, &lookup);
    return lookup.value;
}
