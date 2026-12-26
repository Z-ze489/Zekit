#pragma once

#include <ft2build.h>
#include FT_FREETYPE_H

#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ftw {
    // Unified exception type
	class FreeTypeError : public std::runtime_error {
	public:
		explicit FreeTypeError(const std::string& msg)
			:std::runtime_error("[FreeType]" + msg){}
	};

    // Bitmap and metrics of a single glyph (plain value type, copyable)
    struct GlyphBitmap {
        int width = 0;   // Bitmap width (pixels)
        int height = 0;   // Bitmap height (pixels)
        int pitch = 0;   // Bytes per row (includes FreeType alignment padding, often != width)
        int bearingX = 0;   // Horizontal offset relative to the baseline
        int bearingY = 0;   // Vertical offset relative to the baseline (bitmap_top)
        int advanceX = 0;   // Horizontal advance to the next glyph (pixels)
        int advanceY = 0;   // Vertical advance (usually 0)
        bool isColor = false;
        std::vector<uint8_t> buffer; // 1 byte per pixel (grayscale) or 4 bytes (BGRA color), row stride is pitch
    };

    // ---- Library management: singleton + shared lifetime ----
    // FT_Library is not thread-safe at instance level;
    // UI thread uses getInstance(), glyph worker calls createIndependent() for its own library.
    // Never share an FT_Library or FT_Face across threads; no locking is used.
    class Library {
    public:
        static std::shared_ptr<Library> getInstance();

        /// @brief Creates a library independent of the singleton, for exclusive use by another thread
        /// @note Nothing is shared with getInstance(); the creator uses it and must not pass it across threads.
        static std::shared_ptr<Library> createIndependent();

        FT_Library handle() const { return library_; }

        Library(const Library&) = delete;
        Library& operator=(const Library&) = delete;

        ~Library();

    private:
        Library();
        FT_Library library_ = nullptr;
    };

    // ---- Font face ----
    class FontFace {
    public:
        FontFace() = default;

        // Constructs and loads directly
        FontFace(const std::string& fontPath, unsigned int pixelHeight,
            unsigned int faceIndex = 0);

        /// @brief Loads with the specified library (does not touch the singleton)
        /// @param library The library exclusively owned by that thread
        /// @note The glyph worker thread must use this overload;
        /// the default constructor uses the shared `Library::getInstance()` library, causing concurrent FT_Library access.
        FontFace(const std::shared_ptr<Library>& library,
            const std::string& fontPath, unsigned int pixelHeight,
            unsigned int faceIndex = 0);

        ~FontFace();

        // Copying is forbidden, moving is allowed
        FontFace(const FontFace&) = delete;
        FontFace& operator=(const FontFace&) = delete;
        FontFace(FontFace&& other) noexcept;
        FontFace& operator=(FontFace&& other) noexcept;

        // Loads a font file (UTF-8 path)
        void load(const std::string& fontPath, unsigned int pixelHeight,
            unsigned int faceIndex = 0);

        /// @brief Loads with the specified library (thread-exclusive library version; see the constructor overload above)
        /// @param faceIndex Which glyph set inside a font collection (.ttc / .otc);
        /// 0 is often the Japanese face, so pick deliberately.
        /// @warning Face choice changes glyph forms;
        void load(const std::shared_ptr<Library>& library,
            const std::string& fontPath, unsigned int pixelHeight,
            unsigned int faceIndex = 0);

        // Changing the pixel size clears the glyph cache
        void setPixelSize(unsigned int pixelHeight);
        bool isValid() const { return face_ != nullptr; }
        // Queries whether the current font contains a glyph for the code point.
        bool hasGlyph(char32_t codepoint) const;

        // Loads a glyph (with cache). antiAliased=false uses monochrome rendering.
        const GlyphBitmap& loadGlyph(char32_t codepoint, bool antiAliased = true);

        /// @brief Returns only the advance width, producing no bitmap (for layout/measurement)
        /// @return The advanceX of the code point (pixels); returns 0 if the font has no such glyph
        /// @note Results are cached by code point; the cache is cleared on setPixelSize.
        int advanceOf(char32_t codepoint);

        // Metrics (pixels)
        int ascender()  const;
        int descender() const;
        int lineHeight() const;

        // Clears the glyph cache. Called automatically after changing the pixel size, for example.
        void clearCache() { cache_.clear(); advCache_.clear(); }

    private:
        std::shared_ptr<Library> library_;
        FT_Face face_ = nullptr;
        std::unordered_map<char32_t, GlyphBitmap> cache_;
        std::unordered_map<char32_t, int>          advCache_;   /// < result of advanceOf
    };
    
    // ---- UTF-8 decoding utilities ----
    // Both entry points accept string_view so the layout hot path (LayoutText / MeasureText) avoids materializing a std::string.
    // Callers must keep the viewed buffer alive for the duration of the call.
    std::vector<char32_t> utf8ToCodePoints(std::string_view utf8);

    // ---- Encoding-adaptive decoding: auto-detects UTF-8 or the local encoding (GBK on Windows) ----
    // Accepts string_view;
    // the local-encoding branch handles NUL termination / length itself, so no full-string copy is needed.
    // @param text Input text; must be NUL-terminated or length-delimited as the local-encoding branch requires.
    std::vector<char32_t> textToCodePoints(std::string_view text);

    // Zero-allocation code point cursor for the layout/measurement hot path.
    // Valid UTF-8 iterates over bytes directly; invalid UTF-8 is converted once into a code point array.
    // Behavior matches textToCodePoints, but avoids per-call heap allocation for normal input.
    class CodePointCursor {
    public:
        explicit CodePointCursor(std::string_view text);

        /// @brief Returns the next code point; false means the end is reached
        bool next(char32_t& out);

        /// @brief Returns the whole text at once; allocates, so only use when the full code point array is really needed
        static std::vector<char32_t> toVector(std::string_view text);

    private:
        std::string_view        raw_;            /// < fast path: raw UTF-8 bytes
        std::size_t             pos_ = 0;
        std::vector<char32_t>   converted_;      /// < slow path: code points decoded from the local encoding
        std::size_t             cpos_ = 0;
        bool                    convertedMode_ = false;
    };

    // ---- Font discovery ----
    // Preferred system default font file: tried FIRST by createDefaultFontFaces,
    // followed by the built-in candidate lists (CJK/emoji fallbacks). Empty =
    // built-in candidates only. Process-wide and thread-safe.
    // SetPreferredFontFile is called when the system theme is applied; callers
    // that cache faces (FontRenderer, MarkdownUI atlas) compare DefaultFontEpoch
    // to detect a change.
    void SetPreferredFontFile(std::string path);
    std::string PreferredFontFile();
    uint32_t DefaultFontEpoch();

    // @param library The specified library (the glyph worker thread passes its own); nullptr = use the singleton
    std::vector<std::unique_ptr<FontFace>>
        createDefaultFontFaces(unsigned int pixelSize,
            const std::shared_ptr<Library>& library = nullptr);
}