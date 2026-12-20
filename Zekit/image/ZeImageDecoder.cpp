





#include "ZeImageDecoder.h"
#include "ZeImageCodec.h"

#include <cstdio>
#include <cstring>
#include <new>
#include <stdexcept>

namespace Kit {



uint32_t ChannelCount(PixelFormat format) {
    switch (format) {
        case PixelFormat::Gray8: return 1;
        case PixelFormat::GrayAlpha88: return 2;
        case PixelFormat::RGB888: return 3;
        case PixelFormat::RGBA8888: return 4;
        default: return 0;
    }
}

const char* FormatName(ImageFormat format) {
    switch (format) {
        case ImageFormat::Png: return "png";
        case ImageFormat::Jpeg: return "jpeg";
        case ImageFormat::Bmp: return "bmp";
        case ImageFormat::Gif: return "gif";
        case ImageFormat::Tga: return "tga";
        case ImageFormat::Qoi: return "qoi";
        case ImageFormat::Dds: return "dds";
        case ImageFormat::Pnm: return "pnm";
        case ImageFormat::Hdr: return "hdr";
        case ImageFormat::Psd: return "psd";
        case ImageFormat::Svg: return "svg";
        case ImageFormat::Webp: return "webp";
        default: return "unknown";
    }
}



namespace {


inline void UnpackPixel(const uint8_t* p, PixelFormat f, uint8_t out[4]) {
    switch (f) {
        case PixelFormat::Gray8:
            out[0] = out[1] = out[2] = p[0];
            out[3] = 255;
            break;
        case PixelFormat::GrayAlpha88:
            out[0] = out[1] = out[2] = p[0];
            out[3] = p[1];
            break;
        case PixelFormat::RGB888:
            out[0] = p[0];
            out[1] = p[1];
            out[2] = p[2];
            out[3] = 255;
            break;
        case PixelFormat::RGBA8888:
            out[0] = p[0];
            out[1] = p[1];
            out[2] = p[2];
            out[3] = p[3];
            break;
        default:
            out[0] = out[1] = out[2] = out[3] = 0;
            break;
    }
}

inline void PackPixel(uint8_t* p, PixelFormat f, const uint8_t in[4]) {
    switch (f) {
        case PixelFormat::Gray8:
            p[0] = in[0];
            break;
        case PixelFormat::GrayAlpha88:
            p[0] = in[0];
            p[1] = in[3];
            break;
        case PixelFormat::RGB888:
            p[0] = in[0];
            p[1] = in[1];
            p[2] = in[2];
            break;
        case PixelFormat::RGBA8888:
            p[0] = in[0];
            p[1] = in[1];
            p[2] = in[2];
            p[3] = in[3];
            break;
        default:
            break;
    }
}

bool ReadWholeFile(std::string_view path, std::vector<uint8_t>& buf, std::string& err) {
    if (path.empty()) { err = "empty path"; return false; }

    const std::string p(path);
    std::FILE* f = std::fopen(p.c_str(), "rb");
    if (!f) { err = "cannot open file: " + p; return false; }

    if (std::fseek(f, 0, SEEK_END) != 0) {
        std::fclose(f);
        err = "cannot seek file: " + p;
        return false;
    }
    const long size = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (size <= 0) {
        std::fclose(f);
        err = "empty or unreadable file: " + p;
        return false;
    }
    
    if (size > (long)(1u << 30)) {
        std::fclose(f);
        err = "file too large: " + p;
        return false;
    }

    buf.resize(std::size_t(size));
    const std::size_t got = std::fread(buf.data(), 1, buf.size(), f);
    std::fclose(f);
    if (got != buf.size()) { err = "short read: " + p; return false; }
    return true;
}

} 

void Bitmap::Reset() {
    width = 0;
    height = 0;
    format = PixelFormat::None;
    stride = 0;
    pixels.clear();
}

bool Bitmap::ConvertTo(PixelFormat target) {
    if (empty()) return false;
    if (format == target) return true;
    if (target == PixelFormat::None) return false;

    const uint32_t srcBpp = ChannelCount(format);
    const uint32_t dstBpp = ChannelCount(target);
    if (srcBpp == 0 || dstBpp == 0) return false;

    
    
    std::vector<uint8_t> dst(std::size_t(width) * height * dstBpp);

    for (uint32_t y = 0; y < height; ++y) {
        const uint8_t* srcRow = row(y);
        uint8_t* dstRow = dst.data() + std::size_t(y) * width * dstBpp;
        for (uint32_t x = 0; x < width; ++x) {
            uint8_t px[4];
            UnpackPixel(srcRow + std::size_t(x) * srcBpp, format, px);
            PackPixel(dstRow + std::size_t(x) * dstBpp, target, px);
        }
    }

    pixels.swap(dst);
    format = target;
    stride = width * dstBpp;
    return true;
}

void Bitmap::FlipVertical() {
    if (height < 2 || stride == 0) return;

    std::vector<uint8_t> tmp(stride);
    for (uint32_t top = 0, bottom = height - 1; top < bottom; ++top, --bottom) {
        uint8_t* a = row(top);
        uint8_t* b = row(bottom);
        std::memcpy(tmp.data(), a, stride);
        std::memcpy(a, b, stride);
        std::memcpy(b, tmp.data(), stride);
    }
}



ImageFormat ImageDecoder::Sniff(const uint8_t* data, std::size_t size) {
    if (!data || size < 4) return ImageFormat::Unknown;

    auto startsWith = [&](const char* tag, std::size_t n) {
        return size >= n && std::memcmp(data, tag, n) == 0;
    };

    
    static const uint8_t png[8] = {0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A};
    if (size >= 8 && std::memcmp(data, png, 8) == 0) return ImageFormat::Png;

    if (size >= 3 && data[0] == 0xFF && data[1] == 0xD8 && data[2] == 0xFF) return ImageFormat::Jpeg;
    if (startsWith("GIF8", 4)) return ImageFormat::Gif;
    if (startsWith("BM", 2)) return ImageFormat::Bmp;  
    if (startsWith("qoif", 4)) return ImageFormat::Qoi;
    if (startsWith("DDS ", 4)) return ImageFormat::Dds;
    if (startsWith("8BPS", 4)) return ImageFormat::Psd;
    if (size >= 12 && std::memcmp(data, "RIFF", 4) == 0 &&
        std::memcmp(data + 8, "WEBP", 4) == 0) return ImageFormat::Webp;
    
    if (size >= 10 && std::memcmp(data, "#?RADIANCE", 10) == 0) return ImageFormat::Hdr;
    if (startsWith("#?RGBE", 6)) return ImageFormat::Hdr;
    
    
    if (data[0] == 'P' && data[1] >= '1' && data[1] <= '6' && size >= 3 &&
        (data[2] == ' ' || data[2] == '\t' || data[2] == '\n' || data[2] == '\r')) {
        return ImageFormat::Pnm;
    }
    if (size >= 26 && std::memcmp(data + size - 18, "TRUEVISION-XFILE", 16) == 0) {
        return ImageFormat::Tga;
    }

    // SVG is text: look for a root <svg> tag anywhere in the first 1 KB,
    // tolerating a UTF-8 BOM, XML declaration, comments and DOCTYPE before it.
    {
        std::size_t start = 0;
        if (size >= 3 && data[0] == 0xEF && data[1] == 0xBB && data[2] == 0xBF) start = 3;
        // Reject UTF-16/UTF-32 BOM streams: nanosvg expects UTF-8/ASCII.
        if (size >= 2 && ((data[0] == 0xFF && data[1] == 0xFE) ||
                          (data[0] == 0xFE && data[1] == 0xFF))) {
            return ImageFormat::Unknown;
        }
        const std::size_t limit = size < 1024 ? size : 1024;
        for (std::size_t i = start; i + 3 < limit; ++i) {
            if (data[i] == '<' &&
                (data[i + 1] == 's' || data[i + 1] == 'S') &&
                (data[i + 2] == 'v' || data[i + 2] == 'V') &&
                (data[i + 3] == 'g' || data[i + 3] == 'G')) {
                const std::size_t n = i + 4;
                if (n >= limit) return ImageFormat::Svg;
                const uint8_t c = data[n];
                if (c == '>' || c == '/' || c == ' ' || c == '\t' || c == '\n' ||
                    c == '\r' || c == '\f' || c == '\v') {
                    return ImageFormat::Svg;
                }
            }
        }
    }
    return ImageFormat::Unknown;
}



namespace {

struct Codec {
    ImageFormat format;
    bool (*decode)(const uint8_t* data, std::size_t size,
                   const ImageDecodeOptions& options, Bitmap& out, std::string& error);
    bool (*probe)(const uint8_t* data, std::size_t size, ImageInfo& info);
};




bool DecodeSvgBitmap(const uint8_t* data, std::size_t size,
                     const ImageDecodeOptions& options, Bitmap& out, std::string& error) {
    std::vector<uint8_t> rgba;
    int w = 0, h = 0;
    if (!Kit::detail::DecodeSvg(data, size, options, rgba, w, h, error)) return false;
    if (w <= 0 || h <= 0 || rgba.size() != std::size_t(w) * std::size_t(h) * 4u) {
        error = "bad svg raster output";
        return false;
    }
    out.width = static_cast<uint32_t>(w);
    out.height = static_cast<uint32_t>(h);
    out.format = PixelFormat::RGBA8888;
    out.stride = out.width * 4;
    out.pixels = std::move(rgba);
    return true;
}

bool DecodeWebpBitmap(const uint8_t* data, std::size_t size,
                      const ImageDecodeOptions& options, Bitmap& out, std::string& error) {
    std::vector<uint8_t> rgba;
    int w = 0, h = 0;
    if (!Kit::detail::DecodeWebp(data, size, options, rgba, w, h, error)) return false;
    if (w <= 0 || h <= 0 || rgba.size() != std::size_t(w) * std::size_t(h) * 4u) {
        error = "bad webp decoder output";
        return false;
    }
    out.width = static_cast<uint32_t>(w);
    out.height = static_cast<uint32_t>(h);
    out.format = PixelFormat::RGBA8888;
    out.stride = out.width * 4;
    out.pixels = std::move(rgba);
    return true;
}

const Codec kCodecs[] = {
    {ImageFormat::Png, &Kit::detail::DecodePng, &Kit::detail::ProbePng},
    {ImageFormat::Jpeg, &Kit::detail::DecodeJpeg, &Kit::detail::ProbeJpeg},
    {ImageFormat::Bmp, &Kit::detail::DecodeBmp, &Kit::detail::ProbeBmp},
    {ImageFormat::Gif, &Kit::detail::DecodeGif, &Kit::detail::ProbeGif},
    {ImageFormat::Tga, &Kit::detail::DecodeTga, &Kit::detail::ProbeTga},
    {ImageFormat::Qoi, &Kit::detail::DecodeQoi, &Kit::detail::ProbeQoi},
    {ImageFormat::Dds, &Kit::detail::DecodeDds, &Kit::detail::ProbeDds},
    {ImageFormat::Pnm, &Kit::detail::DecodePnm, &Kit::detail::ProbePnm},
    {ImageFormat::Hdr, &Kit::detail::DecodeHdr, &Kit::detail::ProbeHdr},
    {ImageFormat::Psd, &Kit::detail::DecodePsd, &Kit::detail::ProbePsd},
    {ImageFormat::Svg, &DecodeSvgBitmap, &Kit::detail::ProbeSvg},
    {ImageFormat::Webp, &DecodeWebpBitmap, &Kit::detail::ProbeWebp},
};

const Codec* FindCodec(ImageFormat format) {
    for (const Codec& c : kCodecs) {
        if (c.format == format) return &c;
    }
    return nullptr;
}




ImageFormat DetectFormat(const uint8_t* data, std::size_t size) {
    const ImageFormat sniffed = ImageDecoder::Sniff(data, size);
    if (sniffed != ImageFormat::Unknown) return sniffed;

    ImageInfo tga;
    if (Kit::detail::ProbeTga(data, size, tga)) return ImageFormat::Tga;
    return ImageFormat::Unknown;
}

} 

namespace detail {

bool AllocateRgba(Bitmap& out, uint32_t width, uint32_t height,
                  const ImageDecodeOptions& options, std::string& error) {
    if (width == 0 || height == 0) {
        error = "bad image dimensions";
        return false;
    }
    const uint64_t pixels = uint64_t(width) * uint64_t(height);
    if (options.maxPixels != 0 && pixels > options.maxPixels) {
        error = "image exceeds the pixel limit";
        return false;
    }
    
    
    
    
    
    static constexpr uint64_t kHardPixelLimit = uint64_t(1) << 30;
    if (pixels > kHardPixelLimit) {
        error = "image too large";
        return false;
    }
    out.width = width;
    out.height = height;
    out.format = PixelFormat::RGBA8888;
    out.stride = width * 4;
    out.pixels.assign(std::size_t(pixels) * 4, 255);
    return true;
}

} 



bool ImageDecoder::Decode(const uint8_t* data, std::size_t size, Bitmap& out,
                          std::string* error) {
    return Decode(data, size, ImageDecodeOptions{}, out, error);
}

bool ImageDecoder::Decode(const uint8_t* data, std::size_t size,
                          const ImageDecodeOptions& options, Bitmap& out,
                          std::string* error) {
    std::string localError;
    std::string& err = error ? *error : localError;
    err.clear();
    out.Reset();

    if (!data || size == 0) {
        err = "empty input";
        return false;
    }

    const ImageFormat format = DetectFormat(data, size);
    if (format == ImageFormat::Unknown) {
        err = "unrecognized image format";
        return false;
    }

    const Codec* codec = FindCodec(format);
    if (!codec || !codec->decode) {
        err = std::string("decoder not implemented for ") + FormatName(format);
        return false;
    }

    
    
    try {
        if (!codec->decode(data, size, options, out, err)) {
            out.Reset();
            return false;
        }

        if (out.empty()) {
            err = "decoded image is empty";
            out.Reset();
            return false;
        }

        if (options.want != PixelFormat::None && out.format != options.want) {
            if (!out.ConvertTo(options.want)) {
                err = "cannot convert to the requested pixel format";
                out.Reset();
                return false;
            }
        }

        if (options.flipVertical) out.FlipVertical();
    } catch (const std::bad_alloc&) {
        err = "out of memory while decoding";
        out.Reset();
        return false;
    } catch (const std::length_error&) {
        err = "image dimensions are out of range";
        out.Reset();
        return false;
    }
    return true;
}
bool ImageDecoder::DecodeFile(std::string_view path, Bitmap& out, std::string* error) {
    return DecodeFile(path, ImageDecodeOptions{}, out, error);
}

bool ImageDecoder::DecodeFile(std::string_view path, const ImageDecodeOptions& options,
                              Bitmap& out, std::string* error) {
    std::string localError;
    std::string& err = error ? *error : localError;
    err.clear();
    out.Reset();

    std::vector<uint8_t> file;
    if (!ReadWholeFile(path, file, err)) return false;

    // .svg is an explicit hint: try the vector decoder even when <svg> is
    // pushed past the 1 KB content-sniff window.
    bool svgExt = false;
    bool webpExt = false;
    if (path.size() >= 4) {
        const std::string_view tail = path.substr(path.size() - 4);
        char e0 = tail[0], e1 = tail[1], e2 = tail[2], e3 = tail[3];
        auto lower = [](char c) { return (c >= 'A' && c <= 'Z') ? char(c - 'A' + 'a') : c; };
        svgExt = lower(e0) == '.' && lower(e1) == 's' && lower(e2) == 'v' && lower(e3) == 'g';
    }
    if (path.size() >= 5) {
        const std::string_view tail = path.substr(path.size() - 5);
        auto lower = [](char c) { return (c >= 'A' && c <= 'Z') ? char(c - 'A' + 'a') : c; };
        webpExt = lower(tail[0]) == '.' && lower(tail[1]) == 'w' &&
                  lower(tail[2]) == 'e' && lower(tail[3]) == 'b' &&
                  lower(tail[4]) == 'p';
    }
    if (webpExt && DetectFormat(file.data(), file.size()) != ImageFormat::Webp) {
        try {
            if (!DecodeWebpBitmap(file.data(), file.size(), options, out, err)) {
                out.Reset();
                return false;
            }
            if (out.empty()) {
                err = "decoded image is empty";
                out.Reset();
                return false;
            }
            if (options.want != PixelFormat::None && out.format != options.want) {
                if (!out.ConvertTo(options.want)) {
                    err = "cannot convert to the requested pixel format";
                    out.Reset();
                    return false;
                }
            }
            if (options.flipVertical) out.FlipVertical();
            return true;
        } catch (const std::bad_alloc&) {
            err = "out of memory while decoding";
            out.Reset();
            return false;
        } catch (const std::length_error&) {
            err = "image dimensions are out of range";
            out.Reset();
            return false;
        }
    }
    if (svgExt && DetectFormat(file.data(), file.size()) != ImageFormat::Svg) {
        try {
            if (!DecodeSvgBitmap(file.data(), file.size(), options, out, err)) {
                out.Reset();
                return false;
            }
            if (out.empty()) {
                err = "decoded image is empty";
                out.Reset();
                return false;
            }
            if (options.want != PixelFormat::None && out.format != options.want) {
                if (!out.ConvertTo(options.want)) {
                    err = "cannot convert to the requested pixel format";
                    out.Reset();
                    return false;
                }
            }
            if (options.flipVertical) out.FlipVertical();
            return true;
        } catch (const std::bad_alloc&) {
            err = "out of memory while decoding";
            out.Reset();
            return false;
        } catch (const std::length_error&) {
            err = "image dimensions are out of range";
            out.Reset();
            return false;
        }
    }
    return Decode(file.data(), file.size(), options, out, &err);
}



bool ImageDecoder::Probe(const uint8_t* data, std::size_t size, ImageInfo& info,
                         std::string* error) {
    std::string localError;
    std::string& err = error ? *error : localError;
    err.clear();
    info = ImageInfo{};

    if (!data || size == 0) {
        err = "empty input";
        return false;
    }

    const ImageFormat format = DetectFormat(data, size);
    if (format == ImageFormat::Unknown) {
        err = "unrecognized image format";
        return false;
    }

    info.format = format;
    const Codec* codec = FindCodec(format);
    if (!codec || !codec->probe) {
        err = std::string("decoder not implemented for ") + FormatName(format);
        return false;
    }
    if (!codec->probe(data, size, info)) {
        err = std::string("bad ") + FormatName(format) + " header";
        return false;
    }
    return true;
}

bool ImageDecoder::ProbeFile(std::string_view path, ImageInfo& info, std::string* error) {
    std::string localError;
    std::string& err = error ? *error : localError;
    err.clear();
    info = ImageInfo{};

    std::vector<uint8_t> file;
    if (!ReadWholeFile(path, file, err)) return false;

    bool webpExt = false;
    if (path.size() >= 5) {
        const std::string_view tail = path.substr(path.size() - 5);
        auto lower = [](char c) { return (c >= 'A' && c <= 'Z') ? char(c - 'A' + 'a') : c; };
        webpExt = lower(tail[0]) == '.' && lower(tail[1]) == 'w' &&
                  lower(tail[2]) == 'e' && lower(tail[3]) == 'b' &&
                  lower(tail[4]) == 'p';
    }
    if (webpExt && DetectFormat(file.data(), file.size()) != ImageFormat::Webp) {
        info = ImageInfo{};
        info.format = ImageFormat::Webp;
        if (!Kit::detail::ProbeWebp(file.data(), file.size(), info)) {
            err = "bad webp header";
            return false;
        }
        return true;
    }
    return Probe(file.data(), file.size(), info, &err);
}

} 