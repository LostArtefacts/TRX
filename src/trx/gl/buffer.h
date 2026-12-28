#pragma once

#include <trx/gl/api.h>

typedef struct {
    bool initialized;
    GLuint id;
    GLenum target;
} TRX_GL_BUFFER;

void TRX_GL_Buffer_Init(TRX_GL_BUFFER *buf, GLenum target);
void TRX_GL_Buffer_Close(TRX_GL_BUFFER *buf);

void TRX_GL_Buffer_Bind(TRX_GL_BUFFER *buf);
void TRX_GL_Buffer_Data(
    TRX_GL_BUFFER *buf, GLsizei size, const void *data, GLenum usage);
