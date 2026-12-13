









#include "ZeImageCodec.h"

#include <cmath>
#include <cstring>
#include <vector>

namespace Kit {
namespace detail {
namespace {

struct HdrHeader {
    uint32_t width = 0;
    uint32_t height = 0;
    bool topToBottom = true;
    bool leftToRight = true;
    std::size_t dataStart = 0;
};

bool ParseHeader(const uint8_t* data, std::size_t size, HdrHeader& h) {
    if (!data || size < 10) return false;
    const bool radiance = std::memcmp(data, "#?RADIANCE", 10) == 0;
    const bool rgbe = std::memcmp(data, "#?RGBE", 6) == 0;
    if (!radiance && !rgbe) return false;

    std::size_t pos = 0;
    
    bool blank = false;
    while (pos < size) {
        std::size_t end = pos;
        while (end < size && data[end] != '\n') ++end;
        std::size_t len = end - pos;
        if (len > 0 && data[pos + len - 1] == '\r') --len;
        if (len == 0) {
            pos = (end < size) ? end + 1 : end;
            blank = true;
            break;
        }
        pos = (end < size) ? end + 1 : end;
    }
    if (!blank) return false;

    
    auto token = [&](std::string& t) -> bool {
        while (pos < size && (data[pos] == ' ' || data[pos] == '\t')) ++pos;
        std::size_t start = pos;
        while (pos < size && data[pos] != ' ' && data[pos] != '\t' && data[pos] != '\n') ++pos;
        if (pos == start) return false;
        t.assign(reinterpret_cast<const char*>(data + start), pos - start);
        return true;
    };

    std::string axisY, valY, axisX, valX;
    if (!token(axisY) || !token(valY) || !token(axisX) || !token(valX)) return false;
    
    while (pos < size && data[pos] != '\n') ++pos;
    if (pos < size) ++pos;
    if (axisY.size() != 2 || axisX.size() != 2) return false;
    if (axisY[1] != 'Y' || axisX[1] != 'X') return false;
    if (axisY[0] != '-' && axisY[0] != '+') return false;
    if (axisX[0] != '-' && axisX[0] != '+') return false;

    const long w = std::strtol(valX.c_str(), nullptr, 10);
    const long ht = std::strtol(valY.c_str(), nullptr, 10);
    if (w <= 0 || ht <= 0 || w > 65535 || ht > 65535) return false;

    h.width = uint32_t(w);
    h.height = uint32_t(ht);
    h.topToBottom = axisY[0] == '-';
    h.leftToRight = axisX[0] == '+';
    h.dataStart = pos;
    return true;
}

inline uint8_t LinearToSrgb8(float v) {
    if (v <= 0.0f) return 0;
    const float s = std::pow(v, 1.0f / 2.2f) * 255.0f + 0.5f;
    return uint8_t(s < 0.0f ? 0.0f : (s > 255.0f ? 255.0f : s));
}

void RgbeToRgb(const uint8_t rgbe[4], uint8_t out[3]) {
    if (rgbe[3] == 0) {
        out[0] = out[1] = out[2] = 0;
        return;
    }
    const float f = std::ldexp(1.0f, int(rgbe[3]) - (128 + 8));
    out[0] = LinearToSrgb8(float(rgbe[0]) * f);
    out[1] = LinearToSrgb8(float(rgbe[1]) * f);
    out[2] = LinearToSrgb8(float(rgbe[2]) * f);
}


bool DecodeScanlineRle(const uint8_t* data, std::size_t size, std::size_t& pos, uint32_t width,
                       std::vector<uint8_t>& rgbe, std::string& err) {
    rgbe.assign(std::size_t(width) * 4, 0);

    if (pos + 4 > size) {
        err = "HDR scanline header truncated";
        return false;
    }
    if (data[pos] != 2 || data[pos + 1] != 2 || (data[pos + 2] & 0x80)) {
        err = "bad HDR scanline header";
        return false;
    }
    const uint32_t lineWidth = (uint32_t(data[pos + 2]) << 8) | data[pos + 3];
    pos += 4;
    if (lineWidth != width) {
        err = "HDR scanline width mismatch";
        return false;
    }

    for (int c = 0; c < 4; ++c) {
        uint32_t x = 0;
        while (x < width) {
            if (pos >= size) {
                err = "HDR RLE data truncated";
                return false;
            }
            uint32_t n = data[pos++];
            if (n > 128) {
                n -= 128;
                if (pos >= size) {
                    err = "HDR RLE run truncated";
                    return false;
                }
                if (x + n > width) {
                    err = "HDR RLE run overflows the scanline";
                    return false;
                }
                const uint8_t v = data[pos++];
                for (uint32_t i = 0; i < n; ++i) rgbe[std::size_t(x + i) * 4 + c] = v;
            } else {
                if (n == 0) {
                    err = "HDR RLE zero-length literal";
                    return false;
                }
                if (pos + n > size) {
                    err = "HDR RLE literal truncated";
                    return false;
                }
                if (x + n > width) {
                    err = "HDR RLE literal overflows the scanline";
                    return false;
                }
                for (uint32_t i = 0; i < n; ++i) {
                    rgbe[std::size_t(x + i) * 4 + c] = data[pos + i];
                }
                pos += n;
            }
            x += n;
        }
    }
    return true;
}

} 

bool ProbeHdr(const uint8_t* data, std::size_t size, ImageInfo& info) {
    HdrHeader h;
    if (!ParseHeader(data, size, h)) return false;

    info.format = ImageFormat::Hdr;
    info.width = h.width;
    info.height = h.height;
    info.channels = 3;
    info.bitDepth = 32; 
    info.interlaced = false;
    return true;
}

bool DecodeHdr(const uint8_t* data, std::size_t size, const ImageDecodeOptions& options,
               Bitmap& out, std::string& err) {
    HdrHeader h;
    if (!ParseHeader(data, size, h)) {
        err = "not a Radiance HDR file";
        return false;
    }
    if (!AllocateRgba(out, h.width, h.height, options, err)) return false;

    const bool rleVariant = h.width >= 8 && h.width <= 32767;
    std::vector<uint8_t> rgbe;
    std::size_t pos = h.dataStart;

    
    uint32_t repeat = 0;
    uint8_t last[4] = {0, 0, 0, 0};
    bool haveLast = false;

    for (uint32_t row = 0; row < h.height; ++row) {
        const bool useRle = rleVariant && pos + 4 <= size && data[pos] == 2 &&
                            data[pos + 1] == 2 && (data[pos + 2] & 0x80) == 0 &&
                            (((uint32_t(data[pos + 2]) << 8) | data[pos + 3]) == h.width);
        if (useRle) {
            if (!DecodeScanlineRle(data, size, pos, h.width, rgbe, err)) return false;
        } else {
            
            rgbe.assign(std::size_t(h.width) * 4, 0);
            uint32_t x = 0;
            while (x < h.width) {
                if (pos + 4 > size) {
                    err = "HDR pixel data truncated";
                    return false;
                }
                const uint8_t r = data[pos], g = data[pos + 1], b = data[pos + 2],
                              e = data[pos + 3];
                pos += 4;

                if (r == 1 && g == 1 && b == 1) {
                    if (!haveLast) {
                        err = "HDR old-style run without a previous pixel";
                        return false;
                    }
                    uint64_t count = uint64_t(e) << repeat;
                    if (count > h.width - x) count = h.width - x;
                    for (uint64_t i = 0; i < count; ++i) {
                        std::memcpy(&rgbe[std::size_t(x + i) * 4], last, 4);
                    }
                    x += uint32_t(count);
                    if (repeat < 24) ++repeat;
                } else {
                    repeat = 0; 
                    last[0] = r;
                    last[1] = g;
                    last[2] = b;
                    last[3] = e;
                    haveLast = true;
                    rgbe[std::size_t(x) * 4 + 0] = r;
                    rgbe[std::size_t(x) * 4 + 1] = g;
                    rgbe[std::size_t(x) * 4 + 2] = b;
                    rgbe[std::size_t(x) * 4 + 3] = e;
                    ++x;
                }
            }
        }

        const uint32_t dstY = h.topToBottom ? row : (h.height - 1 - row);
        uint8_t* dstRow = out.pixels.data() + std::size_t(dstY) * out.stride;
        for (uint32_t x = 0; x < h.width; ++x) {
            const uint32_t srcX = h.leftToRight ? x : (h.width - 1 - x);
            RgbeToRgb(&rgbe[std::size_t(srcX) * 4], dstRow + std::size_t(x) * 4);
            dstRow[std::size_t(x) * 4 + 3] = 255;
        }
    }
    return true;
}

} 
} 
