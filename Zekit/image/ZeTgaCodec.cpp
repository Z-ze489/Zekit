














#include "ZeImageCodec.h"

#include <cstring>

namespace Kit {
namespace detail {
namespace {

constexpr int kTypeColorMapped = 1;
constexpr int kTypeTrueColor = 2;
constexpr int kTypeGray = 3;
constexpr int kTypeColorMappedRle = 9;
constexpr int kTypeTrueColorRle = 10;
constexpr int kTypeGrayRle = 11;

struct TgaHeader {
    uint8_t idLength = 0;
    uint8_t colorMapType = 0;
    uint8_t imageType = 0;
    uint16_t cmapFirst = 0;
    uint16_t cmapLength = 0;
    uint8_t cmapEntryBits = 0;
    uint16_t width = 0;
    uint16_t height = 0;
    uint8_t pixelBits = 0;
    uint8_t descriptor = 0;

    bool rle() const {
        return imageType == kTypeColorMappedRle || imageType == kTypeTrueColorRle ||
               imageType == kTypeGrayRle;
    }
    bool colormapped() const {
        return imageType == kTypeColorMapped || imageType == kTypeColorMappedRle;
    }
    bool grayscale() const {
        return imageType == kTypeGray || imageType == kTypeGrayRle;
    }
    int bytesPerPixel() const { return (pixelBits + 7) / 8; }
    std::size_t pixelStart() const {
        const std::size_t cmapBytes = colormapped()
                                          ? std::size_t(cmapLength) * ((cmapEntryBits + 7) / 8)
                                          : 0;
        return 18 + std::size_t(idLength) + cmapBytes;
    }
};

bool ParseHeader(const uint8_t* data, std::size_t size, TgaHeader& h) {
    if (!data || size < 18) return false;

    h.idLength = data[0];
    h.colorMapType = data[1];
    h.imageType = data[2];
    h.cmapFirst = ReadLE16(data + 3);
    h.cmapLength = ReadLE16(data + 5);
    h.cmapEntryBits = data[7];
    h.width = ReadLE16(data + 12);
    h.height = ReadLE16(data + 14);
    h.pixelBits = data[16];
    h.descriptor = data[17];

    if (h.colorMapType > 1) return false;
    if (h.descriptor & 0xC0) return false; 
    if ((h.descriptor & 0x0F) > 8) return false;

    switch (h.imageType) {
        case kTypeTrueColor:
        case kTypeTrueColorRle:
            if (h.pixelBits != 15 && h.pixelBits != 16 && h.pixelBits != 24 && h.pixelBits != 32)
                return false;
            break;
        case kTypeGray:
        case kTypeGrayRle:
            if (h.pixelBits != 8 && h.pixelBits != 16) return false;
            break;
        case kTypeColorMapped:
        case kTypeColorMappedRle:
            if (h.colorMapType != 1 || h.cmapLength == 0) return false;
            if (h.pixelBits != 8 && h.pixelBits != 16) return false;
            if (h.cmapEntryBits != 15 && h.cmapEntryBits != 16 && h.cmapEntryBits != 24 &&
                h.cmapEntryBits != 32)
                return false;
            break;
        default:
            return false;
    }

    if (h.width == 0 || h.height == 0) return false;

    const std::size_t start = h.pixelStart();
    if (start > size) return false;

    
    
    const std::size_t raw = std::size_t(h.width) * h.height * std::size_t(h.bytesPerPixel());
    if (!h.rle()) {
        if (start + raw > size) return false;
    } else {
        const std::size_t minimum = std::size_t(h.width) * h.height / 128;
        if (start + minimum > size) return false;
    }
    return true;
}






enum class PixelKind {
    Gray8,
    Gray16,
    ColorIndex8,
    ColorIndex16,
    Bgr555,
    Bgr555Alpha,
    Bgr24,
    Bgra32,
};

constexpr int BytesOf(PixelKind k) {
    switch (k) {
        case PixelKind::Gray8:
        case PixelKind::ColorIndex8: return 1;
        case PixelKind::Gray16:
        case PixelKind::ColorIndex16:
        case PixelKind::Bgr555:
        case PixelKind::Bgr555Alpha: return 2;
        case PixelKind::Bgr24: return 3;
        default: return 4;
    }
}



inline uint8_t Expand5(uint32_t v) {
    return uint8_t(v * 255u / 31u);
}



template <PixelKind K>
inline void Convert(const uint8_t* p, const uint8_t* cmap, uint32_t cmapFirst,
                    uint32_t cmapEntries, uint8_t* dst) {
    if constexpr (K == PixelKind::Gray8) {
        dst[0] = dst[1] = dst[2] = p[0];
        dst[3] = 255;
    } else if constexpr (K == PixelKind::Gray16) {
        dst[0] = dst[1] = dst[2] = p[0];
        dst[3] = p[1];
    } else if constexpr (K == PixelKind::ColorIndex8 || K == PixelKind::ColorIndex16) {
        const uint32_t idx = (K == PixelKind::ColorIndex16) ? ReadLE16(p) : uint32_t(p[0]);
        
        
        if (idx < cmapFirst || idx - cmapFirst >= cmapEntries) {
            dst[0] = dst[1] = dst[2] = 0;
            dst[3] = 255;
        } else {
            std::memcpy(dst, cmap + std::size_t(idx - cmapFirst) * 4, 4);
        }
    } else if constexpr (K == PixelKind::Bgr555 || K == PixelKind::Bgr555Alpha) {
        const uint32_t v = ReadLE16(p);
        const uint32_t a = (K == PixelKind::Bgr555Alpha) ? ((v & 0x8000) ? 255u : 0u) : 255u;
        dst[0] = Expand5((v >> 10) & 0x1F);
        dst[1] = Expand5((v >> 5) & 0x1F);
        dst[2] = Expand5(v & 0x1F);
        dst[3] = uint8_t(a);
    } else if constexpr (K == PixelKind::Bgr24) {
        dst[0] = p[2];
        dst[1] = p[1];
        dst[2] = p[0];
        dst[3] = 255;
    } else { 
        dst[0] = p[2];
        dst[1] = p[1];
        dst[2] = p[0];
        dst[3] = p[3];
    }
}






struct Cursor {
    uint8_t* row = nullptr; 
    uint8_t* dst = nullptr; 
    std::ptrdiff_t xStep = 4;
    std::ptrdiff_t yStep = 0;
    std::size_t width = 0;
    std::size_t rowsLeft = 0;
    std::size_t col = 0;

