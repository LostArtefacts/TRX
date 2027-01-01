#include <trx/core/json/util/read_io.h>

#include <trx/core/json.h>
#include <trx/core/memory.h>
#include <trx/core/strings.h>
#include <trx/debug.h>

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define M_MAX_STACK_SIZE 10

typedef struct JSON_READ_IO {
    char source_path[256];
    char path[256];
    int32_t path_index_stack[M_MAX_STACK_SIZE];
    int32_t path_top;
    char error_msg[256];
    char error_path[256];
    char error_body[256];
    int32_t error_line;
    int32_t error_col;
    JSON_VALUE *stack[M_MAX_STACK_SIZE];
    JSON_VALUE *current;
    size_t current_pos;
    uint16_t version;
    const JSON_VALUE *key_log_source;
    JSON_VALUE *key_log;
} JSON_READ_IO;

static void M_SetErrorV(
    JSON_READ_IO *const io, const int32_t line, const int32_t col,
    const bool has_explicit_location, const char *const fmt, va_list ap)
{
    char body[256];
    vsnprintf(body, sizeof(body), fmt, ap);
    int32_t final_line = line;
    int32_t final_col = col;
    if (!has_explicit_location) {
        final_line = -1;
        final_col = -1;
        if (io != nullptr && io->source_path[0] != '\0'
            && io->current != nullptr) {
            // File-backed JSON parses in this codebase are location-enabled.
            // Avoid probing non-file trees (e.g. BSON) where value_ex layout
            // is not guaranteed.
            const JSON_VALUE_EX *const value_ex =
                (const JSON_VALUE_EX *)io->current;
            const size_t offset = value_ex->offset;
            const size_t line_val = value_ex->line_no;
            const size_t col_val = value_ex->row_no;

            if (offset <= 16 * 1024 * 1024 && line_val > 0
                && line_val <= 1024 * 1024 && col_val <= 1024 * 1024) {
                final_line = (int32_t)line_val;
                final_col = (int32_t)col_val;
            }
        }
    }

    if (io != nullptr) {
        io->error_line = final_line;
        io->error_col = final_col;
        snprintf(io->error_body, sizeof(io->error_body), "%s", body);
        if (io->path[0] != '\0') {
            snprintf(io->error_path, sizeof(io->error_path), "%s", io->path);
        } else {
            io->error_path[0] = '\0';
        }
    }
    if (io == nullptr) {
        return;
    }
    // The message is the summary, while the path or parser text may span
    // multiple lines. Their full contents are stored separately above.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-truncation"
    if (io->source_path[0] != '\0') {
        if (final_line >= 0 && final_col >= 0) {
            if (io->path[0] != '\0') {
                snprintf(
                    io->error_msg, sizeof(io->error_msg),
                    "Error parsing '%s' (line %d, col %d): %s - %s",
                    io->source_path, final_line, final_col, io->path, body);
            } else {
                snprintf(
                    io->error_msg, sizeof(io->error_msg),
                    "Error parsing '%s' (line %d, col %d): %s", io->source_path,
                    final_line, final_col, body);
            }
        } else {
            if (io->path[0] != '\0') {
                snprintf(
                    io->error_msg, sizeof(io->error_msg),
                    "Error parsing '%s': %s - %s", io->source_path, io->path,
                    body);
            } else {
                snprintf(
                    io->error_msg, sizeof(io->error_msg),
                    "Error parsing '%s': %s", io->source_path, body);
            }
        }
    } else {
        if (final_line >= 0 && final_col >= 0) {
            if (io->path[0] != '\0') {
                snprintf(
                    io->error_msg, sizeof(io->error_msg),
                    "(line %d, col %d): %s - %.200s", final_line, final_col,
                    io->path, body);
            } else {
                snprintf(
                    io->error_msg, sizeof(io->error_msg),
                    "(line %d, col %d): %.200s", final_line, final_col, body);
            }
        } else {
            if (io->path[0] != '\0') {
                snprintf(
                    io->error_msg, sizeof(io->error_msg), "%s - %.200s",
                    io->path, body);
            } else {
                snprintf(io->error_msg, sizeof(io->error_msg), "%.200s", body);
            }
        }
    }
#pragma GCC diagnostic pop
}

PRINTF_FORMAT(2, 3)
static void M_SetError(JSON_READ_IO *const io, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    M_SetErrorV(io, -1, -1, false, fmt, ap);
    va_end(ap);
}

