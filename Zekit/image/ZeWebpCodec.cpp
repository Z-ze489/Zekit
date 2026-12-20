// ZeWebpCodec.cpp
// WebP decoder built on the vendored libwebp 1.4.0 decode subset.
//
// Hardening model: the RIFF/WebP container is parsed and validated before
// libwebp sees any bitstream. Declared canvas/frame sizes are checked against
// the limits, against the embedded VP8/VP8L headers and against the actual
// chunk boundaries, so malformed or truncated files fail cheaply with a
// warning instead of allocating or decoding bogus dimensions.
//
// Animated files are decoded from their first ANMF frame only (straight onto
// a transparent canvas); the total frame count is still reported through
// ImageDecodeOptions::frameCount and ImageInfo::frameCount.

#include "ZeImageCodec.h"
#include "include/ZeLog.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <new>
#include <string>
#include <utility>
#include <vector>

#include "../third_party/libwebp/src/webp/decode.h"

namespace Kit {
namespace detail {
namespace {

constexpr std::size_t kMaxSourceBytes = 4u * 1024u * 1024u;
constexpr uint32_t kMaxDimension = 16384;
constexpr uint64_t kPixelBudget = 4096ull * 4096ull;
constexpr uint32_t kMaxAnimFrames = 512;
constexpr uint32_t kVp8xChunkSize = 10;
constexpr uint32_t kAnimChunkSize = 6;
constexpr uint32_t kAnmfFrameHeaderSize = 16;
constexpr uint32_t kReservedVp8xFlags = ~uint32_t(0x3E); // bits 0,6,7 + reserved bytes

inline uint32_t ReadLE24(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16);
}

bool Reject(std::string& err, const std::string& msg) {
    err = msg;
    ZEKIT_LOGW("image", "webp rejected: %s", msg.c_str());
    return false;
}

bool FourCC(const uint8_t* p, const char tag[4]) {
    return std::memcmp(p, tag, 4) == 0;
}

struct ImageChunkInfo {
    bool lossless = false;
    bool alpha = false;
    uint32_t width = 0;
    uint32_t height = 0;
};

// Validates the first bytes of a VP8 / VP8L chunk payload and extracts its
// intrinsic dimensions. Mirrors libwebp's own header checks so inconsistent
// or truncated streams are rejected before decoding.
bool ParseImageChunk(const uint8_t* tag, const uint8_t* payload, std::size_t size,
                     ImageChunkInfo& out, std::string& err) {
    if (FourCC(tag, "VP8 ")) {
        if (size < 10) return Reject(err, "VP8 chunk is truncated");
        if (payload[3] != 0x9d || payload[4] != 0x01 || payload[5] != 0x2a) {
            return Reject(err, "bad VP8 start code");
        }
        const uint32_t bits = uint32_t(payload[0]) | (uint32_t(payload[1]) << 8) |
                              (uint32_t(payload[2]) << 16);
        if ((bits & 1u) != 0) return Reject(err, "VP8 frame is not a keyframe");
        if (((bits >> 1) & 7u) > 3u) return Reject(err, "unsupported VP8 profile");
        if (((bits >> 4) & 1u) == 0) return Reject(err, "VP8 frame is invisible");
        const uint32_t partition = bits >> 5;
        if (partition >= size) return Reject(err, "VP8 partition length is invalid");
        const uint32_t w = (uint32_t(payload[6]) | (uint32_t(payload[7]) << 8)) & 0x3FFFu;
        const uint32_t h = (uint32_t(payload[8]) | (uint32_t(payload[9]) << 8)) & 0x3FFFu;
        if (w == 0 || h == 0) return Reject(err, "bad VP8 dimensions");
        if (w > kMaxDimension || h > kMaxDimension) {
            return Reject(err, "webp dimensions exceed 16384");
        }
        out.lossless = false;
        out.alpha = false;
        out.width = w;
        out.height = h;
        return true;
    }
    if (FourCC(tag, "VP8L")) {
        if (size < 5) return Reject(err, "VP8L chunk is truncated");
        if (payload[0] != 0x2f) return Reject(err, "bad VP8L signature");
        const uint32_t bits = ReadLE32(payload + 1);
        if (((bits >> 29) & 7u) != 0) return Reject(err, "unsupported VP8L version");
        const uint32_t w = (bits & 0x3FFFu) + 1u;
        const uint32_t h = ((bits >> 14) & 0x3FFFu) + 1u;
        if (w > kMaxDimension || h > kMaxDimension) {
            return Reject(err, "webp dimensions exceed 16384");
        }
        out.lossless = true;
        out.alpha = ((bits >> 28) & 1u) != 0;
        out.width = w;
        out.height = h;
        return true;
    }
    return Reject(err, "unknown image chunk");
}

struct ParsedWebp {
    uint32_t width = 0;
    uint32_t height = 0;
    bool hasAlpha = false;
    bool animation = false;
    uint32_t frameCount = 1;
    bool framesOverLimit = false;

