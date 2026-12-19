
#include "pch.h"
#include "ZeGLProgram.h"

#include "include/ZeLog.h"

namespace GL {

    GLuint CompileShader(GLenum type, const char* source) {
        GLuint shader = glCreateShader(type);
        glShaderSource(shader, 1, &source, nullptr);
        glCompileShader(shader);

        int success = 0;
        glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
        if (!success) {
            char infoLog[512] = {};
            glGetShaderInfoLog(shader, sizeof(infoLog) - 1, nullptr, infoLog);
            ZEKIT_LOGW("gl", "shader compilation error: %s", infoLog);
            glDeleteShader(shader);
            return 0;
        }
        return shader;
    }

    GLuint CompileProgram(const char* vertSrc, const char* fragSrc) {
        GLuint vs = CompileShader(GL_VERTEX_SHADER, vertSrc);
        if (!vs) return 0;

        GLuint fs = CompileShader(GL_FRAGMENT_SHADER, fragSrc);
        if (!fs) {
            glDeleteShader(vs);
            return 0;
        }

        GLuint program = glCreateProgram();
        glAttachShader(program, vs);
        glAttachShader(program, fs);
        glLinkProgram(program);

        int success = 0;
        glGetProgramiv(program, GL_LINK_STATUS, &success);
        if (!success) {
            char infoLog[512] = {};
            glGetProgramInfoLog(program, sizeof(infoLog) - 1, nullptr, infoLog);
            ZEKIT_LOGW("gl", "program linking error: %s", infoLog);
            glDeleteProgram(program);
            program = 0;
        }

        glDeleteShader(vs);
        glDeleteShader(fs);
        return program;
    }

}