// Records the trouble on the io, so the path and location bookkeeping stays
// as it was, and hands it back as a failure the caller can pass along.
PRINTF_FORMAT(2, 3)
static RESULT M_Fail(JSON_READ_IO *const io, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    M_SetErrorV(io, -1, -1, false, fmt, ap);
    va_end(ap);
    char message[1024];
    JSON_ReadIO_FormatError(io, false, message, sizeof(message));
    return FAIL("%s", message);
}

PRINTF_FORMAT(4, 5)
static void M_SetErrorAt(
    JSON_READ_IO *const io, const int32_t line, const int32_t col,
    const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    M_SetErrorV(io, line, col, true, fmt, ap);
    va_end(ap);
}

static bool M_PushPathKey(JSON_READ_IO *const io, const char *const key)
{
    if (io->path_top + 1 >= M_MAX_STACK_SIZE) {
        return false;
    }
    const size_t pos = strlen(io->path);
    io->path_index_stack[io->path_top++] = pos;
    if (pos != 0) {
        strncat(io->path, ".", sizeof(io->path) - strlen(io->path) - 1);
    }
    strncat(io->path, key, sizeof(io->path) - strlen(io->path) - 1);
    return true;
}

static bool M_PushPathIndex(JSON_READ_IO *const io, const size_t idx)
{
    if (io->path_top + 1 >= M_MAX_STACK_SIZE) {
        return false;
    }
    io->path_index_stack[io->path_top++] = strlen(io->path);
    char tmp[32];
    snprintf(tmp, sizeof(tmp), "[%zu]", idx);
    strncat(io->path, tmp, sizeof(io->path) - strlen(io->path) - 1);
    return true;
}

static void M_PopPath(JSON_READ_IO *const io)
{
    if (io->path_top <= 0) {
        io->path[0] = '\0';
        io->path_top = 0;
        return;
    }
    int pos = io->path_index_stack[--io->path_top];
    io->path[pos] = '\0';
}

static void M_LogKey(JSON_READ_IO *const io, const char *const key)
{
    if (io->key_log != nullptr && io->current == io->key_log_source) {
        JSON_ObjectEvictKey(JSON_ValueAsObject(io->key_log), key);
    }
}

static RESULT M_PushValue(JSON_READ_IO *const io, JSON_VALUE *const value)
{
    if (value == nullptr) {
        return M_Fail(io, "pushing null value");
    }
    if (io->current_pos + 1 >= M_MAX_STACK_SIZE) {
        return M_Fail(io, "stack overflow");
    }
    io->current_pos++;
    io->stack[io->current_pos] = value;
    io->current = io->stack[io->current_pos];
    return OK;
}

static RESULT M_ReadBoolCurrent(JSON_READ_IO *const io, bool *const target)
{
    if (JSON_ValueIsTrue(io->current)) {
        *target = true;
        return OK;
    } else if (JSON_ValueIsFalse(io->current)) {
        *target = false;
        return OK;
    } else {
        return M_Fail(io, "not a bool");
    }
}

#define L_DEFINE_M_READ_NUM_CURRENT(type_, name, minv, maxv)                   \
    static RESULT M_ReadNumCurrent_##name(                                     \
        JSON_READ_IO *const io, void *const target)                            \
    {                                                                          \
        if (io->current->type != JSON_TYPE_NUMBER) {                           \
            return M_Fail(io, "not a number");                                 \
        }                                                                      \
        const long long val = JSON_ValueGetInt(io->current, 0);                \
        if (val < (long long)(minv) || val > (long long)(maxv)) {              \
            return M_Fail(io, "value out of range: %lld", val);                \
        }                                                                      \
        const type_ parsed = (type_)val;                                       \
        memcpy(target, &parsed, sizeof(parsed));                               \
        return OK;                                                             \
    }
L_DEFINE_M_READ_NUM_CURRENT(int8_t, S8, INT8_MIN, INT8_MAX)
L_DEFINE_M_READ_NUM_CURRENT(int16_t, S16, INT16_MIN, INT16_MAX)
L_DEFINE_M_READ_NUM_CURRENT(int32_t, S32, INT32_MIN, INT32_MAX)
L_DEFINE_M_READ_NUM_CURRENT(uint8_t, U8, 0, UINT8_MAX)
L_DEFINE_M_READ_NUM_CURRENT(uint16_t, U16, 0, UINT16_MAX)
L_DEFINE_M_READ_NUM_CURRENT(uint32_t, U32, 0, UINT32_MAX)
#undef L_DEFINE_M_READ_NUM_CURRENT

