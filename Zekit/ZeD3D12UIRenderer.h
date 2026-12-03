#pragma once
/// @file ZeD3D12UIRenderer.h
/// @brief D3D12 UI renderer for Zekit, counterpart of `Vk::VkUIRenderer` / `Kit::UIRenderer`.
/// Implements `Kit::ITextureSink` and paints in the `D3D12Context` frame callback between `ClearRenderTargetView` and `EndRenderPass`.
/// Does not own `D3D12Context`: call `Init(ctx)` after ctx is ready and `Shutdown()` before `ctx.cleanup()`.

#include "ZeTextureSink.h"
#include "ZeD3D12Context.h"

#include <cstdint>
#include <functional>
#include <vector>

namespace Kit { class FrameCollector; }

namespace Dx {

    class D3D12UIRenderer : public Kit::ITextureSink {
    public:
        D3D12UIRenderer() = default;
        ~D3D12UIRenderer() override;

        D3D12UIRenderer(const D3D12UIRenderer&) = delete;
        D3D12UIRenderer& operator=(const D3D12UIRenderer&) = delete;

        /// @brief Creates root signature / PSO / sampler / descriptor heaps / per-frame upload buffers
        /// @return false = creation failed (caller should fall back to GL/Vk instead of drawing with an empty pipeline)
        bool Init(D3D12Context& ctx);

        /// @brief Destroys all resources (must be called before ctx.cleanup())
        void Shutdown();

        bool isReady() const { return m_pipeline != nullptr; }

        /// @brief Paints one UI frame. Called by the D3D12Context frame callback, must be inside a render pass.
        /// @param fc display list of this frame (widgets already filled during frame collection)
        /// @param frame current frame info (command list / frame slot / size / target format)
        /// @return number of draw calls actually submitted (0 = nothing to draw this frame)
        int Draw(const Kit::FrameCollector& fc, const D3D12Context::FrameInfo& frame);

        // Kit::ITextureSink: font atlas and image cache textures are created through these overrides.
        uint32_t CreateGray(int w, int h, const uint8_t* pixels, int pitch) override;
        uint32_t CreateRGBA(int w, int h, const uint8_t* pixels, int pitch, bool bgra) override;
        void     Destroy(uint32_t tex) override;

        /// @brief Number of currently cached textures (including free slots)
        size_t textureCount() const { return m_textures.size(); }

    private:
        // Resources

        /// @brief One uploaded texture and its SRV / sampler descriptor slots
        /// SRV is written once at creation and stays valid across frames;
        /// the batch loop rebinds the descriptor table per draw call when the texture changes.
        struct Texture {
            Microsoft::WRL::ComPtr<ID3D12Resource>     resource;
            D3D12_CPU_DESCRIPTOR_HANDLE                srvCpu{};   /// < read-only view does not need a CPU handle, kept for reference
            UINT                                       srvSlot = 0;/// < SRV slot in the shader-visible heap
            bool                                       occupied = false; /// < false = destroyed, reusable
        };

        /// @brief Upload buffer of one frame slot (upload heap, CPU can write directly)
        /// Map once to get a long-lived pointer; each frame memcpy to the offset, do not Map/Unmap every frame.
        /// One slot per frame so the CPU preparing frame N+1 does not overwrite vertices the GPU is still reading.
        struct FrameBuffers {
            Microsoft::WRL::ComPtr<ID3D12Resource> vbo;
            uint8_t*       vboMapped = nullptr;
            D3D12_GPU_VIRTUAL_ADDRESS vboGpu = 0;
            UINT64         vboCap = 0;

            Microsoft::WRL::ComPtr<ID3D12Resource> ibo;
            uint8_t*       iboMapped = nullptr;
            D3D12_GPU_VIRTUAL_ADDRESS iboGpu = 0;
            UINT64         iboCap = 0;
        };

        // Creation/Destruction
        bool createRootSignature();
        bool createPipeline(DXGI_FORMAT rtvFormat);
        bool createSampler();
        bool createDescriptorHeap();
        void createFrameBuffers();
        void destroyFrameBuffers(FrameBuffers& fb);

        /// @brief Uploads one texture (grayscale / RGBA differ only in format and repacking)
        /// @param srcFormat DXGI_FORMAT_R8_UNORM or DXGI_FORMAT_R8G8B8A8_UNORM
        /// @param bytesPerPixel 1 or 4
        /// @return texture handle (0 = failure)
        uint32_t uploadTexture(int w, int h, const uint8_t* pixels, int pitch,
                               DXGI_FORMAT srcFormat, int bytesPerPixel, bool swapRedBlue);

        /// @brief Handle -> SRV slot; returns the dummy texture's slot when invalid or out of range
        UINT srvSlotFor(uint32_t handle) const;

        uint32_t allocSlot();
        void     releaseSlot(uint32_t handle);

        // @brief Executes a command segment immediately on the command queue and waits for it to complete (used for texture upload)
        void runOneShot(const std::function<void(ID3D12GraphicsCommandList*)>& fn);

        /// @brief Ensures the vertex/index buffer of frame slot slot can hold at least n bytes
        bool ensureCapacity(FrameBuffers& fb, UINT64 vertexBytes, UINT64 indexBytes);

        /// @brief Creates an upload-heap buffer and Maps it long-term
        static bool createUploadBuffer(ID3D12Device* device, UINT64 bytes,
                                       ID3D12Resource** out,
                                       uint8_t** outMapped,
                                       D3D12_GPU_VIRTUAL_ADDRESS* outGpu);

    private:
        D3D12Context* m_ctx = nullptr;

        // ---- Pipeline ----
        Microsoft::WRL::ComPtr<ID3D12RootSignature> m_rootSignature;
        Microsoft::WRL::ComPtr<ID3D12PipelineState> m_pipeline;
        DXGI_FORMAT m_pipelineFormat  = DXGI_FORMAT_UNKNOWN;
        UINT        m_pipelineSamples = 1;

        // Two descriptor heaps: a shader-visible SRV heap and a sampler heap, each bound as one root signature table.
        // D3D12 permits a single combined heap, but separate heaps are used here for clarity.
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> m_srvHeap;
        UINT m_srvDescriptorSize = 0;
        UINT m_srvNextSlot = 0;          /// < next free SRV slot (simple linear allocation)
        std::vector<UINT> m_freeSrvSlots;/// < slots reclaimed by Destroy

        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> m_samplerHeap;
        UINT m_samplerDescriptorSize = 0;
        bool m_samplerWritten = false;

        // ---- Vertex/index buffers (per frame slot) ----
        std::vector<FrameBuffers> m_frames;

        // ---- Texture table ----
        std::vector<Texture>  m_textures;
        uint32_t              m_dummyTex = 0;   /// < 1x1 white image: solid-color batches also need a valid SRV
        bool                  m_overflowWarned = false;

        /// @brief SRV heap limit (fixed large heap instead of dynamic growth)
        static constexpr UINT kMaxTextures = 8192;
    };

} // namespace Dx
