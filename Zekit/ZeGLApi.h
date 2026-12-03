#pragma once
/// @file ZeGLApi.h
/// @brief Platform split for the GL function header: glad on desktop, system GLES3 on Android/HarmonyOS.
/// Include this instead of glad/glad.h; HarmonyOS must take the GLES branch (no desktop glad header in its sysroot).

#if defined(__ANDROID__) || defined(__OHOS__)
#  include <GLES3/gl3.h>
#  define ZEKIT_GL_IS_GLES 1
#else
#  include <glad/glad.h>
#  define ZEKIT_GL_IS_GLES 0
#endif