    uint8_t* Next() {
        uint8_t* p = dst;
        dst += xStep;
        if (++col == width) {
            col = 0;
            if (--rowsLeft != 0) {
                row += yStep;
                dst = row;
            }
        }
        return p;
    }
};

template <PixelKind K>
bool RunPixels(const uint8_t* data, std::size_t size, const TgaHeader& h, const uint8_t* cmap,
               int cmapEntries, std::size_t total, Cursor& cur, std::string& err) {
    constexpr std::size_t kB = std::size_t(BytesOf(K));
    const uint32_t cmapFirst = h.cmapFirst;
    const uint32_t entries = uint32_t(cmapEntries);

    std::size_t pos = h.pixelStart();
    std::size_t produced = 0;

    if (!h.rle()) {
        while (produced < total) {
            if (pos + kB > size) {
                err = "TGA pixel data truncated";
                return false;
            }
            Convert<K>(data + pos, cmap, cmapFirst, entries, cur.Next());
            pos += kB;
            ++produced;
        }
        return true;
    }

    while (produced < total) {
        if (pos >= size) {
            err = "TGA RLE stream truncated";
            return false;
        }
        const uint8_t packet = data[pos++];
        const std::size_t count = std::size_t(packet & 0x7F) + 1;

        if (packet & 0x80) { 
            if (pos + kB > size) {
                err = "TGA RLE run truncated";
                return false;
            }
            uint8_t px[4];
            Convert<K>(data + pos, cmap, cmapFirst, entries, px);
            pos += kB;
            const std::size_t n = (count < total - produced) ? count : (total - produced);
            for (std::size_t i = 0; i < n; ++i) std::memcpy(cur.Next(), px, 4);
            produced += n;
        } else { 
            for (std::size_t i = 0; i < count && produced < total; ++i) {
                if (pos + kB > size) {
                    err = "TGA RLE packet truncated";
                    return false;
                }
                Convert<K>(data + pos, cmap, cmapFirst, entries, cur.Next());
                pos += kB;
                ++produced;
            }
        }
    }
    return true;
}

} 

bool ProbeTga(const uint8_t* data, std::size_t size, ImageInfo& info) {
    TgaHeader h;
    if (!ParseHeader(data, size, h)) return false;

    info.format = ImageFormat::Tga;
    info.width = h.width;
    info.height = h.height;
    info.channels = h.grayscale() ? ((h.pixelBits == 16) ? 2u : 1u) : (h.pixelBits == 32 ? 4u : 3u);
    info.bitDepth = h.pixelBits;
    info.interlaced = false;
    return true;
}

bool DecodeTga(const uint8_t* data, std::size_t size, const ImageDecodeOptions& options,
               Bitmap& out, std::string& err) {
    TgaHeader h;
    if (!ParseHeader(data, size, h)) {
        err = "not a TGA file";
        return false;
    }
    if (!AllocateRgba(out, h.width, h.height, options, err)) return false;

    
    
    std::vector<uint8_t> cmapStorage;
    int cmapEntries = h.colormapped() ? int(h.cmapLength) : 0;
    if (cmapEntries) {
        const int entryBytes = (h.cmapEntryBits + 7) / 8;
        const std::size_t base = 18 + std::size_t(h.idLength);
        if (base + std::size_t(cmapEntries) * entryBytes > size) {
            err = "TGA color map truncated";
            return false;
        }
        cmapStorage.assign(std::size_t(cmapEntries) * 4, 0);
        for (int i = 0; i < cmapEntries; ++i) {
            const uint8_t* p = data + base + std::size_t(i) * entryBytes;
            uint8_t* d = cmapStorage.data() + std::size_t(i) * 4;
            if (h.cmapEntryBits == 15 || h.cmapEntryBits == 16) {
                const uint32_t v = ReadLE16(p);
                d[0] = Expand5((v >> 10) & 0x1F);
                d[1] = Expand5((v >> 5) & 0x1F);
                d[2] = Expand5(v & 0x1F);
                d[3] = 255;
            } else if (h.cmapEntryBits == 24) {
                d[0] = p[2];
                d[1] = p[1];
                d[2] = p[0];
                d[3] = 255;
            } else {
                d[0] = p[2];
                d[1] = p[1];
                d[2] = p[0];
                d[3] = p[3];
            }
        }
    }
    const uint8_t* cmap = cmapStorage.empty() ? nullptr : cmapStorage.data();

    const bool topToBottom = (h.descriptor & 0x20) != 0;
    const bool rightToLeft = (h.descriptor & 0x10) != 0;
    const std::size_t total = std::size_t(h.width) * h.height;

    Cursor cur;
    cur.width = h.width;
    cur.rowsLeft = h.height;
    cur.xStep = rightToLeft ? -4 : 4;
    cur.yStep = topToBottom ? std::ptrdiff_t(out.stride) : -std::ptrdiff_t(out.stride);
    cur.row = out.pixels.data() + (topToBottom ? 0 : std::size_t(h.height - 1) * out.stride);
    if (rightToLeft) cur.row += std::ptrdiff_t(h.width - 1) * 4;
    cur.dst = cur.row;

    PixelKind kind = PixelKind::Bgr24;
    if (h.grayscale()) {
        kind = (h.pixelBits == 16) ? PixelKind::Gray16 : PixelKind::Gray8;
    } else if (h.colormapped()) {
        kind = (h.pixelBits == 16) ? PixelKind::ColorIndex16 : PixelKind::ColorIndex8;
    } else if (h.pixelBits == 24) {
        kind = PixelKind::Bgr24;
    } else if (h.pixelBits == 32) {
        kind = PixelKind::Bgra32;
    } else if (h.pixelBits == 15) {
        kind = PixelKind::Bgr555;
    } else { 
        kind = ((h.descriptor & 0x0F) == 1) ? PixelKind::Bgr555Alpha : PixelKind::Bgr555;
    }

    switch (kind) {
        case PixelKind::Gray8:
            return RunPixels<PixelKind::Gray8>(data, size, h, cmap, cmapEntries, total, cur, err);
        case PixelKind::Gray16:
            return RunPixels<PixelKind::Gray16>(data, size, h, cmap, cmapEntries, total, cur, err);
        case PixelKind::ColorIndex8:
            return RunPixels<PixelKind::ColorIndex8>(data, size, h, cmap, cmapEntries, total, cur,
                                                     err);
        case PixelKind::ColorIndex16:
            return RunPixels<PixelKind::ColorIndex16>(data, size, h, cmap, cmapEntries, total, cur,
                                                      err);
        case PixelKind::Bgr555:
            return RunPixels<PixelKind::Bgr555>(data, size, h, cmap, cmapEntries, total, cur, err);
        case PixelKind::Bgr555Alpha:
            return RunPixels<PixelKind::Bgr555Alpha>(data, size, h, cmap, cmapEntries, total, cur,
                                                     err);
        case PixelKind::Bgra32:
            return RunPixels<PixelKind::Bgra32>(data, size, h, cmap, cmapEntries, total, cur, err);
        case PixelKind::Bgr24:
        default:
            return RunPixels<PixelKind::Bgr24>(data, size, h, cmap, cmapEntries, total, cur, err);
    }
}

} 
} 
