#include <trx/gl/buffer.h>

#include <trx/debug.h>
#include <trx/gl/track.h>
#include <trx/gl/utils.h>

void TRX_GL_Buffer_Init(TRX_GL_BUFFER *buf, GLenum target)
{
    ASSERT(buf != nullptr);
    buf->target = target;
    glGenBuffers(1, &buf->id);
    TRX_GL_CheckError();
    buf->initialized = true;
}

void TRX_GL_Buffer_Close(TRX_GL_BUFFER *buf)
{
    ASSERT(buf != nullptr);
    if (buf->initialized) {
        glDeleteBuffers(1, &buf->id);
        TRX_GL_CheckError();
    }
    buf->initialized = false;
}

void TRX_GL_Buffer_Bind(TRX_GL_BUFFER *buf)
{
    ASSERT(buf != nullptr);
    ASSERT(buf->initialized);
    glBindBuffer(buf->target, buf->id);
    TRX_GL_CheckError();
}

void TRX_GL_Buffer_Data(
    TRX_GL_BUFFER *buf, GLsizei size, const void *data, GLenum usage)
{
    ASSERT(buf != nullptr);
    ASSERT(buf->initialized);
    TRX_GL_TRACK_DATA(glBufferData, buf->target, size, data, usage);
    TRX_GL_CheckError();
}
