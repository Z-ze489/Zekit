#include "pch.h"
#include "ZeImageStore.h"
#include "include/ZeEmbeddedRes.h"
#include "include/ZeImageDecoder.h"
#include "include/ZeLog.h"

#include <cstring>
#include <iostream>
#include <string>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace Kit {

    ImageStore::~ImageStore() { Shutdown(); }

    namespace {
        std::string MakeImageCacheKey(std::string_view key, uint32_t targetWidth, uint32_t targetHeight) {
            std::string out(key);
            out.push_back('#');
            out += std::to_string(targetWidth);
            out.push_back('x');
            out += std::to_string(targetHeight);
            return out;
        }
    }

    ImageHandle ImageStore::Commit(const std::string& key, Bitmap& bmp) {
        uint32_t tex = 0;
        if (sink_) {
            tex = sink_->CreateRGBA(static_cast<int>(bmp.width),
                                    static_cast<int>(bmp.height),
                                    bmp.data(), static_cast<int>(bmp.stride), false);
        }
        if (!tex) {
            ZEKIT_LOGE("image", "no texture sink; cannot upload: %s", key.c_str());
            byPath_[key] = 0;
            return 0;
        }

        const ImageHandle handle = next_++;
        entries_.push_back(Entry{
            BackgroundImage{ tex, static_cast<int>(bmp.width), static_cast<int>(bmp.height) },
            key });
        byPath_[key] = handle;
        return handle;
    }

    ImageHandle ImageStore::Load(std::string_view path) {
        return Load(path, 0, 0);
    }

    ImageHandle ImageStore::Load(std::string_view path, uint32_t targetWidth, uint32_t targetHeight) {
        if (path.empty()) return 0;

        const std::string source(path);
        const std::string key = MakeImageCacheKey(source, targetWidth, targetHeight);
        auto it = byPath_.find(key);
        if (it != byPath_.end()) return it->second;

        ImageDecodeOptions opts;
        opts.want = PixelFormat::RGBA8888;
        opts.targetWidth = targetWidth;
        opts.targetHeight = targetHeight;

        Bitmap bmp;
        std::string err;
        if (!ImageDecoder::DecodeFile(source, opts, bmp, &err) || bmp.empty()) {
            ZEKIT_LOGW("image", "failed to load: %s (%s)", source.c_str(),
                err.empty() ? "unknown" : err.c_str());
            byPath_[key] = 0;
            return 0;
        }

        return Commit(key, bmp);
    }

    ImageHandle ImageStore::CreateMutableRgba(int width, int height) {
        if (!sink_ || width <= 0 || height <= 0) return 0;
        std::vector<unsigned char> zeros(static_cast<size_t>(width) * height * 4u, 0);
        const uint32_t tex = sink_->CreateRGBA(width, height, zeros.data(), width * 4, false);
        if (!tex) return 0;
        const ImageHandle handle = next_++;
        entries_.push_back(Entry{
            BackgroundImage{ tex, width, height },
            ":mutable:" + std::to_string(handle) });
        return handle;
    }

    bool ImageStore::SupportsTextureUpdate() const {
        return sink_ != nullptr && sink_->SupportsUpdateRGBA();
    }

    bool ImageStore::SetTextureNearest(ImageHandle handle) {
        if (!sink_ || handle == 0 || handle > entries_.size()) return false;
        const BackgroundImage& img = entries_[handle - 1].img;
        if (!img.handle) return false;
        return sink_->SetNearestFilter(img.handle);
    }

    bool ImageStore::UpdateTextureRgba(ImageHandle handle, int x, int y, int w, int h,
        const unsigned char* rgba, int pitch) {
        if (!sink_ || !rgba || w <= 0 || h <= 0 || handle == 0 || handle > entries_.size())
            return false;
        const BackgroundImage& img = entries_[handle - 1].img;
        if (!img.handle) return false;
        if (x < 0 || y < 0 || x + w > img.width || y + h > img.height) return false;
        return sink_->UpdateRGBA(img.handle, x, y, w, h, rgba, pitch, false);
    }

    ImageHandle ImageStore::UpdateOrCreateRgba(const std::string& key, int width, int height,
        const unsigned char* rgba, int stride) {
        if (key.empty() || !rgba || width <= 0 || height <= 0 || stride < width * 4 || !sink_)
            return 0;

        auto it = byPath_.find(key);
        if (it != byPath_.end() && it->second != 0) {
            const ImageHandle handle = it->second;
            BackgroundImage& img = entries_[handle - 1].img;
            if (img.handle && img.width == width && img.height == height) {
                if (sink_->SupportsUpdateRGBA() &&
                    sink_->UpdateRGBA(img.handle, 0, 0, width, height, rgba, stride, false))
                    return handle;
                sink_->Destroy(img.handle);
                img.handle = sink_->CreateRGBA(width, height, rgba, stride, false);
                if (img.handle) return handle;
                img.handle = 0;
                byPath_[key] = 0;
                return 0;
            }
            if (img.handle) sink_->Destroy(img.handle);
            img = BackgroundImage{};
            img.width = width;
            img.height = height;
            img.handle = sink_->CreateRGBA(width, height, rgba, stride, false);
            if (img.handle) return handle;
            byPath_[key] = 0;
            return 0;
        }

        const uint32_t tex = sink_->CreateRGBA(width, height, rgba, stride, false);
        if (!tex) {
            byPath_[key] = 0;
            return 0;
        }
        const ImageHandle handle = next_++;
        entries_.push_back(Entry{ BackgroundImage{ tex, width, height }, key });
        byPath_[key] = handle;
        return handle;
    }

    ImageHandle ImageStore::FindByKey(const std::string& key) const {
        auto it = byPath_.find(key);
        return it == byPath_.end() ? 0 : it->second;
    }

    ImageHandle ImageStore::LoadDecodedRgba(const std::string& key, int width, int height,
        const unsigned char* rgba, int stride) {
        if (key.empty() || !rgba || width <= 0 || height <= 0 || stride < width * 4)
            return 0;

        auto it = byPath_.find(key);
        if (it != byPath_.end()) return it->second;

        Bitmap bmp;
        bmp.width = static_cast<uint32_t>(width);
        bmp.height = static_cast<uint32_t>(height);
        bmp.format = PixelFormat::RGBA8888;
        bmp.stride = static_cast<uint32_t>(width) * 4u;
        bmp.pixels.resize(static_cast<std::size_t>(bmp.stride) * bmp.height);
        for (int y = 0; y < height; ++y) {
            std::memcpy(bmp.pixels.data() + static_cast<std::size_t>(y) * bmp.stride,
                        rgba + static_cast<std::size_t>(y) * static_cast<std::size_t>(stride),
                        bmp.stride);
        }
        return Commit(key, bmp);
    }

    ImageHandle ImageStore::LoadFromMemory(const std::string& key,
        const unsigned char* data, std::size_t size) {
        return LoadFromMemory(key, data, size, 0, 0);
    }

    ImageHandle ImageStore::LoadFromMemory(const std::string& key,
        const unsigned char* data, std::size_t size,
        uint32_t targetWidth, uint32_t targetHeight) {
        if (key.empty() || !data || size == 0) return 0;

        const std::string cacheKey = MakeImageCacheKey(key, targetWidth, targetHeight);
        auto it = byPath_.find(cacheKey);
        if (it != byPath_.end()) return it->second;

        ImageDecodeOptions opts;
        opts.want = PixelFormat::RGBA8888;
        opts.targetWidth = targetWidth;
        opts.targetHeight = targetHeight;

        Bitmap bmp;
        std::string err;
        if (!ImageDecoder::Decode(data, size, opts, bmp, &err) || bmp.empty()) {
            ZEKIT_LOGW("image", "failed to decode memory image: %s (%s)", key.c_str(),
                err.empty() ? "unknown" : err.c_str());
            byPath_[cacheKey] = 0;
            return 0;
        }

        return Commit(cacheKey, bmp);
    }

    ImageHandle ImageStore::LoadFromResource(int resId) {
        if (resId <= 0) return 0;

        const std::string key = ":res:" + std::to_string(resId);
        auto it = byPath_.find(key);
        if (it != byPath_.end()) return it->second;

        const unsigned char* data = nullptr;
        std::size_t size = 0;

#ifdef _WIN32
        const HRSRC hrsrc = FindResourceW(GetModuleHandleW(nullptr),
            MAKEINTRESOURCEW(resId), RT_RCDATA);
        if (hrsrc) {
            const HGLOBAL hglob = LoadResource(nullptr, hrsrc);
            if (hglob) {
                data = static_cast<const unsigned char*>(LockResource(hglob));
                size = static_cast<std::size_t>(SizeofResource(nullptr, hrsrc));
            }
        }
#endif
        if (!data || size == 0) {
            const EmbeddedResource emb = FindEmbeddedResource(resId);
            data = static_cast<const unsigned char*>(emb.data);
            size = emb.size;
        }

        if (!data || size == 0) {
            ZEKIT_LOGW("image",
                "embedded resource not found: %d (on non-Windows platforms register it "
                "first with Kit::RegisterEmbeddedResource)", resId);
            byPath_[MakeImageCacheKey(key, 0, 0)] = 0;
            return 0;
        }

        return LoadFromMemory(key, data, size);
    }

    const BackgroundImage* ImageStore::Get(ImageHandle h) const {
        if (h == 0 || h > entries_.size()) return nullptr;
        const BackgroundImage& img = entries_[h - 1].img;
        if (!img.handle) return nullptr;
        return &img;
    }

    bool ImageStore::SizeOf(std::string_view path, int& w, int& h) {
        const ImageHandle handle = Load(path);
        if (!handle) return false;

        const BackgroundImage* img = Get(handle);
        if (!img) return false;

        w = img->width;
        h = img->height;
        return true;
    }

    void ImageStore::Shutdown() {
        for (Entry& e : entries_) {
            if (e.img.handle) {
                if (sink_) sink_->Destroy(e.img.handle);
                e.img.handle = 0;
            }
        }
        entries_.clear();
        byPath_.clear();
        next_ = 1;
    }

}
