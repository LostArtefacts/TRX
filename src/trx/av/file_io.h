#pragma once

#include <libavformat/avformat.h>
#include <stdint.h>

// Opens *format_ctx for reading the game file at path, which Vfs_Open opens,
// so that a file kept in a zip mount is readable. Uses *format_ctx when it is
// not nullptr, and allocates a context otherwise. Returns an FFmpeg error
// code, which is zero on success.
int32_t AvFile_OpenInput(AVFormatContext **format_ctx, const char *path);

// Closes what AvFile_OpenInput opened, together with the file. Does nothing
// when *format_ctx is nullptr.
void AvFile_CloseInput(AVFormatContext **format_ctx);
