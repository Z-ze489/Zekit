#pragma once
#include <d3d12.h>
#include <dxgi1_6.h>
#include <dcomp.h>
#include <wrl/client.h>
#include <Windows.h>

#include "include/ZeRenderBackend.h"   // Rhi::Gpu / Rhi::DeviceInfo -- device policy and observation

#include <cstdint>
#include <functional>
#include <vector>

namespace Dx {
	using Microsoft::WRL::ComPtr;

	class D3D12Context {
	public:
  // One frame context
        struct FrameInfo {
            ID3D12GraphicsCommandList* cmd = nullptr;    /// < command list already open (inside a render pass)
            ID3D12CommandAllocator* allocator = nullptr;
            uint32_t   imageIndex = 0;                   /// < current back buffer index
            uint32_t   frameSlot = 0;                   /// < frame slot 0 ~ kFramesInFlight-1
            uint32_t   width = 0;
            uint32_t   height = 0;
            DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
        };

        /// Frame callback: called between ClearRenderTargetView and EndRenderPass
        using FrameRecordFn = std::function<void(const FrameInfo&)>;

        D3D12Context() = default;
        ~D3D12Context();

        D3D12Context(const D3D12Context&) = delete;
        D3D12Context& operator=(const D3D12Context&) = delete;

        // Initialization
        // @brief Builds a complete device + swap chain
        // @param gpu Device policy;
        // must be supplied before the adapter is created, since the adapter is chosen inside this function.
        void init(HINSTANCE hinstance, HWND hwnd, Rhi::Gpu gpu = Rhi::Gpu::Auto);

        /// @brief Shares device / command queue with another context, creates only a swap chain for this window
        /// @return false = shared source unavailable (not built), caller falls back to an independent device
        /// Only one D3D12 device per process; a second device triggers an Intel IGC driver bug, so do not create one.
        bool initShared(HINSTANCE hinstance, HWND hwnd, const D3D12Context& share);

        void cleanup();

        bool isReady() const { return m_swapchain != nullptr; }

        /// @brief Whether the swap chain really takes the per-pixel transparent path (DComp visual has been created)
        /// True only if setClearAlpha(0) was requested, dcomp.dll resolved, and CreateSwapChainForComposition/CreateVisual/SetRoot all succeeded.
        /// If false, the swap chain degrades to DXGI_ALPHA_MODE_IGNORE;
        /// the upper layer must then keep the window's redirection surface.
        bool isPerPixelTransparent() const { return m_dcompVisual != nullptr; }

        /// @brief The render device actually used (populated only after the device is built)
        /// @note isDiscrete is inferred from DXGI DedicatedVideoMemory and VendorId;
        /// driver is left empty since DXGI has no driver version.
        /// @return Valid only after the device is built.
        Rhi::DeviceInfo deviceInfo() const;

        // Draws one frame
        bool drawFrame(float r, float g, float b);

        /// @brief Sets the clear alpha (0 = transparent, 1 = opaque; default 1); also the alpha of the per-frame clear color.
        /// @details Must be called before `init` / `initShared`;
        /// it fixes the swap chain's `AlphaMode`, which `ResizeBuffers` cannot change.
        void setClearAlpha(float alpha) { m_clearAlpha = (alpha <= 0.0f) ? 0.0f : 1.0f; }

        void waitIdle();

        void setFrameRecorder(FrameRecordFn fn) { m_recordFn = std::move(fn); }

        /// @brief Swap interval for this frame (`0` = do not wait for vblank / `1` = wait once)
        /// @details Kit issues this every frame: interactive frames 0, idle frames 1. Waiting for vblank blocks the UI thread for up to 16.7ms.
        /// In windowed mode Present(0) is composited by DWM uniformly and does not tear.
        void setSwapInterval(int interval) { m_syncInterval = (interval <= 0) ? 0 : 1; }