#define L_DEFINE_M_READ_NUM64_CURRENT(type_, name)                             \
    static RESULT M_ReadNumCurrent_##name(                                     \
        JSON_READ_IO *const io, void *const target)                            \
    {                                                                          \
        if (io->current->type != JSON_TYPE_NUMBER) {                           \
            return M_Fail(io, "not a number");                                 \
        }                                                                      \
        const type_ parsed = (type_)JSON_ValueGetInt64(io->current, 0);        \
        memcpy(target, &parsed, sizeof(parsed));                               \
        return OK;                                                             \
    }
L_DEFINE_M_READ_NUM64_CURRENT(int64_t, S64)
L_DEFINE_M_READ_NUM64_CURRENT(uint64_t, U64)
#undef L_DEFINE_M_READ_NUM64_CURRENT

static RESULT M_ReadNumCurrent_Double(
    JSON_READ_IO *const io, double *const target)
{
    if (io->current->type != JSON_TYPE_NUMBER) {
        return M_Fail(io, "not a number");
    }
    const double val = JSON_ValueGetDouble(io->current, -1.0);
    memcpy(target, &val, sizeof(val));
    return OK;
}

static RESULT M_ReadNumCurrent_Float(
    JSON_READ_IO *const io, float *const target)
{
    if (io->current->type != JSON_TYPE_NUMBER) {
        return M_Fail(io, "not a number");
    }
    const double val = JSON_ValueGetDouble(io->current, -1.0);
    const float parsed = (float)val;
    memcpy(target, &parsed, sizeof(parsed));
    return OK;
}

static RESULT M_ReadStringCurrent(
    JSON_READ_IO *const io, const char **const target)
{
    if (io->current->type != JSON_TYPE_STRING) {
        return M_Fail(io, "not a string");
    }
    *target = JSON_ValueGetString(io->current, nullptr);
    FAIL_IF(*target == nullptr, "not a string");
    return OK;
}

static RESULT M_ReadRGB888Current(JSON_READ_IO *const io, RGB_888 *const target)
{
    JSON_ARRAY *const tuple = JSON_ValueAsArray(io->current);
    if (tuple != nullptr) {
        const int32_t tuple_len = tuple->length;
        if (tuple_len != 3) {
            return M_Fail(io, "RGB array must have exactly 3 values");
        }

        RGB_F color = { -1.0f, -1.0f, -1.0f };
        MUST(JSON_READ_A(io, 0, &color.r));
        MUST(JSON_READ_A(io, 1, &color.g));
        MUST(JSON_READ_A(io, 2, &color.b));
        if (color.r < 0.0f || color.g < 0.0f || color.b < 0.0f || color.r > 1.0f
            || color.g > 1.0f || color.b > 1.0f) {
            return M_Fail(io, "RGB array values must be in range 0.0..1.0");
        }

        *target = (RGB_888) {
            (uint8_t)(color.r * 255.0f),
            (uint8_t)(color.g * 255.0f),
            (uint8_t)(color.b * 255.0f),
        };
    } else {
        const char *str = nullptr;
        MUST(JSON_READ_CURRENT(io, &str));
        if (!String_ParseRGB888(str, target)) {
            return M_Fail(io, "invalid RGB color string");
        }
    }

    return OK;
}

static RESULT M_ReadRGBA8888Current(
    JSON_READ_IO *const io, RGBA_8888 *const target)
{
    const char *str = nullptr;
    MUST(JSON_READ_CURRENT(io, &str));
    if (!String_ParseRGBA8888(str, target)) {
        return M_Fail(io, "invalid RGBA color string");
    }
    return OK;
}

static RESULT M_ReadRGBFCurrent(JSON_READ_IO *const io, RGB_F *const target)
{
    JSON_ARRAY *const tuple = JSON_ValueAsArray(io->current);
    if (tuple != nullptr) {
        if (tuple->length != 3) {
            return M_Fail(io, "RGB tuple must have exactly 3 values");
        }
        MUST(JSON_READ_A(io, 0, &target->r));
        MUST(JSON_READ_A(io, 1, &target->g));
        MUST(JSON_READ_A(io, 2, &target->b));
    } else {
        MUST(JSON_READ(io, "r", &target->r));
        MUST(JSON_READ(io, "g", &target->g));
        MUST(JSON_READ(io, "b", &target->b));
    }
    return OK;
}

