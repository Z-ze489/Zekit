#pragma once
/// @file ZeGlTextureSink.h
/// @brief OpenGL implementation of `Kit::ITextureSink`;
/// uses only glad, no window-system headers, so WGL and EGL contexts share it.
/// @note Only call while the GL context is current;

#include "ZeGLApi.h"

#include "ZeTextureSink.h"   // Kit::ITextureSink

namespace Rhi {

    class GlTextureSink final : public Kit::ITextureSink {
    public:
        uint32_t CreateGray(int w, int h, const uint8_t* pixels, int pitch) override {
            if (w <= 0 || h <= 0 || !pixels) return 0;
            GLuint tex = 0;
            glGenTextures(1, &tex);
            glBindTexture(GL_TEXTURE_2D, tex);
            glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
            // Grayscale: 1 byte per pixel, UNPACK_ROW_LENGTH is in pixels
            if (pitch != w)
                glPixelStorei(GL_UNPACK_ROW_LENGTH, pitch);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, w, h, 0,
                GL_RED, GL_UNSIGNED_BYTE, pixels);
            glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
            ApplyParams();
            return tex;
        }

        uint32_t CreateRGBA(int w, int h, const uint8_t* pixels, int pitch, bool bgra) override {
            if (w <= 0 || h <= 0 || !pixels) return 0;
            GLuint tex = 0;
            glGenTextures(1, &tex);
            glBindTexture(GL_TEXTURE_2D, tex);
            glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
            // 4 bytes per pixel, UNPACK_ROW_LENGTH is in pixels
            if (pitch != 4 * w)
                glPixelStorei(GL_UNPACK_ROW_LENGTH, pitch / 4);
#if ZEKIT_GL_IS_GLES
            // ES 3.0 TexImage2D rejects GL_BGRA, so BGRA color glyphs must be swizzled on the CPU first.
            // Only the emoji/color glyph path is affected; grayscale glyphs go through CreateGray, not here.
            std::vector<uint8_t> swizzled;
            const uint8_t* src = pixels;
            if (bgra) {
                swizzled.assign(pixels, pixels + static_cast<size_t>(pitch) * h);
                for (int y = 0; y < h; ++y) {
                    uint8_t* row = swizzled.data() + static_cast<size_t>(y) * pitch;
                    for (int x = 0; x < w; ++x) {
                        uint8_t* px = row + static_cast<size_t>(x) * 4;
                        uint8_t t = px[0]; px[0] = px[2]; px[2] = t;
                    }
                }
                src = swizzled.data();
            }
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0,
                GL_RGBA, GL_UNSIGNED_BYTE, src);
#else
            // Color bitmap (FreeType gives BGRA order): let GL swizzle in place, CPU does not need to touch it
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0,
                bgra ? GL_BGRA : GL_RGBA, GL_UNSIGNED_BYTE, pixels);
#endif
            glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
            ApplyParams();
            return tex;
        }

        bool SupportsUpdateRGBA() const override { return true; }

        bool UpdateRGBA(uint32_t tex, int x, int y, int w, int h,
            const uint8_t* pixels, int pitch, bool bgra) override {
            if (!tex || !pixels || w <= 0 || h <= 0) return false;
            GLuint t = tex;
            glBindTexture(GL_TEXTURE_2D, t);
            glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
            if (pitch != 4 * w)
                glPixelStorei(GL_UNPACK_ROW_LENGTH, pitch / 4);
#if ZEKIT_GL_IS_GLES
            std::vector<uint8_t> swizzled;
            const uint8_t* src = pixels;
            if (bgra) {
                swizzled.assign(pixels, pixels + static_cast<size_t>(pitch) * h);
                for (int row = 0; row < h; ++row) {
                    uint8_t* px = swizzled.data() + static_cast<size_t>(row) * pitch;
                    for (int col = 0; col < w; ++col) {
                        uint8_t* p = px + col * 4;
                        uint8_t tmp = p[0]; p[0] = p[2]; p[2] = tmp;
                    }
                }
                src = swizzled.data();
            }
            glTexSubImage2D(GL_TEXTURE_2D, 0, x, y, w, h,
                GL_RGBA, GL_UNSIGNED_BYTE, src);
#else
            glTexSubImage2D(GL_TEXTURE_2D, 0, x, y, w, h,
                bgra ? GL_BGRA : GL_RGBA, GL_UNSIGNED_BYTE, pixels);
#endif
            glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
            return glGetError() == GL_NO_ERROR;
        }

        bool SetNearestFilter(uint32_t tex) override {
            if (!tex) return false;
            GLuint t = tex;
            glBindTexture(GL_TEXTURE_2D, t);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            return glGetError() == GL_NO_ERROR;
        }

        void Destroy(uint32_t tex) override {
            if (!tex) return;
            GLuint t = tex;
            glDeleteTextures(1, &t);
        }

    private:
        static void ApplyParams() {
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }
    };

} // namespace Rhi