        /// @brief Whether this frame deferred the swap chain rebuild (= window size is being changed continuously)
        /// Kit uses this to schedule a "draw later", so after the size stabilizes it can draw one more frame at the exact size.
        /// Otherwise the image stays in a stretched state.
        bool resizeDeferred() const { return m_resizeDeferred; }
        // ---- Accessors ----
        ID3D12Device* device()       const { return m_device.Get(); }
        ID3D12CommandQueue* commandQueue() const { return m_commandQueue.Get(); }
        IDXGISwapChain4* swapchain()    const { return m_swapchain.Get(); }
        DXGI_FORMAT         swapchainFormat() const { return m_swapFormat; }
        uint32_t            framesInFlight() const { return kFramesInFlight; }
        uint32_t            rtvDescriptorSize() const { return m_rtvDescriptorSize; }
        ID3D12DescriptorHeap* rtvHeap() const { return m_rtvHeap.Get(); }

        /// Gets the RTV of the specified back buffer; used by the UI renderer when drawing to the current frame.
        D3D12_CPU_DESCRIPTOR_HANDLE rtvFor(uint32_t imageIndex) const;

        /// Gets the resource of the current back buffer (for layout transitions / creating SRVs)
        ID3D12Resource* backBuffer(uint32_t imageIndex) const;

        UINT sampleCount() const { return m_msaaCount; }
        D3D12_CPU_DESCRIPTOR_HANDLE msaaRtv() const { return m_msaaRtv; }
        ID3D12Resource* msaaTarget() const { return m_msaaTarget.Get(); }

        // ---- Narrow helpers for the public D3D12 wrapper (external recording) ----
        // Waits the slot fence, resets the slot allocator and command list and
        // fills out; the caller records into out.cmd and calls endExternalFrame.
        // fenceValue receives the value signaled when this frame completes.
        bool beginExternalFrame(FrameInfo& out, uint64_t& fenceValue);
        // Closes out.cmd, executes it, signals the fence and presents.
        bool endExternalFrame(const FrameInfo& out, int syncInterval);
        // Queue-side fence helpers.
        uint64_t signalQueue();
        bool waitForFenceValue(uint64_t value, uint32_t timeoutMs = 0xFFFFFFFFu);

    private:
        // ---- Staged initialization
        void createFactory();
        /// @brief Picks the adapter according to the `Rhi::Gpu` policy (the policy is applied here, not judged elsewhere)
        void pickAdapter(Rhi::Gpu gpu);
        void createDevice();
        void createCommandQueue();
        void createSwapchain();
        void createRTVs();
        void createCommandObjects();
        void createFence();

        void cleanupSwapchain();
        bool recreateSwapchain();
        void createMsaaTarget();
        void releaseMsaaTarget();

        /// @brief Swap chain buffer count = frame slot count
        /// 3 rather than 2: with 2 buffers the second Present(0) blocks until DWM takes a frame, behaving like vsync on.
        /// 3 buffers give one slot of headroom so interactive frames do not wait.
        static constexpr uint32_t kFramesInFlight = 3;

        HINSTANCE m_hinstance = nullptr;
        HWND      m_hwnd = nullptr;

        // ---- Device family ----
        ComPtr<IDXGIFactory6>       m_factory;
        ComPtr<IDXGIAdapter1>       m_adapter;
        ComPtr<ID3D12Device>        m_device;
        ComPtr<ID3D12CommandQueue>  m_commandQueue;

        // ---- Swap chain family ----
        ComPtr<IDXGISwapChain4>     m_swapchain;
        ComPtr<ID3D12DescriptorHeap> m_rtvHeap;
        uint32_t                    m_rtvDescriptorSize = 0;
        std::vector<ComPtr<ID3D12Resource>> m_backBuffers;
        DXGI_FORMAT                 m_swapFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
        uint32_t                    m_width = 0;
        uint32_t                    m_height = 0;

