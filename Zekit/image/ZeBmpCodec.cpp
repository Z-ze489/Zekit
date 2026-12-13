








#include "ZeImageCodec.h"

#include <cstring>
#include <vector>

namespace Kit {
namespace detail {
namespace {

constexpr uint16_t kBiRgb = 0;
constexpr uint16_t kBiRle8 = 1;
constexpr uint16_t kBiRle4 = 2;
constexpr uint16_t kBiBitfields = 3;
constexpr uint16_t kBiAlphaBitfields = 6;

struct BitfieldMasks {
    uint32_t r = 0;
    uint32_t g = 0;
    uint32_t b = 0;
    uint32_t a = 0;
};


uint8_t ExtractChannel(uint32_t v, uint32_t mask) {
    if (mask == 0) return 0;
    unsigned shift = 0;
    while (((mask >> shift) & 1u) == 0 && shift < 32) ++shift;

    uint32_t m = mask >> shift;
    uint32_t value = (v & mask) >> shift;

    unsigned bits = 0;
    while (m & 1u) {
        ++bits;
        m >>= 1;
    }
    if (bits == 0) return 0;
    if (bits >= 8) return uint8_t(value >> (bits - 8));

    
    value = value * 255u / ((1u << bits) - 1u);
    return uint8_t(value);
}

struct BmpLayout {
    uint32_t width = 0;
    uint32_t height = 0;      
    bool topDown = false;
    uint16_t bpp = 0;
    uint16_t compression = 0;
    uint32_t offset = 0;      
    uint32_t paletteOffset = 0;
    uint32_t paletteCount = 0;
    uint32_t paletteEntrySize = 0;
    BitfieldMasks masks;
};

bool ParseHeader(const uint8_t* data, std::size_t size, BmpLayout& l) {
    if (!data || size < 26 || data[0] != 'B' || data[1] != 'M') return false;

    const uint32_t dibSize = ReadLE32(data + 14);

    if (dibSize == 12) { 
        l.width = ReadLE16(data + 18);
        l.height = ReadLE16(data + 20);
        l.bpp = ReadLE16(data + 24);
        l.compression = kBiRgb;
        l.paletteOffset = 26;
        l.paletteEntrySize = 3;
        l.offset = ReadLE32(data + 10);
    } else if (dibSize >= 40 && 14 + std::size_t(dibSize) <= size) {
        const int32_t w = int32_t(ReadLE32(data + 18));
        const int32_t h = int32_t(ReadLE32(data + 22));
        if (w <= 0 || h == 0) return false;
        l.width = uint32_t(w);
        
        
        l.height = uint32_t(h < 0 ? -int64_t(h) : int64_t(h));
        l.topDown = h < 0;
        l.bpp = ReadLE16(data + 28);
        l.compression = ReadLE16(data + 30);
        l.offset = ReadLE32(data + 10);
        l.paletteOffset = 14 + dibSize;
        l.paletteEntrySize = 4;

        if (l.compression == kBiBitfields || l.compression == kBiAlphaBitfields) {
            if (dibSize >= 52) { 
                l.masks.r = ReadLE32(data + 54);
                l.masks.g = ReadLE32(data + 58);
                l.masks.b = ReadLE32(data + 62);
                l.masks.a = (dibSize >= 56) ? ReadLE32(data + 66) : 0;
            } else {
                
                
                
                const std::size_t maskBytes =
                    (l.compression == kBiAlphaBitfields) ? 16u : 12u;
                if (size >= 14 + std::size_t(dibSize) + maskBytes) {
                    const uint8_t* m = data + 14 + dibSize;
                    l.masks.r = ReadLE32(m + 0);
                    l.masks.g = ReadLE32(m + 4);
                    l.masks.b = ReadLE32(m + 8);
                    l.masks.a = (maskBytes == 16) ? ReadLE32(m + 12) : 0;
                    l.paletteOffset = uint32_t(14 + dibSize + maskBytes);
                }
            }
            l.paletteEntrySize = 4;
        }
    } else {
        return false;
    }

    if (l.width == 0 || l.height == 0) return false;

    if (l.bpp == 1 || l.bpp == 4 || l.bpp == 8) {
        const uint32_t used = (dibSize >= 40) ? ReadLE32(data + 46) : 0;
        l.paletteCount = used ? used : (1u << l.bpp);
        if (l.paletteCount > 256) return false;
    } else if (l.bpp != 16 && l.bpp != 24 && l.bpp != 32) {
        return false;
    }
    return true;
}





bool DecodeRle(const uint8_t* data, std::size_t size, const BmpLayout& l,
               const uint8_t (&palette)[256][4], Bitmap& out, std::string& err) {
    const std::size_t w = l.width, h = l.height;
    std::vector<uint8_t> index(w * h, 0);

    std::size_t pos = l.offset;
    std::size_t x = 0, y = 0;

    auto emit = [&](uint8_t v, std::size_t count) {
        const std::size_t rowLen = l.width * l.bpp / 8;
        (void)rowLen;
        for (std::size_t i = 0; i < count; ++i) {
            if (x < w && y < h) index[y * w + x] = v;
            ++x;
        }
    };

    for (;;) {
        if (pos + 2 > size) {
            err = "BMP RLE stream truncated";
            return false;
        }
        const std::size_t count = data[pos];
        const uint8_t value = data[pos + 1];
        pos += 2;

        if (count > 0) {
            if (l.bpp == 8) {
                emit(value, count);
            } else { 
                for (std::size_t i = 0; i < count; ++i) {
                    const uint8_t v = (i & 1) ? uint8_t(value & 0x0F) : uint8_t(value >> 4);
                    emit(v, 1);
                }
            }
            continue;
        }

        if (value == 0) { 
            x = 0;
            ++y;
            if (y >= h) break;
            continue;
        }
        if (value == 1) break; 
        if (value == 2) {      
            if (pos + 2 > size) {
                err = "BMP RLE delta truncated";
                return false;
            }
            x += data[pos];
            y += data[pos + 1];
            pos += 2;
            if (y >= h) break;
            continue;
        }

        
        
        const std::size_t n = value;
        const std::size_t bytes = (l.bpp == 8) ? n : (n + 1) / 2;
        if (pos + bytes > size) {
            err = "BMP RLE literal truncated";
            return false;
        }
        for (std::size_t i = 0; i < n; ++i) {
            uint8_t v;
            if (l.bpp == 8) {
                v = data[pos + i];
            } else {
                const uint8_t byte = data[pos + i / 2];
                v = (i & 1) ? uint8_t(byte & 0x0F) : uint8_t(byte >> 4);
            }
            emit(v, 1);
        }
        pos += bytes + (bytes & 1);
    }

    for (uint32_t row = 0; row < l.height; ++row) {
        const uint32_t srcY = l.topDown ? row : (l.height - 1 - row);
        uint8_t* dst = out.pixels.data() + std::size_t(row) * out.stride;
        for (uint32_t col = 0; col < l.width; ++col) {
            std::memcpy(dst + std::size_t(col) * 4, palette[index[std::size_t(srcY) * w + col]], 4);
        }
    }
    return true;
}

} 

bool ProbeBmp(const uint8_t* data, std::size_t size, ImageInfo& info) {
    BmpLayout l;
    if (!ParseHeader(data, size, l)) return false;

    info.format = ImageFormat::Bmp;
    info.width = l.width;
    info.height = l.height;
    info.channels = l.bpp == 32 ? 4 : 3;
    info.bitDepth = l.bpp;
    info.interlaced = false;
    return true;
}

bool DecodeBmp(const uint8_t* data, std::size_t size, const ImageDecodeOptions& options,
               Bitmap& out, std::string& err) {
    BmpLayout l;
    if (!ParseHeader(data, size, l)) {
        err = "not a BMP file";
        return false;
    }
    if (l.compression != kBiRgb && l.compression != kBiBitfields &&
        l.compression != kBiAlphaBitfields && l.compression != kBiRle8 &&
        l.compression != kBiRle4) {
        err = "unsupported BMP compression (JPEG/PNG embedded)";
        return false;
    }
    if (l.offset >= size) {
        err = "BMP pixel data offset out of range";
        return false;
    }
    if (!AllocateRgba(out, l.width, l.height, options, err)) return false;

    
    uint8_t palette[256][4];
    std::memset(palette, 0, sizeof(palette));
    if (l.paletteCount) {
        const std::size_t need = std::size_t(l.paletteOffset) +
                                 std::size_t(l.paletteCount) * l.paletteEntrySize;
        if (need > size) {
            err = "BMP palette out of range";
            return false;
        }
        for (uint32_t i = 0; i < l.paletteCount; ++i) {
            const uint8_t* p = data + l.paletteOffset + std::size_t(i) * l.paletteEntrySize;
            palette[i][0] = p[2];
            palette[i][1] = p[1];
            palette[i][2] = p[0];
            palette[i][3] = (l.paletteEntrySize == 4) ? p[3] : 255;
        }
        
        
        for (uint32_t i = 0; i < l.paletteCount; ++i) palette[i][3] = 255;
    }

    const std::size_t rowBytes = ((std::size_t(l.width) * l.bpp + 31) / 32) * 4;

    if (l.compression == kBiRle8 || l.compression == kBiRle4) {
        if (l.bpp != 8 && l.bpp != 4) {
            err = "BMP RLE needs 4 or 8 bits per pixel";
            return false;
        }
        return DecodeRle(data, size, l, palette, out, err);
    }

    if (l.offset + rowBytes * l.height > size) {
        err = "BMP pixel data truncated";
        return false;
    }

    
    
    bool forceOpaque = false;
    if (l.bpp == 32 && (l.compression == kBiRgb && l.masks.a == 0)) {
        forceOpaque = true;
        for (uint32_t y = 0; y < l.height && forceOpaque; ++y) {
            const uint8_t* src = data + l.offset + std::size_t(y) * rowBytes;
            for (uint32_t x = 0; x < l.width; ++x) {
                if (src[std::size_t(x) * 4 + 3] != 0) {
                    forceOpaque = false;
                    break;
                }
            }
        }
    }

    for (uint32_t y = 0; y < l.height; ++y) {
        const uint32_t srcY = l.topDown ? y : (l.height - 1 - y);
        const uint8_t* src = data + l.offset + std::size_t(srcY) * rowBytes;
        uint8_t* dst = out.pixels.data() + std::size_t(y) * out.stride;

        switch (l.bpp) {
            case 1:
            case 4:
            case 8: {
                const unsigned perByte = 8 / l.bpp;
                const unsigned mask = (1u << l.bpp) - 1;
                for (uint32_t x = 0; x < l.width; ++x) {
                    const std::size_t byte = x / perByte;
                    const unsigned shift = 8 - l.bpp * (unsigned(x % perByte) + 1);
                    const uint32_t idx = (src[byte] >> shift) & mask;
                    const uint8_t* c = palette[idx];
                    std::memcpy(dst + std::size_t(x) * 4, c, 4);
                }
                break;
            }
            case 16: {
                const BitfieldMasks m = (l.masks.r || l.masks.g || l.masks.b)
                                            ? l.masks
                                            : BitfieldMasks{0x7C00, 0x03E0, 0x001F, 0};
                for (uint32_t x = 0; x < l.width; ++x) {
                    const uint32_t v = ReadLE16(src + std::size_t(x) * 2);
                    uint8_t* d = dst + std::size_t(x) * 4;
                    d[0] = ExtractChannel(v, m.r);
                    d[1] = ExtractChannel(v, m.g);
                    d[2] = ExtractChannel(v, m.b);
                    d[3] = m.a ? ExtractChannel(v, m.a) : 255;
                }
                break;
            }
            case 24: {
                for (uint32_t x = 0; x < l.width; ++x) {
                    const uint8_t* p = src + std::size_t(x) * 3;
                    uint8_t* d = dst + std::size_t(x) * 4;
                    d[0] = p[2];
                    d[1] = p[1];
                    d[2] = p[0];
                    d[3] = 255;
                }
                break;
            }
            default: { 
                const BitfieldMasks m = l.masks;
                for (uint32_t x = 0; x < l.width; ++x) {
                    const uint32_t v = ReadLE32(src + std::size_t(x) * 4);
                    uint8_t* d = dst + std::size_t(x) * 4;
                    if (m.r || m.g || m.b) {
                        d[0] = ExtractChannel(v, m.r);
                        d[1] = ExtractChannel(v, m.g);
                        d[2] = ExtractChannel(v, m.b);
                        d[3] = m.a ? ExtractChannel(v, m.a) : 255;
                    } else {
                        d[0] = uint8_t(v >> 16);
                        d[1] = uint8_t(v >> 8);
                        d[2] = uint8_t(v);
                        d[3] = forceOpaque ? 255 : uint8_t(v >> 24);
                    }
                }
                break;
            }
        }
    }
    return true;
}

} 
} 