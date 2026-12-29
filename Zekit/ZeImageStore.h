#pragma once
/// @file ZeImageStore.h
/// @brief Image resource cache: path -> texture handle + original size, deduplicated by path.
/// Texture creation/deletion must happen while the GL context is current;
/// handle 0 means no image, and failed paths are negatively cached.

#include <cstddef>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "include/image_types.h"
#include "ZeTextureSink.h"

namespace Kit {

    struct Bitmap;

    /// @brief Image resource cache: caches "texture handle + original size" by path
    /// One ImageStore serves one GL context (owned by one Window); not thread-safe, use only on the render thread.
    /// No Init() needed;
    /// textures are created on demand at first Load. Shutdown() is mandatory before the GL context is destroyed.
    class ImageStore {
    public:
        ImageStore() = default;
        ~ImageStore();

        // Non-owning semantics: texture handles are managed by this class; copying would cause double glDeleteTextures
        ImageStore(const ImageStore&) = delete;
        ImageStore& operator=(const ImageStore&) = delete;

        /// @brief Returns the cached handle on a hit, otherwise decodes and uploads the texture.
        /// @param path Image file path (PNG/JPG/BMP/TGA/DDS...).
        /// @return Texture handle (>0), or 0 on failure or empty path.
        /// Must be called with the GL context current; failures are cached and later calls return 0.
        ImageHandle Load(std::string_view path);

        /// @brief Same as Load, with an explicit raster target size (vector formats).
        /// @param targetWidth,targetHeight Bounding box in pixels; 0 keeps the codec default.
        /// The cache key includes the target size so different sizes never alias.
        ImageHandle Load(std::string_view path, uint32_t targetWidth, uint32_t targetHeight);

        /// @brief Creates a mutable RGBA8 texture not associated with a file path.
        /// Used by runtime-created atlases (e.g. text glyph atlases); update it with UpdateTextureRgba.
        /// @return ImageHandle (> 0), or 0 when no texture backend is attached yet.
        ImageHandle CreateMutableRgba(int width, int height);

        /// @brief Whether the attached texture backend supports in-place texture updates.
        bool SupportsTextureUpdate() const;

        /// @brief Requests nearest-neighbor sampling for a texture; false when unsupported.
        bool SetTextureNearest(ImageHandle handle);

        /// @brief Updates a sub-rectangle of a texture created by CreateMutableRgba.
        /// @return true when the backend applied the update; false for unsupported sinks or bad params.
        bool UpdateTextureRgba(ImageHandle handle, int x, int y, int w, int h,
            const unsigned char* rgba, int pitch);

        /// @brief Uploads already-decoded RGBA8 pixels into the cache under an explicit key.
        /// Used by asynchronous image loaders that decode off the UI thread and only
        /// upload the texture while the render context is current (inside Paint).
        /// @param key Cache key; callers should prefix it (e.g. ":mdui:") so it cannot collide with file paths.
        /// @param width,height Pixel dimensions (> 0).
        /// @param rgba Tight or padded RGBA8888 pixel data, top row first.
        /// @param stride Bytes per row (>= width * 4).
        /// @return Texture handle (> 0), or 0 on failure/negative-cache hit.
        ImageHandle LoadDecodedRgba(const std::string& key, int width, int height,
            const unsigned char* rgba, int stride);

        /// @brief Gets an image from memory bytes: returns directly on cache hit, otherwise decodes + uploads the texture
        /// @param key Cache key; recommend a pseudo-path prefixed with ":xxx:" to avoid colliding with real file paths
        /// @return Texture handle (>0); returns 0 on decode failure or empty bytes
        /// @note Shares the same cache (including negative cache) with Load; data with the same key is not decoded twice.
        ImageHandle LoadFromMemory(const std::string& key,
            const unsigned char* data, std::size_t size);

        /// @brief Same as LoadFromMemory, with an explicit raster target size.
        /// Cache keys are size-aware; the same bytes at two sizes are two entries.
        ImageHandle LoadFromMemory(const std::string& key,
            const unsigned char* data, std::size_t size,
            uint32_t targetWidth, uint32_t targetHeight);

        /// @brief Gets an image from an executable RCDATA resource (Windows only)
        /// @param resId RCDATA resource ID embedding PNG/JPG bytes;
        /// not an ICON resource, use Window::SetWindowIconFromResource for icons
        /// @return Texture handle (>0); returns 0 if the resource does not exist, decoding fails, or on non-Windows platforms
        ImageHandle LoadFromResource(int resId);

        /// @brief Creates or updates an RGBA8 texture stored under an explicit key.
        /// Reuses the existing texture when the backend supports in-place updates; otherwise replaces it.
        /// @param key Cache key; callers should prefix it so it cannot collide with file paths.
        /// @param width,height Pixel dimensions (> 0).
        /// @param rgba Tightly or padded RGBA8888 pixel data, top row first.
        /// @param stride Bytes per row (>= width * 4).
        /// @return Texture handle (> 0), or 0 on failure.
        ImageHandle UpdateOrCreateRgba(const std::string& key, int width, int height,
            const unsigned char* rgba, int stride);

        /// @brief Looks up the handle cached under an explicit key without loading.
        /// @return The cached handle (> 0), or 0 when the key is absent or negatively cached.
        ImageHandle FindByKey(const std::string& key) const;

        /// @brief Gets the image description by handle (handle + original width/height)
        /// @param h Handle returned by Load
        /// @return Description pointer; returns nullptr if the handle is invalid
        /// @note The pointer refers to internal storage and stays valid until Shutdown / Clear.
        const BackgroundImage* Get(ImageHandle h) const;

        /// @brief Queries the original size of an image (for layout measurement; triggers loading)
        /// @param[out] w, h Original pixel size; unchanged on failure
        /// @return true = size obtained; false = no such image
        bool SizeOf(std::string_view path, int& w, int& h);

        /// @brief Releases all textures and clears the cache (all handles become invalid)
        /// Must be called before the backend that created them (GL context / Vulkan device) is destroyed.
        void Shutdown();

        /// @brief Sets the backend that creates image textures
        /// @param sink nullptr = built-in GL path (default); non-null = textures created by this sink (Vulkan backend)
        /// @note Must call Shutdown() before switching backends;
        /// old handles belong to the old sink and must not be destroyed by the new one.
        void SetTextureSink(ITextureSink* sink) { sink_ = sink; }

        /// @brief Clears all caches without resetting the "ready" state (alias of Shutdown, self-explanatory)
        void Clear() { Shutdown(); }

        /// @brief Number of currently cached images, including negatively cached failed entries.
        std::size_t Count() const { return entries_.size(); }

    private:
        /// @brief One cache record (index + 1 = handle)
        struct Entry {
            BackgroundImage img;    /// < handle = 0 means "this path is known to have failed loading"
            std::string     path;
        };

        std::vector<Entry>                    entries_;   /// < index + 1 = handle (handles are not recycled; valid until Shutdown)
        std::unordered_map<std::string, ImageHandle> byPath_;   /// < path -> handle (failures are recorded too, with value 0)
        ImageHandle                           next_ = 1;  /// < next handle (0 is the "no image" sentinel, never allocated)

        /// @brief Backend that creates image textures (nullptr = built-in GL path)
        ITextureSink* sink_ = nullptr;

        /// @brief Uploads decoded RGBA + records the cache (negative-caches on failure)
        ImageHandle Commit(const std::string& key, Bitmap& bmp);
    };

} // namespace Kit
