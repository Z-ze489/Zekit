// ZeImageCodec.h

#pragma once

#include "ZeImageDecoder.h"

namespace Kit {

// SVG entry point (same contract as detail::DecodeSvg; RGBA8888 output).
bool DecodeSvg(const uint8_t* data, std::size_t size, const ImageDecodeOptions& options,
               std::vector<uint8_t>& outRgba, int& outW, int& outH, std::string& error);

// WebP entry point (same contract as detail::DecodeWebp; RGBA8888 output).
// Decodes lossy, lossless and alpha; animated files decode their first frame
// and report the source frame count through options.frameCount when non-null.
bool DecodeWebp(const uint8_t* data, std::size_t size, const ImageDecodeOptions& options,
                std::vector<uint8_t>& outRgba, int& outW, int& outH, std::string& error);

namespace detail {

// A codec always writes RGBA8888 and knows nothing about ImageDecodeOptions::want

bool DecodePng(const uint8_t* data, std::size_t size, const ImageDecodeOptions& options,
               Bitmap& out, std::string& error);
bool ProbePng(const uint8_t* data, std::size_t size, ImageInfo& info);

bool DecodeJpeg(const uint8_t* data, std::size_t size, const ImageDecodeOptions& options,
                Bitmap& out, std::string& error);
bool ProbeJpeg(const uint8_t* data, std::size_t size, ImageInfo& info);

bool DecodeBmp(const uint8_t* data, std::size_t size, const ImageDecodeOptions& options,
               Bitmap& out, std::string& error);
bool ProbeBmp(const uint8_t* data, std::size_t size, ImageInfo& info);

bool DecodeTga(const uint8_t* data, std::size_t size, const ImageDecodeOptions& options,
               Bitmap& out, std::string& error);
// TGA has no header signature; this probe validates the header strictly enough to
bool ProbeTga(const uint8_t* data, std::size_t size, ImageInfo& info);

bool DecodeGif(const uint8_t* data, std::size_t size, const ImageDecodeOptions& options,
               Bitmap& out, std::string& error);
bool ProbeGif(const uint8_t* data, std::size_t size, ImageInfo& info);

bool DecodeQoi(const uint8_t* data, std::size_t size, const ImageDecodeOptions& options,
               Bitmap& out, std::string& error);
bool ProbeQoi(const uint8_t* data, std::size_t size, ImageInfo& info);

bool DecodeDds(const uint8_t* data, std::size_t size, const ImageDecodeOptions& options,
               Bitmap& out, std::string& error);
bool ProbeDds(const uint8_t* data, std::size_t size, ImageInfo& info);

bool DecodePnm(const uint8_t* data, std::size_t size, const ImageDecodeOptions& options,
               Bitmap& out, std::string& error);
bool ProbePnm(const uint8_t* data, std::size_t size, ImageInfo& info);

bool DecodeHdr(const uint8_t* data, std::size_t size, const ImageDecodeOptions& options,
               Bitmap& out, std::string& error);
bool ProbeHdr(const uint8_t* data, std::size_t size, ImageInfo& info);

bool DecodePsd(const uint8_t* data, std::size_t size, const ImageDecodeOptions& options,
               Bitmap& out, std::string& error);
bool ProbePsd(const uint8_t* data, std::size_t size, ImageInfo& info);

// SVG vector codec. Always writes RGBA8888 into outRgba (outW * outH * 4 bytes).
bool DecodeSvg(const uint8_t* data, std::size_t size, const ImageDecodeOptions& options,
               std::vector<uint8_t>& outRgba, int& outW, int& outH, std::string& error);
bool ProbeSvg(const uint8_t* data, std::size_t size, ImageInfo& info);

// WebP codec (vendored libwebp decode subset). Always writes RGBA8888 into
// outRgba (outW * outH * 4 bytes). options.targetWidth/targetHeight use
// libwebp's built-in rescaling instead of a full-size decode followed by a
// second copy.
bool DecodeWebp(const uint8_t* data, std::size_t size, const ImageDecodeOptions& options,
                std::vector<uint8_t>& outRgba, int& outW, int& outH, std::string& error);
bool ProbeWebp(const uint8_t* data, std::size_t size, ImageInfo& info);

// ---- shared helpers ----

// Allocates `out` as an RGBA8888 bitmap and fills it with opaque black, applying
bool AllocateRgba(Bitmap& out, uint32_t width, uint32_t height,
                  const ImageDecodeOptions& options, std::string& error);

inline uint16_t ReadLE16(const uint8_t* p) {
    return uint16_t(uint16_t(p[0]) | (uint16_t(p[1]) << 8));
}
inline uint32_t ReadLE32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) |
           (uint32_t(p[3]) << 24);
}
inline uint16_t ReadBE16Img(const uint8_t* p) {
    return uint16_t((uint16_t(p[0]) << 8) | uint16_t(p[1]));
}
inline uint32_t ReadBE32Img(const uint8_t* p) {
    return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) |
           uint32_t(p[3]);
}

} // namespace detail
} // namespace Kit