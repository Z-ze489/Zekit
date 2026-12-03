#pragma once
/// @file ZeExternalBackend.h
/// @brief `Rhi::ExternalBackend` wraps a developer-provided renderer into a standard backend.
/// Forwards the final draw step to `Kit::ICanvasRenderer`;
/// textures route through `ITextureSink` via `Attach`, which must be called before `CreateGray`/`CreateRGBA`.

#include "ZeRhiBackend.h"          // Rhi::IBackend (in-library interface)
#include "ZeTextureSink.h"         // Kit::ITextureSink (texture redirection)
#include "include/ZeCanvasRenderer.h"   // * Public interface (full path written out, meaning "this is exactly the one I want")

#include <memory>
#include <vector>

namespace Rhi {

    /// @brief Treats `Kit::ICanvasRenderer` as a render backend (forwarding layer, zero policy)
    /// Init maps to Attach, Shutdown to Detach;
    /// AttachTextureSinks installs a sink forwarding the three operations to the renderer.
    /// No fallback: if Init fails nothing is painted this frame and it retries next frame. api() is always Api::External;
    class ExternalBackend final : public IBackend {
    public:
        /// @brief Binds the renderer; `renderer` must not be null and ownership stays outside this backend.
        explicit ExternalBackend(std::shared_ptr<Kit::ICanvasRenderer> renderer);
        ~ExternalBackend() override;

        ExternalBackend(const ExternalBackend&) = delete;
        ExternalBackend& operator=(const ExternalBackend&) = delete;

        // ---- Queries ----
        Api  api() const override { return Api::External; }
        bool IsReady() const override { return m_ready; }

        // ---- Lifecycle ----
        bool Init(void* nativeHandle, int width, int height) override;
        void Shutdown() override;
        bool Resize(int width, int height) override;

        // ---- Paint one frame ----
        bool DrawFrame(const Kit::FrameCollector& fc,
                       int width, int height,
                       float r, float g, float b) override;

        // ---- Texture redirection ----
        void AttachTextureSinks(void* fontRenderer, void* imageStore) override;
        void DetachTextureSinks(void* fontRenderer, void* imageStore) override;

        /// @brief The bound renderer (for diagnostics / upper-layer verification)
        Kit::ICanvasRenderer* renderer() const { return m_renderer.get(); }

    private:
        /// @brief Forwards the three entry points of `Kit::ITextureSink` to the renderer
        /// Must outlive `DetachTextureSinks`: `FontRenderer` / `ImageStore` store raw pointers to it.
        class Sink final : public Kit::ITextureSink {
        public:
            explicit Sink(Kit::ICanvasRenderer* r) : m_r(r) {}
            std::uint32_t CreateGray(int w, int h, const std::uint8_t* pixels, int pitch) override;
            std::uint32_t CreateRGBA(int w, int h, const std::uint8_t* pixels,
                                     int pitch, bool bgra) override;
            void Destroy(std::uint32_t tex) override;

        private:
            Kit::ICanvasRenderer* m_r = nullptr;
        };

        std::shared_ptr<Kit::ICanvasRenderer> m_renderer;
        Sink  m_sink;
        bool  m_ready = false;

        /// @brief "Attach is in progress" (recursion guard, see the explanation in `Init`)
        bool  m_attaching = false;

        /// @brief Client-area size last reported to the renderer (used to turn "size changed" into `Resize`)
        /// @note 0 means "must notify once on the next frame"; cleared on rebuild failure to force a retry.
        int   m_lastW = 0;
        int   m_lastH = 0;

        /// @brief Reusable buffer for batch conversion; only a few push_back per frame, no allocation in steady state.
        std::vector<Kit::CanvasBatch> m_batches;
    };

} // namespace Rhi
