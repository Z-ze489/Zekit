








#include "ZeImageCodec.h"

#include <cstring>

namespace Kit {
namespace detail {
namespace {

struct DdsInfo {
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t pitch = 0;
    uint32_t mipCount = 1;
    uint32_t fourCC = 0;
    uint32_t bitCount = 0;
    uint32_t maskR = 0, maskG = 0, maskB = 0, maskA = 0;
    uint32_t dataOffset = 128;
    uint32_t dxgiFormat = 0;
    bool hasDx10 = false;
};

bool ParseHeader(const uint8_t* data, std::size_t size, DdsInfo& d) {
    if (!data || size < 128 || std::memcmp(data, "DDS ", 4) != 0) return false;

    d.height = ReadLE32(data + 12);
    d.width = ReadLE32(data + 16);
    d.pitch = ReadLE32(data + 20);
    d.mipCount = ReadLE32(data + 28);
    if (d.mipCount == 0) d.mipCount = 1;

    if (ReadLE32(data + 76) != 32) return false; 
    d.fourCC = ReadLE32(data + 84);
    d.bitCount = ReadLE32(data + 88);
    d.maskR = ReadLE32(data + 92);
    d.maskG = ReadLE32(data + 96);
    d.maskB = ReadLE32(data + 100);
    d.maskA = ReadLE32(data + 104);

    if (d.width == 0 || d.height == 0) return false;

    if (d.fourCC == 0x30315844u) { 
        if (size < 148) return false;
        d.hasDx10 = true;
        d.dxgiFormat = ReadLE32(data + 128);
        d.dataOffset = 148;
    }
    return true;
}

void Unpack565(uint32_t c, uint8_t out[4]) {
    const uint32_t r = (c >> 11) & 0x1F, g = (c >> 5) & 0x3F, b = c & 0x1F;
    out[0] = uint8_t((r << 3) | (r >> 2));
    out[1] = uint8_t((g << 2) | (g >> 4));
    out[2] = uint8_t((b << 3) | (b >> 2));
    out[3] = 255;
}


void DecodeColorBlock(const uint8_t* p, bool forceFourColor, uint8_t out[16][4]) {
    const uint32_t c0 = ReadLE16(p);
    const uint32_t c1 = ReadLE16(p + 2);
    const uint32_t bits = ReadLE32(p + 4);

    uint8_t pal[4][4];
    Unpack565(c0, pal[0]);
    Unpack565(c1, pal[1]);

    if (c0 > c1 || forceFourColor) {
        for (int i = 0; i < 3; ++i) {
            pal[2][i] = uint8_t((2 * pal[0][i] + pal[1][i] + 1) / 3);
            pal[3][i] = uint8_t((pal[0][i] + 2 * pal[1][i] + 1) / 3);
        }
        pal[2][3] = 255;
        pal[3][3] = 255;
    } else {
        for (int i = 0; i < 3; ++i) pal[2][i] = uint8_t((pal[0][i] + pal[1][i]) / 2);
        pal[2][3] = 255;
        
        pal[3][0] = pal[3][1] = pal[3][2] = 0;
        pal[3][3] = 0;
    }

    for (int k = 0; k < 16; ++k) {
        std::memcpy(out[k], pal[(bits >> (2 * k)) & 0x3], 4);
    }
}

void DecodeAlphaBlockBc3(const uint8_t* p, uint8_t out[16]) {
    const int a0 = p[0], a1 = p[1];
    uint64_t bits = 0;
    for (int i = 0; i < 6; ++i) bits |= uint64_t(p[2 + i]) << (8 * i);

    int table[8];
    table[0] = a0;
    table[1] = a1;
    if (a0 > a1) {
        for (int i = 1; i <= 6; ++i) {
            table[1 + i] = ((7 - i) * a0 + i * a1) / 7;
        }
    } else {
        for (int i = 1; i <= 4; ++i) {
            table[1 + i] = ((5 - i) * a0 + i * a1) / 5;
        }
        table[6] = 0;
        table[7] = 255;
    }
    for (int k = 0; k < 16; ++k) out[k] = uint8_t(table[(bits >> (3 * k)) & 0x7]);
}

} 

bool ProbeDds(const uint8_t* data, std::size_t size, ImageInfo& info) {
    DdsInfo d;
    if (!ParseHeader(data, size, d)) return false;

    info.format = ImageFormat::Dds;
    info.width = d.width;
    info.height = d.height;
    info.channels = (d.fourCC == 0 && d.bitCount <= 24) ? 3u : 4u;
    info.bitDepth = d.bitCount ? d.bitCount : 4; 
    info.interlaced = false;
    return true;
}

bool DecodeDds(const uint8_t* data, std::size_t size, const ImageDecodeOptions& options,
               Bitmap& out, std::string& err) {
    DdsInfo d;
    if (!ParseHeader(data, size, d)) {
        err = "not a DDS file";
        return false;
    }
    if (!AllocateRgba(out, d.width, d.height, options, err)) return false;

    enum class Kind { Bc1, Bc2, Bc3, Raw, Unsupported } kind = Kind::Unsupported;

    if (d.fourCC == 0x31545844u) kind = Kind::Bc1;      
    else if (d.fourCC == 0x33545844u) kind = Kind::Bc2; 
    else if (d.fourCC == 0x35545844u) kind = Kind::Bc3; 
    else if (d.fourCC == 0) kind = Kind::Raw;
    else if (d.hasDx10) {
        switch (d.dxgiFormat) {
            case 71: case 72: kind = Kind::Bc1; break;
            case 74: case 75: kind = Kind::Bc2; break;
            case 77: case 78: kind = Kind::Bc3; break;
            default: kind = Kind::Unsupported; break;
        }
    }

    const uint8_t* pixels = data + d.dataOffset;
    const std::size_t available = (size > d.dataOffset) ? size - d.dataOffset : 0;

    if (kind == Kind::Bc1 || kind == Kind::Bc2 || kind == Kind::Bc3) {
        const std::size_t blockBytes = (kind == Kind::Bc1) ? 8 : 16;
        const uint32_t blocksX = (d.width + 3) / 4;
        const uint32_t blocksY = (d.height + 3) / 4;
        if (available < std::size_t(blocksX) * blocksY * blockBytes) {
            err = "DDS block data truncated";
            return false;
        }

        for (uint32_t by = 0; by < blocksY; ++by) {
            for (uint32_t bx = 0; bx < blocksX; ++bx) {
                const uint8_t* block = pixels + (std::size_t(by) * blocksX + bx) * blockBytes;

                uint8_t colors[16][4];
                uint8_t alpha[16];
                for (int i = 0; i < 16; ++i) alpha[i] = 255;

                if (kind == Kind::Bc2) {
                    for (int k = 0; k < 16; ++k) {
                        const uint8_t byte = block[k / 2];
                        const uint8_t nib = (k & 1) ? uint8_t(byte >> 4) : uint8_t(byte & 0x0F);
                        alpha[k] = uint8_t(nib * 17);
                    }
                    DecodeColorBlock(block + 8, true, colors);
                } else if (kind == Kind::Bc3) {
                    DecodeAlphaBlockBc3(block, alpha);
                    
                    
                    
                    
                    DecodeColorBlock(block + 8, true, colors);
                } else {
                    DecodeColorBlock(block, false, colors);
                }

                for (int j = 0; j < 4; ++j) {
                    const uint32_t y = by * 4 + uint32_t(j);
                    if (y >= d.height) continue;
                    for (int i = 0; i < 4; ++i) {
                        const uint32_t x = bx * 4 + uint32_t(i);
                        if (x >= d.width) continue;
                        uint8_t* dst = out.pixels.data() + std::size_t(y) * out.stride + std::size_t(x) * 4;
                        std::memcpy(dst, colors[j * 4 + i], 3);
                        dst[3] = (kind == Kind::Bc1) ? colors[j * 4 + i][3] : alpha[j * 4 + i];
                    }
                }
            }
        }
        return true;
    }

    if (kind == Kind::Unsupported) {
        if (d.hasDx10) {
            err = "unsupported DDS DXGI format " + std::to_string(d.dxgiFormat);
        } else {
            char tag[5] = {char(d.fourCC & 0xFF), char((d.fourCC >> 8) & 0xFF),
                           char((d.fourCC >> 16) & 0xFF), char((d.fourCC >> 24) & 0xFF), 0};
            err = std::string("unsupported DDS format ") + tag;
        }
        return false;
    }

    
    uint32_t bitCount = d.bitCount;
    if (bitCount == 0) {
        const uint64_t anyMask = uint64_t(d.maskR | d.maskG | d.maskB | d.maskA);
        if (anyMask) {
            unsigned top = 63;
            while (top > 0 && ((anyMask >> top) & 1u) == 0) --top;
            bitCount = uint32_t(((top + 1u + 7u) & ~7u) & 0xFFu);
        }
    }
    if (bitCount != 24 && bitCount != 32) {
        err = "unsupported DDS bit count " + std::to_string(bitCount);
        return false;
    }
    const std::size_t srcBpp = bitCount / 8;
    std::size_t rowPitch = std::size_t(d.width) * srcBpp;
    if (d.pitch >= rowPitch) rowPitch = d.pitch; 
    
    
    if (rowPitch == 0 || available / rowPitch < d.height) {
        err = "DDS pixel data truncated";
        return false;
    }

    const bool useMasks = d.maskR || d.maskG || d.maskB;
    for (uint32_t y = 0; y < d.height; ++y) {
        const uint8_t* src = pixels + std::size_t(y) * rowPitch;
        uint8_t* dst = out.pixels.data() + std::size_t(y) * out.stride;
        for (uint32_t x = 0; x < d.width; ++x) {
            uint8_t* dp = dst + std::size_t(x) * 4;
            if (useMasks) {
                const uint32_t v = (srcBpp == 4) ? ReadLE32(src + std::size_t(x) * 4)
                                                 : (uint32_t(src[x * 3]) | (uint32_t(src[x * 3 + 1]) << 8) |
                                                    (uint32_t(src[x * 3 + 2]) << 16));
                dp[0] = uint8_t((v & d.maskR) ? 255 : 0); 
                
                auto channel = [&](uint32_t mask) -> uint8_t {
                    if (!mask) return 0;
                    unsigned shift = 0;
                    while (((mask >> shift) & 1u) == 0 && shift < 32) ++shift;
                    const uint32_t m = mask >> shift;
                    uint32_t value = (v & mask) >> shift;
                    unsigned bits = 0;
                    while (m & (1u << bits)) ++bits;
                    if (bits == 0) return 0;
                    if (bits >= 8) return uint8_t(value >> (bits - 8));
                    value = value * 255u / ((1u << bits) - 1u);
                    return uint8_t(value);
                };
                dp[0] = channel(d.maskR);
                dp[1] = channel(d.maskG);
                dp[2] = channel(d.maskB);
                dp[3] = d.maskA ? channel(d.maskA) : 255;
            } else if (srcBpp == 3) { 
                dp[0] = src[x * 3 + 2];
                dp[1] = src[x * 3 + 1];
                dp[2] = src[x * 3 + 0];
                dp[3] = 255;
            } else { 
                dp[0] = src[x * 4 + 2];
                dp[1] = src[x * 4 + 1];
                dp[2] = src[x * 4 + 0];
                dp[3] = src[x * 4 + 3];
            }
        }
    }
    return true;
}

} 
} 