    // Animated first frame (points into the caller's buffer).
    uint32_t frameX = 0;
    uint32_t frameY = 0;
    uint32_t frameWidth = 0;
    uint32_t frameHeight = 0;
    bool frameAlpha = false;
    const uint8_t* frameFragment = nullptr;
    std::size_t frameFragmentSize = 0;
};

bool ParseWebpContainer(const uint8_t* data, std::size_t size, ParsedWebp& out,
                        std::string& err) {
    out = ParsedWebp{};
    if (!data || size == 0) return Reject(err, "empty input");
    if (size > kMaxSourceBytes) {
        return Reject(err, "source too large (" + std::to_string(size) +
                               " bytes > " + std::to_string(kMaxSourceBytes) + ")");
    }
    if (size < 12) return Reject(err, "truncated WEBP header");
    if (std::memcmp(data, "RIFF", 4) != 0 || std::memcmp(data + 8, "WEBP", 4) != 0) {
        return Reject(err, "bad WEBP RIFF signature");
    }
    const uint32_t riffSize = ReadLE32(data + 4);
    const uint64_t riffEnd = uint64_t(8) + uint64_t(riffSize);
    if (riffSize < 4 || riffEnd != size) {
        return Reject(err, "RIFF size does not match the file size");
    }

    bool sawVp8x = false;
    uint32_t canvasW = 0, canvasH = 0;
    bool vp8xAlpha = false;
    bool animFlag = false;
    bool sawAnim = false;

    bool stillFound = false;
    uint32_t stillW = 0, stillH = 0;
    bool stillAlpha = false;
    bool stillLossless = false;
    bool stillAlphSeen = false;

    uint32_t animFrames = 0;
    uint32_t firstFrameX = 0, firstFrameY = 0, firstFrameW = 0, firstFrameH = 0;
    bool firstFrameAlpha = false;
    const uint8_t* firstFragment = nullptr;
    std::size_t firstFragmentSize = 0;

    std::size_t pos = 12;
    while (pos < riffEnd) {
        if (riffEnd - pos < 8) return Reject(err, "truncated chunk header");
        const uint8_t* tag = data + pos;
        const uint32_t chunkSize = ReadLE32(data + pos + 4);
        const std::size_t payloadPos = pos + 8;
        if (chunkSize > riffEnd - payloadPos) {
            return Reject(err, "chunk exceeds the RIFF container");
        }
        const std::size_t padded = std::size_t(chunkSize) + (chunkSize & 1u);
        if (padded > riffEnd - payloadPos) {
            return Reject(err, "chunk padding exceeds the RIFF container");
        }
        const uint8_t* payload = data + payloadPos;

        if (FourCC(tag, "VP8X")) {
            if (pos != 12) return Reject(err, "VP8X chunk is not first");
            if (sawVp8x) return Reject(err, "duplicate VP8X chunk");
            if (chunkSize != kVp8xChunkSize) return Reject(err, "bad VP8X chunk size");
            const uint32_t flags32 = ReadLE32(payload);
            if ((flags32 & kReservedVp8xFlags) != 0) {
                return Reject(err, "VP8X reserved flag bits are set");
            }
            const uint32_t flags = payload[0];
            canvasW = ReadLE24(payload + 4) + 1u;
            canvasH = ReadLE24(payload + 7) + 1u;
            if (canvasW > kMaxDimension || canvasH > kMaxDimension) {
                return Reject(err, "webp canvas dimensions exceed 16384");
            }
            animFlag = (flags & 0x02u) != 0;
            vp8xAlpha = (flags & 0x10u) != 0;
            sawVp8x = true;
        } else if (FourCC(tag, "VP8 ") || FourCC(tag, "VP8L")) {
            if (animFlag) return Reject(err, "image chunk at top level of an animation");
            if (stillFound) return Reject(err, "multiple image chunks in a still image");
            ImageChunkInfo info;
            if (!ParseImageChunk(tag, payload, chunkSize, info, err)) return false;
            if (stillAlphSeen && info.lossless) {
                return Reject(err, "ALPH chunk paired with a lossless bitstream");
            }
            if (sawVp8x) {
                if (canvasW != info.width || canvasH != info.height) {
                    return Reject(err, "VP8X canvas size does not match the image size");
                }
            }
            stillW = info.width;
            stillH = info.height;
            stillAlpha = info.alpha || stillAlphSeen;
            stillLossless = info.lossless;
            stillFound = true;
        } else if (FourCC(tag, "ALPH")) {
            if (animFlag) return Reject(err, "ALPH chunk at top level of an animation");
            if (stillFound) return Reject(err, "ALPH chunk after the image chunk");
            if (stillAlphSeen) return Reject(err, "duplicate ALPH chunk");
            if (chunkSize < 1) return Reject(err, "empty ALPH chunk");
            stillAlphSeen = true;
            stillAlpha = true;
        } else if (FourCC(tag, "ANIM")) {
            if (!animFlag) return Reject(err, "ANIM chunk without the animation flag");
            if (sawAnim) return Reject(err, "duplicate ANIM chunk");
            if (chunkSize != kAnimChunkSize) return Reject(err, "bad ANIM chunk size");
            sawAnim = true;
        } else if (FourCC(tag, "ANMF")) {
            if (!animFlag) return Reject(err, "ANMF chunk without the animation flag");
            if (!sawVp8x) return Reject(err, "ANMF chunk without a VP8X header");
            if (!sawAnim) return Reject(err, "ANMF chunk before the ANIM chunk");
            if (chunkSize < kAnmfFrameHeaderSize) {
                return Reject(err, "ANMF frame chunk is truncated");
            }
            const uint32_t fx = ReadLE24(payload + 0) * 2u;
            const uint32_t fy = ReadLE24(payload + 3) * 2u;
            const uint32_t fw = ReadLE24(payload + 6) + 1u;
            const uint32_t fh = ReadLE24(payload + 9) + 1u;
            const uint32_t flags = payload[15];
            if ((flags & 0xFCu) != 0) return Reject(err, "ANMF reserved flag bits are set");
            if (fw > kMaxDimension || fh > kMaxDimension) {
                return Reject(err, "webp frame dimensions exceed 16384");
            }
            if (uint64_t(fx) + fw > canvasW || uint64_t(fy) + fh > canvasH) {
                return Reject(err, "ANMF frame rectangle exceeds the canvas");
            }
            if (animFrames == std::numeric_limits<uint32_t>::max()) {
                return Reject(err, "too many animation frames");
            }
            const uint32_t frameIndex = animFrames++;

            bool subAlphSeen = false;
            bool subImageSeen = false;
            bool subLossless = false;
            bool subAlpha = false;
            uint32_t subW = 0, subH = 0;

            std::size_t subPos = kAnmfFrameHeaderSize;
            while (subPos < chunkSize) {
                if (chunkSize - subPos < 8) {
                    return Reject(err, "truncated ANMF subchunk header");
                }
                const uint8_t* subTag = payload + subPos;
                const uint32_t subSize = ReadLE32(payload + subPos + 4);
                if (subSize > chunkSize - subPos - 8) {
                    return Reject(err, "ANMF subchunk overruns the frame");
                }
                const std::size_t subPadded = std::size_t(subSize) + (subSize & 1u);
                if (subPadded > chunkSize - subPos - 8) {
                    return Reject(err, "ANMF subchunk padding overruns the frame");
                }
                const uint8_t* subData = payload + subPos + 8;
                if (FourCC(subTag, "ANMF") || FourCC(subTag, "VP8X")) {
                    return Reject(err, "nested container chunk inside ANMF");
                }
                if (FourCC(subTag, "ALPH")) {
                    if (subAlphSeen) return Reject(err, "duplicate ALPH chunk in ANMF");
                    if (subImageSeen) return Reject(err, "ALPH chunk after the image chunk");
                    if (subSize < 1) return Reject(err, "empty ALPH chunk in ANMF");
                    subAlphSeen = true;
                    subAlpha = true;
                } else if (FourCC(subTag, "VP8 ") || FourCC(subTag, "VP8L")) {
                    if (subImageSeen) return Reject(err, "multiple image chunks in ANMF");
                    ImageChunkInfo info;
                    if (!ParseImageChunk(subTag, subData, subSize, info, err)) return false;
                    if (info.lossless && subAlphSeen) {
                        return Reject(err, "ALPH chunk paired with a lossless frame");
                    }
                    if (info.width != fw || info.height != fh) {
                        return Reject(err, "ANMF frame size does not match the bitstream");
                    }
                    subImageSeen = true;
                    subLossless = info.lossless;
                    subW = info.width;
                    subH = info.height;
                    if (info.alpha) subAlpha = true;
                }
                subPos += 8 + subPadded;
            }
            if (!subImageSeen) return Reject(err, "ANMF frame has no image chunk");
            (void)subLossless;
            (void)subW;
            (void)subH;

            if (frameIndex == 0) {
                firstFrameX = fx;
                firstFrameY = fy;
                firstFrameW = fw;
                firstFrameH = fh;
                firstFrameAlpha = subAlpha;
                firstFragment = payload + kAnmfFrameHeaderSize;
                firstFragmentSize = chunkSize - kAnmfFrameHeaderSize;
            }
        } else {
            // ICCP / EXIF / XMP and unknown chunks are ignored after the
            // bounds checks above.
        }
        pos = payloadPos + padded;
    }

    if (animFlag) {
        if (!sawAnim) return Reject(err, "animation is missing the ANIM chunk");
        if (animFrames == 0) return Reject(err, "animation has 0 frames");
        if (!firstFragment || firstFragmentSize == 0) {
            return Reject(err, "animation first frame is empty");
        }
        out.animation = true;
        out.width = canvasW;
        out.height = canvasH;
        out.hasAlpha = vp8xAlpha || firstFrameAlpha;
        out.frameCount = animFrames;
        out.framesOverLimit = animFrames > kMaxAnimFrames;
        out.frameX = firstFrameX;
        out.frameY = firstFrameY;
        out.frameWidth = firstFrameW;
        out.frameHeight = firstFrameH;
        out.frameAlpha = firstFrameAlpha;
        out.frameFragment = firstFragment;
        out.frameFragmentSize = firstFragmentSize;
        return true;
    }

    if (!stillFound) return Reject(err, "no image data");
    out.animation = false;
    out.width = stillW;
    out.height = stillH;
    out.hasAlpha = vp8xAlpha || stillAlpha;
    out.frameCount = 1;
    (void)stillLossless;
    return true;
}

bool ComputeOutputSize(uint32_t srcW, uint32_t srcH, const ImageDecodeOptions& options,
                       uint32_t& outW, uint32_t& outH, std::string& err) {
    double w = double(srcW);
    double h = double(srcH);
    const bool hasTW = options.targetWidth > 0;
    const bool hasTH = options.targetHeight > 0;
    if (hasTW || hasTH) {
        double scale = 1.0;
        if (hasTW && hasTH) {
            scale = std::min(double(options.targetWidth) / w,
                             double(options.targetHeight) / h);
        } else if (hasTW) {
            scale = double(options.targetWidth) / w;
        } else {
            scale = double(options.targetHeight) / h;
        }
        w *= scale;
        h *= scale;
    }
    if (!std::isfinite(w) || !std::isfinite(h) || !(w > 0.0) || !(h > 0.0)) {
        return Reject(err, "webp target dimensions are invalid");
    }
    long long iw = std::max(1LL, std::llround(w));
    long long ih = std::max(1LL, std::llround(h));

    if (uint64_t(iw) * uint64_t(ih) > kPixelBudget) {
        const double scale = std::sqrt(double(kPixelBudget) /
                                       (double(iw) * double(ih)));
        iw = std::max(1LL, static_cast<long long>(std::floor(double(iw) * scale)));
        ih = std::max(1LL, static_cast<long long>(std::floor(double(ih) * scale)));
        while (uint64_t(iw) * uint64_t(ih) > kPixelBudget) {
            if (iw >= ih) --iw; else --ih;
            if (iw < 1) iw = 1;
            if (ih < 1) ih = 1;
        }
        ZEKIT_LOGW("image", "webp pixel budget exceeded; clamped to %lldx%lld", iw, ih);
    }
    if (iw > static_cast<long long>(kMaxDimension) ||
        ih > static_cast<long long>(kMaxDimension)) {
        return Reject(err, "webp output dimensions exceed 16384");
    }
    const uint64_t pixels = uint64_t(iw) * uint64_t(ih);
    if (options.maxPixels != 0 && pixels > options.maxPixels) {
        return Reject(err, "image exceeds the pixel limit");
    }
    outW = static_cast<uint32_t>(iw);
    outH = static_cast<uint32_t>(ih);
    return true;
}

struct DecBufferGuard {
    WebPDecoderConfig* config;
    ~DecBufferGuard() {
        if (config) WebPFreeDecBuffer(&config->output);
    }
};

bool RunLibwebpDecode(const uint8_t* data, std::size_t size,
                      uint32_t srcW, uint32_t srcH,
                      uint32_t outW, uint32_t outH,
                      uint8_t* dst, std::size_t dstStride, std::size_t dstSize,
                      std::string& err) {
    WebPDecoderConfig config;
    if (!WebPInitDecoderConfig(&config)) {
        return Reject(err, "libwebp configuration init failed");
    }
    DecBufferGuard guard{ &config };
    config.options.use_threads = 0;
    config.output.colorspace = MODE_RGBA; // straight (non-premultiplied) alpha
    config.output.is_external_memory = 1;
    config.output.u.RGBA.rgba = dst;
    config.output.u.RGBA.stride = static_cast<int>(dstStride);
    config.output.u.RGBA.size = dstSize;
    if (outW != srcW || outH != srcH) {
        config.options.use_scaling = 1;
        config.options.scaled_width = static_cast<int>(outW);
        config.options.scaled_height = static_cast<int>(outH);
    }
    const VP8StatusCode status = WebPDecode(data, size, &config);
    if (status != VP8_STATUS_OK) {
        return Reject(err, "libwebp decode failed (status=" +
                               std::to_string(int(status)) + ")");
    }
    if (config.output.width != static_cast<int>(outW) ||
        config.output.height != static_cast<int>(outH)) {
        return Reject(err, "libwebp returned unexpected dimensions");
    }
    return true;
}

} // namespace

bool ProbeWebp(const uint8_t* data, std::size_t size, ImageInfo& info) {
    ParsedWebp parsed;
    std::string err;
    if (!ParseWebpContainer(data, size, parsed, err)) return false;
    info.format = ImageFormat::Webp;
    info.width = parsed.width;
    info.height = parsed.height;
    info.channels = parsed.hasAlpha ? 4 : 3;
    info.bitDepth = 8;
    info.interlaced = false;
    info.frameCount = parsed.frameCount;
    return true;
}

bool DecodeWebp(const uint8_t* data, std::size_t size, const ImageDecodeOptions& options,
                std::vector<uint8_t>& outRgba, int& outW, int& outH, std::string& err) {
    outRgba.clear();
    outW = 0;
    outH = 0;
    err.clear();

    ParsedWebp parsed;
    if (!ParseWebpContainer(data, size, parsed, err)) return false;
    if (parsed.framesOverLimit) {
        ZEKIT_LOGW("image",
                   "webp animation has %u frames (limit %u); decoding first frame only",
                   parsed.frameCount, kMaxAnimFrames);
    }
    if (parsed.frameCount > kMaxAnimFrames) {
        // Only the first frame is decoded; the parsed container is still
        // validated end to end and the reported count stays accurate.
    }

    uint32_t targetW = 0, targetH = 0;
    if (!ComputeOutputSize(parsed.width, parsed.height, options, targetW, targetH, err)) {
        return false;
    }

    try {
        outRgba.assign(std::size_t(targetW) * std::size_t(targetH) * 4u, 0);
    } catch (const std::bad_alloc&) {
        return Reject(err, "out of memory allocating the output buffer");
    } catch (const std::length_error&) {
        return Reject(err, "webp output dimensions are out of range");
    }

    if (!parsed.animation) {
        if (!RunLibwebpDecode(data, size, parsed.width, parsed.height,
                              targetW, targetH, outRgba.data(),
                              std::size_t(targetW) * 4u, outRgba.size(), err)) {
            outRgba.clear();
            return false;
        }
    } else {
        // Scale the first frame rectangle in canvas coordinates and decode it
        // straight into its destination slot on the transparent canvas. This
        // uses libwebp's built-in rescaling and never allocates a full-size
        // intermediate for scaled requests.
        const double sx = double(targetW) / double(parsed.width);
        const double sy = double(targetH) / double(parsed.height);
        long long fx = std::llround(double(parsed.frameX) * sx);
        long long fy = std::llround(double(parsed.frameY) * sy);
        long long fw = std::llround(double(parsed.frameWidth) * sx);
        long long fh = std::llround(double(parsed.frameHeight) * sy);
        fx = std::clamp(fx, 0LL, static_cast<long long>(targetW) - 1);
        fy = std::clamp(fy, 0LL, static_cast<long long>(targetH) - 1);
        fw = std::clamp(fw, 1LL, static_cast<long long>(targetW) - fx);
        fh = std::clamp(fh, 1LL, static_cast<long long>(targetH) - fy);

        const std::size_t stride = std::size_t(targetW) * 4u;
        const std::size_t offset = std::size_t(fy) * stride + std::size_t(fx) * 4u;
        if (offset >= outRgba.size()) {
            outRgba.clear();
            return Reject(err, "webp first frame offset is out of range");
        }
        if (!RunLibwebpDecode(parsed.frameFragment, parsed.frameFragmentSize,
                              parsed.frameWidth, parsed.frameHeight,
                              static_cast<uint32_t>(fw), static_cast<uint32_t>(fh),
                              outRgba.data() + offset, stride,
                              outRgba.size() - offset, err)) {
            outRgba.clear();
            return false;
        }
    }

    if (options.frameCount) *options.frameCount = parsed.frameCount;
    outW = static_cast<int>(targetW);
    outH = static_cast<int>(targetH);
    return true;
}

} // namespace detail

bool DecodeWebp(const uint8_t* data, std::size_t size, const ImageDecodeOptions& options,
                std::vector<uint8_t>& outRgba, int& outW, int& outH, std::string& err) {
    return detail::DecodeWebp(data, size, options, outRgba, outW, outH, err);
}

} // namespace Kit
