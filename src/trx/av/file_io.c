#include <trx/av/file_io.h>

#include <trx/core/file.h>
#include <trx/core/utils.h>
#include <trx/core/vfs.h>

#include <errno.h>
#include <libavutil/error.h>
#include <libavutil/mem.h>

#define M_BUFFER_SIZE 32768

static int M_Read(void *const opaque, uint8_t *const buffer, const int size)
{
    TRX_FILE *const file = opaque;
    const size_t left = File_BytesLeft(file);
    if (left == 0) {
        return AVERROR_EOF;
    }
    const size_t count = MIN((size_t)size, left);
    if (!File_TryReadData(file, buffer, count)) {
        return AVERROR(EIO);
    }
    return (int)count;
}

static int64_t M_Seek(
    void *const opaque, const int64_t offset, const int whence)
{
    TRX_FILE *const file = opaque;
    if ((whence & AVSEEK_SIZE) != 0) {
        return (int64_t)File_Size(file);
    }

    int64_t base;
    switch (whence & ~AVSEEK_FORCE) {
    case SEEK_SET:
        base = 0;
        break;
    case SEEK_CUR:
        base = (int64_t)File_Pos(file);
        break;
    case SEEK_END:
        base = (int64_t)File_Size(file);
        break;
    default:
        return AVERROR(EINVAL);
    }

    const int64_t target = base + offset;
    if (target < 0 || !File_TrySeek(file, (size_t)target, FILE_SEEK_SET)) {
        return AVERROR(EINVAL);
    }
    return target;
}

static void M_FreeContext(AVIOContext *const avio)
{
    TRX_FILE *const file = avio->opaque;
    av_freep(&avio->buffer);
    AVIOContext *context = avio;
    avio_context_free(&context);
    File_Close(file);
}

static int32_t M_OpenInputFile(
    AVFormatContext **const format_ctx, TRX_FILE *const file,
    const char *const name)
{
    AVIOContext *const avio = avio_alloc_context(
        av_malloc(M_BUFFER_SIZE), M_BUFFER_SIZE, 0, file, M_Read, nullptr,
        M_Seek);
    if (avio == nullptr) {
        File_Close(file);
        return AVERROR(ENOMEM);
    }

    if (*format_ctx == nullptr) {
        *format_ctx = avformat_alloc_context();
    }
    if (*format_ctx == nullptr) {
        M_FreeContext(avio);
        return AVERROR(ENOMEM);
    }
    (*format_ctx)->pb = avio;
    (*format_ctx)->flags |= AVFMT_FLAG_CUSTOM_IO;

    const int32_t error_code =
        avformat_open_input(format_ctx, name, nullptr, nullptr);
    if (error_code != 0) {
        M_FreeContext(avio);
    }
    return error_code;
}

int32_t AvFile_OpenInput(
    AVFormatContext **const format_ctx, const char *const path)
{
    TRX_FILE *file = nullptr;
    if (!IGNORE(Vfs_Open(path, &file))) {
        return AVERROR(ENOENT);
    }
    return M_OpenInputFile(format_ctx, file, path);
}

void AvFile_CloseInput(AVFormatContext **const format_ctx)
{
    if (*format_ctx == nullptr) {
        return;
    }
    AVIOContext *const avio = (*format_ctx)->pb;
    avformat_close_input(format_ctx);
    if (avio != nullptr) {
        M_FreeContext(avio);
    }
}
