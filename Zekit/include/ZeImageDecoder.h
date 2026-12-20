// ZeImageDecoder.h

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "color4f.h"

namespace Kit {

    // Channel layout of one pixel. Channel order is fixed, channels are adjacent,
    enum class PixelFormat : uint8_t {
        None = 0,
        Gray8,        // 1 channel, luminance
        GrayAlpha88,  // 2 channels, luminance + alpha
        RGB888,       // 3 channels
        RGBA8888      // 4 channels
    };

    // Channel count of a format; 0 for None.
    uint32_t ChannelCount(PixelFormat format);

    // Chars per pixel; 0 for None. Shortcut for stride arithmetic in callers.
    inline uint32_t BytesPerPixel(PixelFormat format) { return ChannelCount(format); }

    // Container format, decided by the file signature, never by the extension.
    enum class ImageFormat : uint8_t {
        Unknown = 0,
        Png,
        Jpeg,
        Bmp,
        Gif,
        Tga,
        Qoi,
        Dds,
        Pnm,
        Hdr,
        Psd,
        Svg,
        Webp
    };

    // Lower-case name for logs and error text: "png", "jpeg", ... "unknown".
    const char* FormatName(ImageFormat format);

    // A decoded image: pixels plus the geometry needed to upload it.
    struct Bitmap {
        uint32_t width = 0;
        uint32_t height = 0;
        PixelFormat format = PixelFormat::None;
        uint32_t stride = 0;         // bytes per row, always width * ChannelCount(format)
        std::vector<uint8_t> pixels; // stride * height bytes, top row first

        uint32_t channels() const { return ChannelCount(format); }
        bool empty() const { return width == 0 || height == 0 || pixels.empty(); }

        uint8_t* data() { return pixels.empty() ? nullptr : pixels.data(); }
        const uint8_t* data() const { return pixels.empty() ? nullptr : pixels.data(); }

        // Row pointer; y must be < height.
        uint8_t* row(uint32_t y) { return data() + std::size_t(y) * stride; }
        const uint8_t* row(uint32_t y) const { return data() + std::size_t(y) * stride; }

        // Drops pixels and geometry.
        void Reset();

        // In-place format conversion. Same format is a no-op that still returns true.
        bool ConvertTo(PixelFormat target);

        // Flips the image vertically in place: row 0 <-> row height-1.
        void FlipVertical();
    };

    // Decode tuning. Defaults are what a UI toolkit wants: RGBA8, no CRC pass.
    struct ImageDecodeOptions {
        // Requested output format; None keeps the decoder's native format (RGBA8888 today).
        PixelFormat want = PixelFormat::RGBA8888;

        // Verify the CRC of every PNG chunk. Off by default: it is pure overhead on
        bool verifyCrc = false;

        // Flip rows top-to-bottom after decoding (texture origin at bottom-left).
        bool flipVertical = false;

        // Hard limit on width * height, guards against decompression bombs.
        uint64_t maxPixels = uint64_t(1) << 26;

        // Target output size for vector formats (SVG). 0 means the codec's
        // default. When both are non-zero they act as a bounding box; the
        // aspect ratio of the image is always preserved.
        uint32_t targetWidth = 0;
        uint32_t targetHeight = 0;

        // Color substituted for SVG "currentColor" (vector formats only).
        Color4f tint{ 0.0f, 0.0f, 0.0f, 1.0f };

        // Optional output: number of frames in the source animation (1 for
        // still images). Written by animated formats (WebP) on success;
        // untouched for formats without animation support.
        uint32_t* frameCount = nullptr;
    };

    // Header information of an image, obtainable without decoding any pixel.
    struct ImageInfo {
        ImageFormat format = ImageFormat::Unknown;
        uint32_t width = 0;
        uint32_t height = 0;
        uint32_t channels = 0;  // channels in the file, palette entries not expanded
        uint32_t bitDepth = 0;  // bits per channel in the file
        bool interlaced = false;
        uint32_t frameCount = 1; // frames in an animation; 1 for still images
    };

    // Decoding entry points.
    class ImageDecoder {
    public:
        // -- format detection ---------------------------------------------------

        // Sniffs the container format from the first bytes. Returns Unknown when the
        static ImageFormat Sniff(const uint8_t* data, std::size_t size);

        // -- decode -------------------------------------------------------------

        // Decodes an image held in memory. On success `out` holds the pixels and
        static bool Decode(const uint8_t* data, std::size_t size, Bitmap& out,
                           std::string* error = nullptr);

        static bool Decode(const uint8_t* data, std::size_t size,
                           const ImageDecodeOptions& options, Bitmap& out,
                           std::string* error = nullptr);

        // Same as Decode, reading the file first. The whole file is read because
        static bool DecodeFile(std::string_view path, Bitmap& out,
                               std::string* error = nullptr);

        static bool DecodeFile(std::string_view path, const ImageDecodeOptions& options,
                               Bitmap& out, std::string* error = nullptr);

        // -- header only --------------------------------------------------------

        // Reads the header and returns size / format without touching pixel data.
        static bool Probe(const uint8_t* data, std::size_t size, ImageInfo& info,
                          std::string* error = nullptr);

        static bool ProbeFile(std::string_view path, ImageInfo& info,
                              std::string* error = nullptr);
    };

} // namespace Kit