RESULT JSON_ReadIO_ReadXYZ32Current(
    JSON_READ_IO *const io, void *const target_void)
{
    XYZ_32 *const target = target_void;
    JSON_ARRAY *const tuple = JSON_ValueAsArray(io->current);
    if (tuple != nullptr) {
        const int32_t tuple_len = tuple->length;
        if (tuple_len != 3) {
            return M_Fail(io, "XYZ tuple must have exactly 3 values");
        }
        MUST(JSON_READ_A(io, 0, &target->x));
        MUST(JSON_READ_A(io, 1, &target->y));
        MUST(JSON_READ_A(io, 2, &target->z));
    } else {
        MUST(JSON_READ(io, "x", &target->x));
        MUST(JSON_READ(io, "y", &target->y));
        MUST(JSON_READ(io, "z", &target->z));
    }
    return OK;
}

RESULT JSON_ReadIO_ReadXZ32Current(
    JSON_READ_IO *const io, void *const target_void)
{
    XZ_32 *const target = target_void;
    JSON_ARRAY *const tuple = JSON_ValueAsArray(io->current);
    if (tuple != nullptr) {
        const int32_t tuple_len = tuple->length;
        if (tuple_len != 2) {
            return M_Fail(io, "XZ tuple must have exactly 2 values");
        }
        MUST(JSON_READ_A(io, 0, &target->x));
        MUST(JSON_READ_A(io, 1, &target->z));
    } else {
        MUST(JSON_READ(io, "x", &target->x));
        MUST(JSON_READ(io, "z", &target->z));
    }
    return OK;
}

RESULT JSON_ReadIO_ReadXYZ16Current(
    JSON_READ_IO *const io, void *const target_void)
{
    XYZ_32 tmp = {};
    MUST(JSON_ReadIO_ReadXYZ32Current(io, &tmp));
    if (tmp.x < INT16_MIN || tmp.x > INT16_MAX || tmp.y < INT16_MIN
        || tmp.y > INT16_MAX || tmp.z < INT16_MIN || tmp.z > INT16_MAX) {
        return M_Fail(io, "XYZ16 value out of range");
    }
    XYZ_16 *const target = target_void;
    target->x = tmp.x;
    target->y = tmp.y;
    target->z = tmp.z;
    return OK;
}

#define L_DEFINE_JSON_READ_IO_TYPE(name, ctype, impl_func)                     \
    RESULT JSON_ReadIO_Read##name##Current(                                    \
        JSON_READ_IO *const io, void *const target)                            \
    {                                                                          \
        return impl_func(io, (ctype *)target);                                 \
    }
L_DEFINE_JSON_READ_IO_TYPE(Bool, bool, M_ReadBoolCurrent)
L_DEFINE_JSON_READ_IO_TYPE(S8, int8_t, M_ReadNumCurrent_S8)
L_DEFINE_JSON_READ_IO_TYPE(U8, uint8_t, M_ReadNumCurrent_U8)
L_DEFINE_JSON_READ_IO_TYPE(S16, int16_t, M_ReadNumCurrent_S16)
L_DEFINE_JSON_READ_IO_TYPE(U16, uint16_t, M_ReadNumCurrent_U16)
L_DEFINE_JSON_READ_IO_TYPE(S32, int32_t, M_ReadNumCurrent_S32)
L_DEFINE_JSON_READ_IO_TYPE(U32, uint32_t, M_ReadNumCurrent_U32)
L_DEFINE_JSON_READ_IO_TYPE(S64, int64_t, M_ReadNumCurrent_S64)
L_DEFINE_JSON_READ_IO_TYPE(U64, uint64_t, M_ReadNumCurrent_U64)
L_DEFINE_JSON_READ_IO_TYPE(Float, float, M_ReadNumCurrent_Float)
L_DEFINE_JSON_READ_IO_TYPE(Double, double, M_ReadNumCurrent_Double)
L_DEFINE_JSON_READ_IO_TYPE(String, const char *, M_ReadStringCurrent)
L_DEFINE_JSON_READ_IO_TYPE(RGB888, RGB_888, M_ReadRGB888Current)
L_DEFINE_JSON_READ_IO_TYPE(RGBA8888, RGBA_8888, M_ReadRGBA8888Current)
L_DEFINE_JSON_READ_IO_TYPE(RGBF, RGB_F, M_ReadRGBFCurrent)
#undef L_DEFINE_JSON_READ_IO_TYPE

const char *JSON_ReadIO_GetError(const JSON_READ_IO *const io)
{
    return io->error_msg;
}

const char *JSON_ReadIO_GetErrorPath(const JSON_READ_IO *const io)
{
    return io->error_path;
}

