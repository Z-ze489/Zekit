








#include "ZeImageCodec.h"

#include <cstring>
#include <vector>

namespace Kit {
namespace detail {
namespace {

constexpr int kMaxChannels = 24;

struct PsdHeader {
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t channels = 0;
    uint32_t depth = 0;
    uint32_t colorMode = 0;
    uint32_t compression = 0;
    std::size_t dataStart = 0;
    std::vector<uint8_t> palette; 
};



bool UnpackBits(const uint8_t* src, std::size_t size, uint8_t* dst, std::size_t count) {
    std::size_t i = 0, o = 0;
    while (o < count) {
        if (i >= size) return false;
        const int8_t n = int8_t(src[i++]);
        if (n >= 0) {
            const std::size_t run = std::size_t(n) + 1;
            if (i + run > size || o + run > count) return false;
            std::memcpy(dst + o, src + i, run);
            i += run;
            o += run;
        } else if (n != -128) {
            const std::size_t run = std::size_t(1 - int(n));
            if (i >= size || o + run > count) return false;
            std::memset(dst + o, src[i], run);
            ++i;
            o += run;
        }
    }
    return true;
}

bool ParseHeader(const uint8_t* data, std::size_t size, PsdHeader& h) {
    if (!data || size < 26 || std::memcmp(data, "8BPS", 4) != 0) return false;
    if (ReadBE16Img(data + 4) != 1) return false; 

    h.channels = ReadBE16Img(data + 12);
    h.height = ReadBE32Img(data + 14);
    h.width = ReadBE32Img(data + 18);
    h.depth = ReadBE16Img(data + 22);
    h.colorMode = ReadBE16Img(data + 24);
    if (h.channels == 0 || h.channels > kMaxChannels) return false;
    if (h.width == 0 || h.height == 0) return false;
    if (h.depth != 1 && h.depth != 8 && h.depth != 16) return false;

    std::size_t pos = 26;
    
    if (pos + 4 > size) return false;
    const uint32_t colorModeLen = ReadBE32Img(data + pos);
    pos += 4;
    if (pos + colorModeLen > size) return false;
    if (h.colorMode == 2 && colorModeLen >= 768) {
        
        
        
        h.palette.resize(768);
        for (int i = 0; i < 256; ++i) {
            h.palette[std::size_t(i) * 3 + 0] = data[pos + i];
            h.palette[std::size_t(i) * 3 + 1] = data[pos + 256 + i];
            h.palette[std::size_t(i) * 3 + 2] = data[pos + 512 + i];
        }
    }
    pos += colorModeLen;

    
    if (pos + 4 > size) return false;
    pos += 4 + std::size_t(ReadBE32Img(data + pos));
    if (pos > size) return false;

    
    if (pos + 4 > size) return false;
    pos += 4 + std::size_t(ReadBE32Img(data + pos));
    if (pos > size) return false;

    if (pos + 2 > size) return false;
    h.compression = ReadBE16Img(data + pos);
    h.dataStart = pos + 2;
    return true;
}

bool ModeSupported(uint32_t mode) {
    return mode == 0 || mode == 1 || mode == 2 || mode == 3 || mode == 4;
}

} 

bool ProbePsd(const uint8_t* data, std::size_t size, ImageInfo& info) {
    PsdHeader h;
    if (!ParseHeader(data, size, h)) return false;

    info.format = ImageFormat::Psd;
    info.width = h.width;
    info.height = h.height;
    info.channels = h.channels;
    info.bitDepth = h.depth;
    info.interlaced = false;
    return true;
}

bool DecodePsd(const uint8_t* data, std::size_t size, const ImageDecodeOptions& options,
               Bitmap& out, std::string& err) {
    PsdHeader h;
    if (!ParseHeader(data, size, h)) {
        err = "not a PSD file";
        return false;
    }
    if (!ModeSupported(h.colorMode)) {
        err = "unsupported PSD colour mode " + std::to_string(h.colorMode);
        return false;
    }
    if (h.compression == 2 || h.compression == 3) {
        err = "unsupported PSD compression (ZIP); re-save with RLE or raw data";
        return false;
    }
    if (h.compression != 0 && h.compression != 1) {
        err = "unknown PSD compression " + std::to_string(h.compression);
        return false;
    }
    if (h.colorMode == 2 && h.palette.empty()) {
        err = "PSD indexed image without a palette";
        return false;
    }
    
    if (h.colorMode == 0 && h.depth != 1) {
        err = "PSD bitmap mode must be one bit deep";
        return false;
    }
    if (h.colorMode == 2 && h.depth != 8) {
        err = "PSD indexed mode must be eight bits deep";
        return false;
    }
    if ((h.colorMode == 2 || h.colorMode == 0) && h.depth != 1 && h.depth != 8) {
        err = "unsupported PSD depth for this colour mode";
        return false;
    }
    
    
    const uint32_t needed = (h.colorMode == 3) ? 3u : (h.colorMode == 4 ? 4u : 1u);
    if (h.channels < needed) {
        err = "PSD declares fewer channels than its colour mode needs";
        return false;
    }

    const std::size_t pixels = std::size_t(h.width) * h.height;
    if (pixels / h.width != h.height) {
        err = "PSD dimensions overflow";
        return false;
    }
    if (pixels > ((std::size_t(1) << 31) / h.channels)) {
        err = "PSD image too large";
        return false;
    }
    if (!AllocateRgba(out, h.width, h.height, options, err)) return false;

    
    
    const std::size_t rowBytes = (h.depth == 1) ? (std::size_t(h.width) + 7) / 8
                                                : std::size_t(h.width) * (h.depth / 8);
    std::vector<uint8_t> planes(pixels * h.channels, 0);
    std::size_t pos = h.dataStart;

    auto storeRow = [&](uint32_t c, uint32_t y, const uint8_t* src) {
        uint8_t* dst = planes.data() + std::size_t(c) * pixels + std::size_t(y) * h.width;
        if (h.depth == 8) {
            std::memcpy(dst, src, h.width);
        } else if (h.depth == 16) {
            for (uint32_t x = 0; x < h.width; ++x) dst[x] = src[x * 2];
        } else { 
            for (uint32_t x = 0; x < h.width; ++x) {
                dst[x] = uint8_t((src[x >> 3] >> (7 - (x & 7))) & 1u);
            }
        }
    };

    if (h.compression == 0) { 
        for (uint32_t c = 0; c < h.channels; ++c) {
            for (uint32_t y = 0; y < h.height; ++y) {
                if (pos + rowBytes > size) {
                    err = "PSD pixel data truncated";
                    return false;
                }
                storeRow(c, y, data + pos);
                pos += rowBytes;
            }
        }
    } else { 
        const std::size_t tableEntries = std::size_t(h.channels) * h.height;
        if (pos + tableEntries * 2 > size) {
            err = "PSD RLE row table truncated";
            return false;
        }
        std::vector<uint32_t> counts(tableEntries);
        for (std::size_t i = 0; i < tableEntries; ++i) {
            counts[i] = ReadBE16Img(data + pos + i * 2);
        }
        pos += tableEntries * 2;

        std::vector<uint8_t> row(rowBytes);
        for (uint32_t c = 0; c < h.channels; ++c) {
            for (uint32_t y = 0; y < h.height; ++y) {
                const uint32_t n = counts[std::size_t(c) * h.height + y];
                if (pos + n > size) {
                    err = "PSD RLE row truncated";
                    return false;
                }
                if (!UnpackBits(data + pos, n, row.data(), rowBytes)) {
                    err = "bad PSD PackBits stream";
                    return false;
                }
                storeRow(c, y, row.data());
                pos += n;
            }
        }
    }

    auto plane = [&](uint32_t c) -> const uint8_t* {
        return planes.data() + std::size_t(c) * pixels;
    };

    const uint32_t mode = h.colorMode;
    
    
    
    
    const bool hasAlpha = (mode == 3 && h.channels == 4) || (mode == 1 && h.channels == 2);
    const uint32_t alphaPlane = (mode == 3) ? 3u : 1u;

    for (uint32_t y = 0; y < h.height; ++y) {
        uint8_t* dst = out.pixels.data() + std::size_t(y) * out.stride;
        for (uint32_t x = 0; x < h.width; ++x) {
            const std::size_t i = std::size_t(y) * h.width + x;
            uint8_t* p = dst + std::size_t(x) * 4;
            switch (mode) {
                case 0: { 
                    const uint8_t on = plane(0)[i]
                                           ? 0
                                           : 255;
                    p[0] = p[1] = p[2] = on;
                    break;
                }
                case 1: { 
                    const uint8_t g = plane(0)[i];
                    p[0] = p[1] = p[2] = g;
                    break;
                }
                case 2: { 
                    const uint8_t idx = plane(0)[i];
                    p[0] = h.palette[std::size_t(idx) * 3 + 0];
                    p[1] = h.palette[std::size_t(idx) * 3 + 1];
                    p[2] = h.palette[std::size_t(idx) * 3 + 2];
                    break;
                }
                case 3: { 
                    p[0] = plane(0)[i];
                    p[1] = plane(1)[i];
                    p[2] = plane(2)[i];
                    break;
                }
                default: { 
                    const int c = plane(0)[i], m = plane(1)[i], yy = plane(2)[i], k = plane(3)[i];
                    p[0] = uint8_t((c * k + 127) / 255);
                    p[1] = uint8_t((m * k + 127) / 255);
                    p[2] = uint8_t((yy * k + 127) / 255);
                    break;
                }
            }
            p[3] = hasAlpha ? plane(alphaPlane)[i] : 255;
        }
    }
    return true;
}

} 
} 
