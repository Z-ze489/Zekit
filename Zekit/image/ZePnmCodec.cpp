








#include "ZeImageCodec.h"

#include <cstring>
#include <vector>

namespace Kit {
namespace detail {
namespace {

struct PnmHeader {
    int type = 0;        
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t maxval = 1; 
    std::size_t dataStart = 0;
};

bool IsSpace(uint8_t c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
}


bool NextToken(const uint8_t* data, std::size_t size, std::size_t& pos, uint32_t& value) {
    while (pos < size) {
        if (IsSpace(data[pos])) {
            ++pos;
            continue;
        }
        if (data[pos] == '#') {
            while (pos < size && data[pos] != '\n') ++pos;
            continue;
        }
        break;
    }
    if (pos >= size) return false;
    if (data[pos] < '0' || data[pos] > '9') return false;

    uint64_t v = 0;
    while (pos < size && data[pos] >= '0' && data[pos] <= '9') {
        v = v * 10 + uint64_t(data[pos] - '0');
        if (v > 0xFFFFFFFFull) return false;
        ++pos;
    }
    value = uint32_t(v);
    return true;
}

bool ParseHeader(const uint8_t* data, std::size_t size, PnmHeader& h) {
    if (!data || size < 3) return false;
    if (data[0] != 'P' || data[1] < '1' || data[1] > '6') return false;
    if (!IsSpace(data[2])) return false; 

    h.type = data[1] - '0';
    std::size_t pos = 2;

    if (!NextToken(data, size, pos, h.width)) return false;
    if (!NextToken(data, size, pos, h.height)) return false;
    if (h.width == 0 || h.height == 0) return false;

    if (h.type == 1 || h.type == 4) {
        h.maxval = 1;
    } else {
        if (!NextToken(data, size, pos, h.maxval)) return false;
        if (h.maxval == 0 || h.maxval > 65535) return false;
    }

    
    
    if (h.type >= 4) {
        if (pos >= size) return false;
        if (!IsSpace(data[pos])) return false;
        if (data[pos] == '\r' && pos + 1 < size && data[pos + 1] == '\n') pos += 2;
        else ++pos;
    }
    h.dataStart = pos;

    
    
    
    if (uint64_t(h.width) * h.height > (uint64_t(1) << 30)) return false;

    const bool ascii = h.type <= 3;
    if (!ascii) {
        const uint64_t pixels = uint64_t(h.width) * h.height;
        const uint64_t bytesPerSample = h.maxval > 255 ? 2 : 1;
        if (h.type == 4) { 
            const uint64_t rowBytes = (uint64_t(h.width) + 7) / 8;
            if (rowBytes * h.height > size - h.dataStart) return false;
        } else {
            const uint64_t channels = (h.type == 6) ? 3 : 1;
            if (pixels * channels * bytesPerSample > size - h.dataStart) return false;
        }
    }
    return true;
}


inline uint8_t ScaleSample(uint32_t v, uint32_t maxval) {
    if (v > maxval) v = maxval; 
    if (maxval == 255) return uint8_t(v);
    return uint8_t((v * 255u + maxval / 2) / maxval);
}

} 

bool ProbePnm(const uint8_t* data, std::size_t size, ImageInfo& info) {
    PnmHeader h;
    if (!ParseHeader(data, size, h)) return false;

    info.format = ImageFormat::Pnm;
    info.width = h.width;
    info.height = h.height;
    info.channels = (h.type == 3 || h.type == 6) ? 3u : 1u;
    info.bitDepth = h.maxval > 255 ? 16u : 8u;
    info.interlaced = false;
    return true;
}

bool DecodePnm(const uint8_t* data, std::size_t size, const ImageDecodeOptions& options,
               Bitmap& out, std::string& err) {
    PnmHeader h;
    if (!ParseHeader(data, size, h)) {
        err = "not a PNM file";
        return false;
    }
    if (!AllocateRgba(out, h.width, h.height, options, err)) return false;

    const uint32_t w = h.width, ht = h.height;
    const bool rgb = (h.type == 3 || h.type == 6);
    std::size_t pos = h.dataStart;

    auto put = [&](uint32_t x, uint32_t y, uint8_t r, uint8_t g, uint8_t b) {
        uint8_t* p = out.pixels.data() + std::size_t(y) * out.stride + std::size_t(x) * 4;
        p[0] = r;
        p[1] = g;
        p[2] = b;
        p[3] = 255;
    };

    if (h.type == 1 || h.type == 2 || h.type == 3) { 
        const uint32_t channels = rgb ? 3 : 1;
        for (uint32_t y = 0; y < ht; ++y) {
            for (uint32_t x = 0; x < w; ++x) {
                uint32_t s[3] = {0, 0, 0};
                for (uint32_t c = 0; c < channels; ++c) {
                    if (!NextToken(data, size, pos, s[c])) {
                        err = "PNM ASCII data truncated";
                        return false;
                    }
                }
                if (h.type == 1) { 
                    uint8_t v = s[0] ? 0 : 255;
                    put(x, y, v, v, v);
                } else if (rgb) {
                    put(x, y, ScaleSample(s[0], h.maxval), ScaleSample(s[1], h.maxval),
                        ScaleSample(s[2], h.maxval));
                } else {
                    uint8_t v = ScaleSample(s[0], h.maxval);
                    put(x, y, v, v, v);
                }
            }
        }
        return true;
    }

    if (h.type == 4) { 
        const std::size_t rowBytes = (std::size_t(w) + 7) / 8;
        if (pos + rowBytes * ht > size) {
            err = "PNM bitmap data truncated";
            return false;
        }
        for (uint32_t y = 0; y < ht; ++y) {
            const uint8_t* row = data + pos + std::size_t(y) * rowBytes;
            for (uint32_t x = 0; x < w; ++x) {
                const uint8_t bit = (row[x >> 3] >> (7 - (x & 7))) & 1u;
                uint8_t v = bit ? 0 : 255;
                put(x, y, v, v, v);
            }
        }
        return true;
    }

    const uint32_t channels = rgb ? 3 : 1;
    const bool wide = h.maxval > 255;
    const std::size_t sampleBytes = wide ? 2 : 1;
    if (pos + std::size_t(w) * ht * channels * sampleBytes > size) {
        err = "PNM raster truncated";
        return false;
    }

    for (uint32_t y = 0; y < ht; ++y) {
        for (uint32_t x = 0; x < w; ++x) {
            uint32_t s[3] = {0, 255, 255};
            for (uint32_t c = 0; c < channels; ++c) {
                uint32_t v;
                if (wide) {
                    v = (uint32_t(data[pos]) << 8) | data[pos + 1];
                    pos += 2;
                } else {
                    v = data[pos++];
                }
                s[c] = ScaleSample(v, h.maxval);
            }
            if (rgb) put(x, y, uint8_t(s[0]), uint8_t(s[1]), uint8_t(s[2]));
            else put(x, y, uint8_t(s[0]), uint8_t(s[0]), uint8_t(s[0]));
        }
    }
    return true;
}

} 
} 
