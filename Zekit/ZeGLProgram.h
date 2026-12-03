#pragma once
/// @file ZeGLProgram.h
/// @brief Compiles a GL shader program with glad, independent of the window system.
/// @note A current GL context must already exist; this file does no context management, the caller owns the context.

#include "ZeGLApi.h"

namespace GL {

    /// @brief Compiles one shader
    /// @return Shader object; 0 = compilation failed (error log already printed to stderr)
    GLuint CompileShader(GLenum type, const char* source);

    /// @brief Compiles and links a program (the two intermediate shaders are deleted internally)
    /// @return Program object; 0 = compilation or linking failed (error log already printed to stderr)
    GLuint CompileProgram(const char* vertSrc, const char* fragSrc);

} // namespace GL
