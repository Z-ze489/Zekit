




#include "ZeImageCodec.h"

#include <cstring>

namespace Kit {
namespace detail {
namespace {

constexpr uint8_t kMagic[4] = {'q', 'o', 'i', 'f'};
constexpr uint8_t kEndMarker[8] = {0, 0, 0, 0, 0, 0, 0, 1};

struct Rgba {
    uint8_t v[4] = {0, 0, 0, 0}; 
};

uint8_t Hash(const Rgba& px) {
    return uint8_t((px.v[0] * 3 + px.v[1] * 5 + px.v[2] * 7 + px.v[3] * 11) % 64);
}

bool ReadHeader(const uint8_t* data, std::size_t size, uint32_t& w, uint32_t& h) {
    if (!data || size < 14 || std::memcmp(data, kMagic, 4) != 0) return false;
    w = ReadBE32Img(data + 4);
    h = ReadBE32Img(data + 8);
    if (w == 0 || h == 0) return false;
    if (data[12] != 3 && data[12] != 4) return false; 
    if (data[13] > 1) return false;                   
    return true;
}

} 

bool ProbeQoi(const uint8_t* data, std::size_t size, ImageInfo& info) {
    uint32_t w = 0, h = 0;
    if (!ReadHeader(data, size, w, h)) return false;

    info.format = ImageFormat::Qoi;
    info.width = w;
    info.height = h;
    info.channels = data[12];
    info.bitDepth = 8;
    info.interlaced = false;
    return true;
}

bool DecodeQoi(const uint8_t* data, std::size_t size, const ImageDecodeOptions& options,
               Bitmap& out, std::string& err) {
    uint32_t w = 0, h = 0;
    if (!ReadHeader(data, size, w, h)) {
        err = "not a QOI file";
        return false;
    }
    if (!AllocateRgba(out, w, h, options, err)) return false;

    Rgba index[64];
    Rgba px;
    px.v[3] = 255; 
    const std::size_t pixels = std::size_t(w) * h;

    std::size_t pos = 14;
    std::size_t produced = 0;
    uint8_t* dst = out.pixels.data();

    while (produced < pixels) {
        if (pos >= size) {
            err = "QOI data truncated";
            return false;
        }
        const uint8_t b = data[pos++];
        std::size_t run = 1;

        if (b == 0xFE) { 
            if (pos + 3 > size) { err = "QOI data truncated"; return false; }
            px.v[0] = data[pos + 0];
            px.v[1] = data[pos + 1];
            px.v[2] = data[pos + 2];
            pos += 3;
        } else if (b == 0xFF) { 
            if (pos + 4 > size) { err = "QOI data truncated"; return false; }
            px.v[0] = data[pos + 0];
            px.v[1] = data[pos + 1];
            px.v[2] = data[pos + 2];
            px.v[3] = data[pos + 3];
            pos += 4;
        } else {
            switch (b >> 6) {
                case 0: 
                    px = index[b & 0x3F];
                    break;
                case 1: { 
                    px.v[0] = uint8_t(px.v[0] + ((b >> 4) & 0x03) - 2);
                    px.v[1] = uint8_t(px.v[1] + ((b >> 2) & 0x03) - 2);
                    px.v[2] = uint8_t(px.v[2] + (b & 0x03) - 2);
                    break;
                }
                case 2: { 
                    if (pos >= size) { err = "QOI data truncated"; return false; }
                    const int b2 = data[pos++];
                    const int dg = int(b & 0x3F) - 32;
                    px.v[0] = uint8_t(px.v[0] + dg + ((b2 >> 4) & 0x0F) - 8);
                    px.v[1] = uint8_t(px.v[1] + dg);
                    px.v[2] = uint8_t(px.v[2] + dg + (b2 & 0x0F) - 8);
                    break;
                }
                default: 
                    run = std::size_t(b & 0x3F) + 1;
                    break;
            }
        }

        index[Hash(px)] = px;

        if (run > pixels - produced) run = pixels - produced; 
        for (std::size_t i = 0; i < run; ++i) {
            std::memcpy(dst, px.v, 4);
            dst += 4;
        }
        produced += run;
    }

    
    
    return true;
}

} 
} 