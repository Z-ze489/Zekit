





#include "ZeImageCodec.h"

#include <algorithm>
#include <cstring>

namespace Kit {
namespace detail {
namespace {

constexpr int kMaxCodes = 4096;

struct GifInfo {
    uint32_t screenW = 0;
    uint32_t screenH = 0;
    bool hasGct = false;
    uint32_t gctSize = 0;   
    uint32_t gctOffset = 0;
    uint8_t bgIndex = 0;
    
    uint32_t imgOffset = 0; 
    uint32_t imgW = 0;
    uint32_t imgH = 0;
    uint32_t left = 0;
    uint32_t top = 0;
    bool hasLct = false;
    uint32_t lctSize = 0;
    uint32_t lctOffset = 0;
    bool interlaced = false;
    uint8_t minCodeSize = 0;
    uint32_t dataOffset = 0; 
};

bool ParseFirstFrame(const uint8_t* data, std::size_t size, GifInfo& g) {
    if (!data || size < 13) return false;
    if (std::memcmp(data, "GIF87a", 6) != 0 && std::memcmp(data, "GIF89a", 6) != 0) return false;

    g.screenW = ReadLE16(data + 6);
    g.screenH = ReadLE16(data + 8);
    if (g.screenW == 0 || g.screenH == 0) return false;

    const uint8_t packed = data[10];
    g.bgIndex = data[11];
    g.hasGct = (packed & 0x80) != 0;
    g.gctSize = g.hasGct ? (2u << (packed & 0x07)) : 0;

    std::size_t pos = 13;
    if (g.hasGct) {
        if (pos + std::size_t(g.gctSize) * 3 > size) return false;
        g.gctOffset = uint32_t(pos);
        pos += std::size_t(g.gctSize) * 3;
    }

    auto skipSubBlocks = [&](std::size_t& p) -> bool {
        while (p < size) {
            const uint8_t n = data[p++];
            if (n == 0) return true;
            if (p + n > size) return false;
            p += n;
        }
        return false;
    };

    while (pos < size) {
        const uint8_t block = data[pos++];

        if (block == 0x3B) return false; 

        if (block == 0x21) { 
            if (pos >= size) return false;
            pos++; 
            if (!skipSubBlocks(pos)) return false;
            continue;
        }

        if (block != 0x2C) return false; 

        if (pos + 9 > size) return false;
        g.imgOffset = uint32_t(pos - 1);
        g.left = ReadLE16(data + pos);
        g.top = ReadLE16(data + pos + 2);
        g.imgW = ReadLE16(data + pos + 4);
        g.imgH = ReadLE16(data + pos + 6);
        const uint8_t imgPacked = data[pos + 8];
        pos += 9;

        g.hasLct = (imgPacked & 0x80) != 0;
        g.lctSize = g.hasLct ? (2u << (imgPacked & 0x07)) : 0;
        g.interlaced = (imgPacked & 0x40) != 0;

        if (g.imgW == 0 || g.imgH == 0) return false;
        if (g.left + g.imgW > g.screenW || g.top + g.imgH > g.screenH) {
            
            g.screenW = std::max<uint32_t>(g.screenW, g.left + g.imgW);
            g.screenH = std::max<uint32_t>(g.screenH, g.top + g.imgH);
        }
        if (g.hasLct) {
            if (pos + std::size_t(g.lctSize) * 3 > size) return false;
            g.lctOffset = uint32_t(pos);
            pos += std::size_t(g.lctSize) * 3;
        }
        if (pos >= size) return false;
        g.minCodeSize = data[pos++];
        if (g.minCodeSize < 2 || g.minCodeSize > 8) return false;
        g.dataOffset = uint32_t(pos);
        return true;
    }
    return false;
}


bool CollectBlocks(const uint8_t* data, std::size_t size, std::size_t pos,
                   std::vector<uint8_t>& out) {
    out.clear();
    while (pos < size) {
        const uint8_t n = data[pos++];
        if (n == 0) return true;
        if (pos + n > size) return false;
        out.insert(out.end(), data + pos, data + pos + n);
        pos += n;
    }
    return false;
}


bool LzwDecode(const std::vector<uint8_t>& src, int minCodeSize, std::vector<uint8_t>& pixels,
               std::size_t expected) {
    const int clearCode = 1 << minCodeSize;
    const int endCode = clearCode + 1;

    uint16_t prefix[kMaxCodes];
    uint8_t suffix[kMaxCodes];
    uint8_t first[kMaxCodes];
    for (int i = 0; i < clearCode; ++i) {
        prefix[i] = 0xFFFF;
        suffix[i] = uint8_t(i);
        first[i] = uint8_t(i);
    }

    pixels.clear();
    pixels.reserve(expected);

    int codeSize = minCodeSize + 1;
    int next = endCode + 1;
    int prev = -1;

    std::size_t bitPos = 0;
    const std::size_t totalBits = src.size() * 8;

    std::vector<uint8_t> stack;
    stack.reserve(kMaxCodes);

    while (bitPos + std::size_t(codeSize) <= totalBits) {
        int code = 0;
        for (int i = 0; i < codeSize; ++i) {
            const std::size_t bit = bitPos + std::size_t(i);
            if (src[bit >> 3] & (1u << (bit & 7))) code |= 1 << i;
        }
        bitPos += std::size_t(codeSize);

        if (code == clearCode) {
            codeSize = minCodeSize + 1;
            next = endCode + 1;
            prev = -1;
            continue;
        }
        if (code == endCode) break;

        if (code > next) return false; 

        
        stack.clear();
        int walk = code;
        if (code == next) {
            if (prev < 0) return false;
            stack.push_back(first[prev]);
            walk = prev;
        }
        int guard = 0;
        while (walk >= 0 && walk != 0xFFFF && guard++ <= kMaxCodes) {
            stack.push_back(suffix[walk]);
            walk = (prefix[walk] == 0xFFFF) ? -1 : int(prefix[walk]);
        }
        for (std::size_t i = stack.size(); i-- > 0;) {
            if (pixels.size() < expected) pixels.push_back(stack[i]);
        }

        if (prev >= 0 && next < kMaxCodes) {
            prefix[next] = uint16_t(prev);
            suffix[next] = stack.empty() ? 0 : stack.back();
            first[next] = first[prev];
            ++next;
            if (next == (1 << codeSize) && codeSize < 12) ++codeSize;
        }
        prev = code;

        if (pixels.size() >= expected) break;
    }
    return pixels.size() >= expected;
}

} 

bool ProbeGif(const uint8_t* data, std::size_t size, ImageInfo& info) {
    GifInfo g;
    if (!ParseFirstFrame(data, size, g)) return false;

    info.format = ImageFormat::Gif;
    info.width = g.imgW;
    info.height = g.imgH;
    info.channels = 1;
    info.bitDepth = 8;
    info.interlaced = g.interlaced;
    return true;
}

bool DecodeGif(const uint8_t* data, std::size_t size, const ImageDecodeOptions& options,
               Bitmap& out, std::string& err) {
    GifInfo g;
    if (!ParseFirstFrame(data, size, g)) {
        err = "not a GIF file";
        return false;
    }

    
    
    if (!AllocateRgba(out, g.screenW, g.screenH, options, err)) return false;
    std::memset(out.pixels.data(), 0, out.pixels.size());

    const bool useLocal = g.hasLct;
    const uint32_t tableSize = useLocal ? g.lctSize : g.gctSize;
    const uint32_t tableOffset = useLocal ? g.lctOffset : g.gctOffset;
    if (tableSize == 0 || tableOffset == 0) {
        err = "GIF has no color table";
        return false;
    }

    
    
    int transparent = -1;
    {
        std::size_t pos = 13 + (g.hasGct ? std::size_t(g.gctSize) * 3 : 0);
        while (pos + 2 < size) {
            if (data[pos] == 0x21 && data[pos + 1] == 0xF9) {
                const uint8_t len = data[pos + 2];
                if (len >= 4 && pos + 3 + len <= size) {
                    const uint8_t flags = data[pos + 3];
                    if (flags & 0x01) transparent = int(data[pos + 6]);
                }
            }
            if (data[pos] == 0x2C) break;
            
            std::size_t p = pos + 2;
            while (p < size && data[p] != 0) {
                p += std::size_t(data[p]) + 1;
            }
            pos = p + 1;
        }
    }

    std::vector<uint8_t> lzw;
    if (!CollectBlocks(data, size, g.dataOffset, lzw)) {
        err = "GIF LZW data truncated";
        return false;
    }

    std::vector<uint8_t> indices;
    if (!LzwDecode(lzw, int(g.minCodeSize), indices, std::size_t(g.imgW) * g.imgH)) {
        err = "GIF LZW decode failed";
        return false;
    }

    
    static const int kPassStart[4] = {0, 4, 2, 1};
    static const int kPassStep[4] = {8, 8, 4, 2};
    std::vector<uint32_t> rowOrder;
    if (g.interlaced) {
        rowOrder.reserve(g.imgH);
        for (int p = 0; p < 4; ++p) {
            for (uint32_t y = uint32_t(kPassStart[p]); y < g.imgH; y += uint32_t(kPassStep[p])) {
                rowOrder.push_back(y);
            }
        }
    }

    for (uint32_t y = 0; y < g.imgH; ++y) {
        const uint32_t dstY = g.interlaced ? rowOrder[y] : y;
        const uint8_t* src = indices.data() + std::size_t(y) * g.imgW;
        uint8_t* dst = out.pixels.data() + std::size_t(g.top + dstY) * out.stride +
                       std::size_t(g.left) * 4;

        for (uint32_t x = 0; x < g.imgW; ++x) {
            const int idx = src[x];
            uint8_t* d = dst + std::size_t(x) * 4;
            if (idx < int(tableSize)) {
                const uint8_t* c = data + tableOffset + std::size_t(idx) * 3;
                d[0] = c[0];
                d[1] = c[1];
                d[2] = c[2];
            } else {
                d[0] = d[1] = d[2] = 0;
            }
            d[3] = (idx == transparent) ? 0 : 255;
        }
    }
    return true;
}

} 
} 