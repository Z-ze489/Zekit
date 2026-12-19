#include "pch.h"
#include "ZeImageStore.h"
#include "include/ZeEmbeddedRes.h"
#include "include/ZeImageDecoder.h"
#include "include/ZeLog.h"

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
        if (path.empty()) return 0;

        std::string key(path);
        auto it = byPath_.find(key);
        if (it != byPath_.end()) return it->second;

        ImageDecodeOptions opts;
        opts.want = PixelFormat::RGBA8888;

        Bitmap bmp;
        std::string err;
        if (!ImageDecoder::DecodeFile(key, opts, bmp, &err) || bmp.empty()) {
            ZEKIT_LOGW("image", "failed to load: %s (%s)", key.c_str(),
                err.empty() ? "unknown" : err.c_str());
            byPath_[key] = 0;
            return 0;
        }

        return Commit(key, bmp);
    }

    ImageHandle ImageStore::LoadFromMemory(const std::string& key,
        const unsigned char* data, std::size_t size) {
        if (key.empty() || !data || size == 0) return 0;

        auto it = byPath_.find(key);
        if (it != byPath_.end()) return it->second;

        ImageDecodeOptions opts;
        opts.want = PixelFormat::RGBA8888;

        Bitmap bmp;
        std::string err;
        if (!ImageDecoder::Decode(data, size, opts, bmp, &err) || bmp.empty()) {
            ZEKIT_LOGW("image", "failed to decode memory image: %s (%s)", key.c_str(),
                err.empty() ? "unknown" : err.c_str());
            byPath_[key] = 0;
            return 0;
        }

        return Commit(key, bmp);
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
            byPath_[key] = 0;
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
