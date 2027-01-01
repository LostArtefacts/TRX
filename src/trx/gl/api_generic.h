#pragma once

// The OpenGL 3.3 core profile, loaded through GLEW.

#include <GL/glew.h>

// The context that the renderer asks SDL for.
#define TRX_GL_CONTEXT_MAJOR_VERSION 3
#define TRX_GL_CONTEXT_MINOR_VERSION 3
#define TRX_GL_CONTEXT_PROFILE SDL_GL_CONTEXT_PROFILE_CORE

// Every shader starts with this.
#define TRX_GL_SHADER_PRELUDE "#version 330 core\n"