        static constexpr UINT       kMsaaSampleCount = 4;
        UINT                        m_msaaCount = 1;
        ComPtr<ID3D12Resource>      m_msaaTarget;
        D3D12_CPU_DESCRIPTOR_HANDLE m_msaaRtv{};

        // ---- DirectComposition (for transparent child windows only) ----
        // Alpha-blended swap chains (STRAIGHT / PREMULTIPLIED) must use CreateSwapChainForComposition + DirectComposition bound to the HWND;
        // CreateSwapChainForHwnd returns DXGI_ERROR_INVALID_CALL. Only transparent windows with clearAlpha=0 take this path.
        ComPtr<IDCompositionDevice> m_dcompDevice;   /// < DComp device (host of the composition swap chain)
        ComPtr<IDCompositionTarget> m_dcompTarget;   /// < composition target bound to the HWND
        ComPtr<IDCompositionVisual> m_dcompVisual;   /// < visual node carrying the swap chain content

        // ---- Command family ----
        std::vector<ComPtr<ID3D12CommandAllocator>> m_allocators;
        ComPtr<ID3D12GraphicsCommandList> m_commandList;

        // ---- Synchronization family ----
        ComPtr<ID3D12Fence> m_fence;
        /// @brief Fence value of the last submission for each frame slot (0 = slot has not submitted yet);
        /// records a value, not a counter.
        /// Per-slot wait: GetCompletedValue() < m_fenceValues[slot]; queue drain: GetCompletedValue() < m_globalFenceValue.
        /// Do not increment per slot; global progress is tracked only by m_globalFenceValue.
        std::vector<uint64_t> m_fenceValues;
        uint64_t m_globalFenceValue = 0;   /// < globally monotonically increasing fence value (total queue progress)
        HANDLE m_fenceEvent = nullptr;
        uint32_t m_frameIndex = 0;

        FrameRecordFn m_recordFn;

        /// @brief Swap interval for this frame, issued by Kit every frame; set via setSwapInterval.
        int m_syncInterval = 1;

        /// @brief Clear alpha (0 = transparent background, 1 = opaque; see setClearAlpha)
        /// @details Used by createSwapchain to pick AlphaMode and by drawFrame as the clear color alpha;
        /// both must share this source or transparency breaks.
        float m_clearAlpha = 1.0f;

        // ---- Interactive resize: do not rebuild the swap chain while dragging ----
        // ResizeBuffers waits one composition cycle (6~13ms) per call, so rebuilding every frame stalls the drag modal loop;
        // see drawFrame.
        // Deferred rebuilds are tracked by m_resizeDeferred and m_lastSizeChangeMs.
        bool     m_resizeDeferred = false;
        uint64_t m_lastSizeChangeMs = 0;   /// < time the client area size was last seen changing (steady milliseconds)
        uint64_t m_lastRecreateMs = 0;     /// < time of the last actual ResizeBuffers (fallback for long drags)
        uint32_t m_lastClientW = 0;        /// < client area size seen in the previous frame (to detect "changed again")
        uint32_t m_lastClientH = 0;

        /// @brief If the size is still changing within this many milliseconds, the user is considered to be dragging the border (use "deferred rebuild")
        /// @details Must be greater than one frame's composition cycle (120Hz ~ 8.3ms) and less than the latency perceivable after release.
        /// 80ms ~ 10 composition cycles: normal dragging (125Hz mouse) never has an 80ms gap, and after release the exact-size frame is filled in within at most 80ms.
        static constexpr uint64_t kResizeSettleMs = 80;

        /// @brief If dragging continues beyond this long, force one swap chain rebuild (otherwise it stays stretched to the old buffer)
        /// @details 800ms trades slight blur for no stutter; see the measurements in drawFrame in the .cpp.
        static constexpr uint64_t kResizeHardRefreshMs = 800;

        // Debug layer, enabled only in Debug builds.
#ifdef _DEBUG
        ComPtr<ID3D12Debug> m_debugController;
#endif
	};
}