const char *JSON_ReadIO_GetErrorBody(const JSON_READ_IO *const io)
{
    return io->error_body;
}

int32_t JSON_ReadIO_GetErrorLine(const JSON_READ_IO *const io)
{
    return io->error_line;
}

int32_t JSON_ReadIO_GetErrorCol(const JSON_READ_IO *const io)
{
    return io->error_col;
}

uint16_t JSON_ReadIO_GetVersion(const JSON_READ_IO *const io)
{
    return io->version;
}

void JSON_ReadIO_FormatError(
    const JSON_READ_IO *const io, const bool multiline, char *const buffer,
    const size_t buffer_size)
{
    const char *const body = JSON_ReadIO_GetErrorBody(io);
    const char *const path = JSON_ReadIO_GetErrorPath(io);
    const char *const source_path = io->source_path;
    const int32_t line = JSON_ReadIO_GetErrorLine(io);
    const int32_t col = JSON_ReadIO_GetErrorCol(io);
    const char *const separator = multiline ? "\n" : " ";

    if (buffer_size == 0) {
        return;
    }

    if (source_path == nullptr || source_path[0] == '\0') {
        snprintf(buffer, buffer_size, "%s", JSON_ReadIO_GetError(io));
        return;
    }

    if (line >= 0 && col >= 0) {
        if (path != nullptr && path[0] != '\0') {
            snprintf(
                buffer, buffer_size,
                "Error parsing '%s' (line %d, col %d):%s%s - %s", source_path,
                line, col, separator, path, body);
        } else {
            snprintf(
                buffer, buffer_size,
                "Error parsing '%s' (line %d, col %d):%s%s", source_path, line,
                col, separator, body);
        }
    } else {
        if (path != nullptr && path[0] != '\0') {
            snprintf(
                buffer, buffer_size, "Error parsing '%s':%s%s - %s",
                source_path, separator, path, body);
        } else {
            snprintf(
                buffer, buffer_size, "Error parsing '%s':%s%s", source_path,
                separator, body);
        }
    }
}

void JSON_ReadIO_SetError(JSON_READ_IO *const io, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    char body[256];
    vsnprintf(body, sizeof(body), fmt, ap);
    va_end(ap);
    M_SetError(io, "%s", body);
}

void JSON_ReadIO_SetErrorAt(
    JSON_READ_IO *const io, const int32_t line, const int32_t col,
    const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    char body[256];
    vsnprintf(body, sizeof(body), fmt, ap);
    va_end(ap);
    M_SetErrorAt(io, line, col, "%s", body);
}

RESULT JSON_ReadIO_PushObject(JSON_READ_IO *const io, const char *const key)
{
    JSON_OBJECT *const current_obj = JSON_ValueAsObject(io->current);
    if (current_obj == nullptr) {
        return M_Fail(io, "not an object");
    }
    M_LogKey(io, key);
    JSON_VALUE *const child = JSON_ObjectGetValue(current_obj, key);
    if (child == nullptr) {
        return M_Fail(io, "key does not exist: %s", key);
    }
    if (!M_PushPathKey(io, key)) {
        return M_Fail(io, "path depth overflow");
    }
    return M_PushValue(io, child);
}

RESULT JSON_ReadIO_PushArrayElem(JSON_READ_IO *const io, const size_t index)
{
    JSON_ARRAY *const current_arr = JSON_ValueAsArray(io->current);
    if (current_arr == nullptr) {
        return M_Fail(io, "not an array");
    }
    JSON_VALUE *const child = JSON_ArrayGetValue(current_arr, index);
    if (child == nullptr) {
        return M_Fail(
            io, "invalid array index %zu, array holds %d", index,
            JSON_ReadIO_GetArrayLength(io));
    }
    if (!M_PushPathIndex(io, index)) {
        return M_Fail(io, "path depth overflow");
    }
    return M_PushValue(io, child);
}

RESULT JSON_ReadIO_Pop(JSON_READ_IO *const io)
{
    if (io->current_pos == 0) {
        return M_Fail(io, "pop from empty stack");
    }
    io->current_pos--;
    io->current = io->stack[io->current_pos];
    M_PopPath(io);
    return OK;
}

int32_t JSON_ReadIO_GetArrayLength(JSON_READ_IO *const io)
{
    JSON_ARRAY *const arr = JSON_ValueAsArray(io->current);
    if (arr == nullptr) {
        M_SetError(io, "not an array");
        return -1;
    }
    return arr->length;
}

bool JSON_ReadIO_HasKey(JSON_READ_IO *const io, const char *const key)
{
    JSON_OBJECT *const obj = JSON_ValueAsObject(io->current);
    if (obj == nullptr) {
        return false;
    }
    M_LogKey(io, key);
    return JSON_ObjectContainsKey(obj, key);
}

void JSON_ReadIO_StartKeyLog(JSON_READ_IO *const io)
{
    JSON_ValueFree(io->key_log);
    io->key_log_source = io->current;
    io->key_log = JSON_ValueAsObject(io->current) != nullptr
        ? JSON_ValueCopy(io->current)
        : nullptr;
}

JSON_VALUE *JSON_ReadIO_EndKeyLog(JSON_READ_IO *const io)
{
    JSON_VALUE *const log = io->key_log;
    io->key_log = nullptr;
    io->key_log_source = nullptr;
    if (log != nullptr && JSON_ValueAsObject(log)->length == 0) {
        JSON_ValueFree(log);
        return nullptr;
    }
    return log;
}

int32_t JSON_ReadIO_GetKeyCount(JSON_READ_IO *const io)
{
    const JSON_OBJECT *const obj = JSON_ValueAsObject(io->current);
    if (obj == nullptr) {
        M_SetError(io, "not an object");
        return -1;
    }
    return obj->length;
}

const char *JSON_ReadIO_GetKeyAt(JSON_READ_IO *const io, const int32_t idx)
{
    const JSON_OBJECT *const obj = JSON_ValueAsObject(io->current);
    if (obj == nullptr) {
        M_SetError(io, "not an object");
        return nullptr;
    }
    int32_t at = 0;
    for (const JSON_OBJECT_ELEMENT *elem = obj->start; elem != nullptr;
         elem = elem->next, at++) {
        if (at == idx) {
            return elem->name->string;
        }
    }
    return nullptr;
}

JSON_OBJECT *JSON_ReadIO_GetCurrentObject(JSON_READ_IO *const io)
{
    return JSON_ValueAsObject(io->current);
}

JSON_VALUE *JSON_ReadIO_GetCurrentValue(JSON_READ_IO *const io)
{
    return io->current;
}

JSON_READ_IO *JSON_ReadIO_Create(
    JSON_VALUE *const root, const uint16_t version,
    const char *const source_path)
{
    JSON_READ_IO *const io = Memory_Alloc(sizeof(*io));
    if (source_path != nullptr) {
        snprintf(io->source_path, sizeof(io->source_path), "%s", source_path);
    } else {
        io->source_path[0] = '\0';
    }
    io->stack[0] = root;
    io->current_pos = 0;
    io->current = io->stack[0];
    io->version = version;
    return io;
}

void JSON_ReadIO_Destroy(JSON_READ_IO *const io)
{
    if (io != nullptr) {
        JSON_ValueFree(io->key_log);
    }
    Memory_Free(io);
}

RESULT JSON_ReadIO_ReadKey(
    JSON_READ_IO *const io, const char *const key, void *const target,
    const JSON_READ_IO_READ_FUNC read_func)
{
    MUST(JSON_ReadIO_PushObject(io, key));
    const RESULT result = read_func(io, target);
    if (!IS_OK(result)) {
        IGNORE(JSON_ReadIO_Pop(io));
        return result;
    }
    return JSON_ReadIO_Pop(io);
}

RESULT JSON_ReadIO_ReadKeyOptional(
    JSON_READ_IO *const io, const char *const key, void *const target,
    const JSON_READ_IO_READ_FUNC read_func)
{
    if (!JSON_ReadIO_HasKey(io, key)) {
        return OK;
    }
    return JSON_ReadIO_ReadKey(io, key, target, read_func);
}

RESULT JSON_ReadIO_ReadIndex(
    JSON_READ_IO *const io, const size_t index, void *const target,
    const JSON_READ_IO_READ_FUNC read_func)
{
    MUST(JSON_ReadIO_PushArrayElem(io, index));
    const RESULT result = read_func(io, target);
    if (!IS_OK(result)) {
        IGNORE(JSON_ReadIO_Pop(io));
        return result;
    }
    return JSON_ReadIO_Pop(io);
}

RESULT JSON_ReadIO_Fail(JSON_READ_IO *const io, const char *const fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    M_SetErrorV(io, -1, -1, false, fmt, ap);
    va_end(ap);
    char message[1024];
    JSON_ReadIO_FormatError(io, false, message, sizeof(message));
    return FAIL("%s", message);
}
