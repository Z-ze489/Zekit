#pragma once
#include <array>
#include <atomic>
#include <condition_variable>
#include <climits>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

#include "include/FontDesc.h"
#include "include/color4f.h"

#include "ZeFreeTypeWrapper.h"
#include "ZeTextureSink.h"

namespace Kit {

    struct GlyphQuad {
        float    x = 0, y = 0, w = 0, h = 0;
        float    u0 = 0, v0 = 0, u1 = 1, v1 = 1;
        uint32_t texture = 0;
        bool     isColor = false;   /// < Color glyph (emoji): take the full RGBA of the texture instead of only coverage
    };

    /// @brief Glyph renderer: metrics on the main thread, rasterization/upload through the pipeline.
    /// LayoutText reads metrics synchronously and emits ready glyphs; missing glyphs go to the worker thread.
    /// PumpReadyGlyphs must be called every frame to fetch results and upload textures (rate-limited per frame).
    class FontRenderer {
    public:
        FontRenderer();
        ~FontRenderer();
        FontRenderer(const FontRenderer&) = delete;
        FontRenderer& operator=(const FontRenderer&) = delete;

        bool Init();                     // Call when the context is already current
        void Shutdown();                 // Call before the context is destroyed (**joins the glyph thread**)

        /// @brief Whether font faces are loaded (text measurement can produce non-zero metrics)
        bool HasFaces() const { return !faces_.empty(); }

        /// @brief Generation of the current face set (+1 on Init / rebuild / shutdown)
        /// Layout uses it to notice that measurements just became available or changed font.
        uint64_t FacesEpoch() const { return facesEpoch_; }

        /// @brief Specifies the creation backend for glyph textures
        /// @param sink nullptr = built-in GL path (default);
        /// non-null = textures are created by this sink (used by the Vulkan backend)
        /// @note Call DropAllGlyphTextures() before switching backends;
        void SetTextureSink(ITextureSink* sink) { sink_ = sink; }

        /// @brief Sets physical pixels per logical unit (default 1.0);
        /// layout and text measurement are unchanged, only texture resolution changes.
        /// @note When the value changes, all glyph textures are dropped and faces re-sized on next use;
        /// same-value calls are idempotent.
        void SetScale(float scale);

        /// @brief Drops all uploaded glyph textures at once (used when switching backends / shutting down)
        /// Must be called before SetTextureSink: handles are released by the current sink_. Font faces are unaffected.
        /// Also invalidates in-flight glyph tasks (size epoch +1, returned results discarded).
        void DropAllGlyphTextures();

        /// @brief Rebuilds the face list when ftw's preferred system font changed.
        /// Returns true when faces/textures were rebuilt (callers should invalidate layout/paint caches).
        /// Safe to call before Init (records the value only; Init picks it up).
        bool RefreshDefaultFont();

        /// @brief Lays out a run of text into glyph quads (vertex level, for FrameCollector assembly)
        /// @param baseX, baseY start x and baseline y (top-left origin); the run origin is snapped to integer pixels
        /// @return one quad per visible glyph (with texture name and UV);
        /// unrasterized glyphs emit no quad but still advance the pen
        std::vector<GlyphQuad> LayoutText(std::string_view utf8,
            const FontDesc& font,
            float baseX, float baseY,
            float letterSpacing = 0.0f);

        /// @brief Measures a run of text (no vertices, only the bounding box), for alignment/centering layout
        /// @return width (sum of advances) and height (ascent+descent); returns 0 when faces_ is empty or text is empty
        /// @note Uses the same glyph metrics as LayoutText, so results match the painted text; no rasterization is triggered.
        TextMetrics MeasureText(std::string_view utf8, const FontDesc& font,
            float letterSpacing = 0.0f);

        // Glyph pipeline (used by backend / window side)

        /// @brief Fetches glyphs already rasterized by the worker thread and creates textures for at most budget of them
        /// @return the number of textures actually created
        /// @note Must be called by the thread that holds the render context (texture creation goes through the sink).
        /// @note LayoutText also calls it internally when the result queue is non-empty, so glyphs still flow out if the host forgets.
        int PumpReadyGlyphs(int budget);

        /// @brief Whether any glyph is still alive in the pipeline (queued / rasterizing / awaiting upload)
        /// True means the picture has not settled yet, so another frame is needed.
        bool HasGlyphWork() const;

        /// @brief Sets the "new glyph ready" callback, invoked on the glyph thread.
        /// @note The callback must not touch the GPU, widget tree or renderer; those belong to the UI thread.
        /// Passing an empty function object unregisters it; Shutdown() clears it after joining.
        void SetWakeCallback(std::function<void()> cb);

        /// @brief Single-round budget for "rasterize synchronously when there is no backlog" (count)
        /// @param n <= 0 = disable the synchronous fast path (all glyphs go to the worker thread;
        /// the first frame will have one "empty text" moment)
        /// Default 24. A batch of new glyphs smaller than it is done on the spot (within about 1ms);
        void SetSyncRasterBudget(int n) { syncBudget_ = n; }

        /// @brief Number of currently pending (not uploaded) glyph tasks (for diagnostics)
        int PendingGlyphCount() const;

        // Two observables for fragment caching: ContentEpoch (+1 when new textures land or on global invalidation) and MissCount
        // (cumulative "glyph has no texture yet" during layout). A fragment records the epoch at record time and is not reused if it changed.
        // A fragment that missed glyphs must not be reused even if the epoch is unchanged.

        /// @brief Glyph content epoch (+1 when new textures land / global invalidation)
        uint64_t ContentEpoch() const { return contentEpoch_; }

        /// @brief Glyph texture destruction epoch (+1 only in DropAllGlyphTextures)
        /// @note Tracks handle invalidation only (backend switch / scale change);
        /// once it changes, all fragments must be re-recorded, no exceptions.
        uint64_t DropEpoch() const { return dropEpoch_; }

        /// @brief Cumulative count of missing glyphs during layout; monotonically increasing, compare only as a difference.
        uint64_t MissCount() const { return missCount_; }

    private:
        /// @brief State machine of one glyph
        /// Distinguishes "not made yet" from "genuinely absent" so missing glyphs are not re-queued every frame.
        enum class GState : uint8_t {
            Pending,   /// < needs to be made, but not yet queued (queue full / no sink)
            Queued,    /// < handed to the glyph thread (or currently rasterizing)
            Ready,     /// < has texture, can emit quad
            Missing    /// < the font does not contain this glyph (or the bitmap is empty) -- final result, no retry
        };

        struct GlyphTex {
            /// Texture handle: opaque to the backend. Created by GL by default (= GL texture name);
            /// after an ITextureSink is installed it is allocated by that sink (the Vulkan backend uses a VkImage table index).
            uint32_t tex = 0;
            int      w = 0, h = 0;
            int      bearingX = 0, bearingY = 0;
            int      advanceX = 0;
            bool     isColor = false;
            GState   state = GState::Ready;

            bool drawable() const {
                return state == GState::Ready && tex != 0 && w > 0 && h > 0;
            }
        };

        /// @brief Creation backend for glyph textures (nullptr = built-in GL path)
        ITextureSink* sink_ = nullptr;

        /// @brief Render scale: physical pixels per logical unit (desktop 1.0 / mobile density)
        /// Affects only rasterization font size (x scale) and geometry conversion (/ scale);
        /// callers still see only logical units.
        float scale_ = 1.0f;

        /// @brief Logical font size -> physical font size used for rasterization (applies scale_, lower bound 1)
        /// @param logicalPx logical font size; 0 = use the default size (pixelSize_)
        unsigned int PhysicalSizeOf(unsigned int logicalPx) const {
            if (logicalPx == 0) logicalPx = pixelSize_ ? pixelSize_ : 1u;
            const float s = (scale_ > 0.0f) ? scale_ : 1.0f;
            const unsigned int px = static_cast<unsigned int>(logicalPx * s + 0.5f);
            return px > 0 ? px : 1u;
        }

        std::vector<std::unique_ptr<ftw::FontFace>> faces_;   /// < primary font first, fallback fonts (emoji/symbol) after

        /// @brief ftw::DefaultFontEpoch() the current faces_ were built with
        uint32_t facesFontEpoch_ = 0;

        /// @brief Generation of faces_ (see FacesEpoch())
        uint64_t facesEpoch_ = 0;

        /// @brief Glyph cache for one font size (codepoint -> uploaded glyph texture)
        struct SizeCache {
            /// @brief Sentinel for "ASCII advance not computed yet".
            static constexpr int kAsciiUnknown = INT_MIN;

            std::unordered_map<char32_t, GlyphTex> glyphs;

            /// @brief Codepoint -> advance (metrics cache, independent of bitmaps)
            /// MeasureText reads this cache and never triggers rasterization; keep it populated before layout queries.
            std::unordered_map<char32_t, int> advances;

            /// @brief Direct-mapped cache for ASCII advances (the hot path of text measuring);
            /// avoids two hash lookups per character.
            std::array<int, 128> asciiAdv = [] {
                std::array<int, 128> a;
                a.fill(kAsciiUnknown);
                return a;
            }();
        };

        /// @brief Glyph cache bucketed by font size, so multiple font sizes coexist library-wide.
        /// Textures are released only at Shutdown; no font size invalidates another's glyph textures.
        /// Cost is one texture per font size x codepoint.
        std::unordered_map<unsigned int, SizeCache> caches_;

        /// @brief Font size currently loaded by faces_; affects only the bitmap size obtained by subsequent loadGlyph.
        /// @note Stays 0 unless all faces successfully changed size, so the next call retries instead of laying out with old bitmaps.
        unsigned int faceSize_ = 0;

        /// @brief Confirmed font size of each face (same length as faces_; 0 = unconfirmed)
        /// Avoids re-rasterizing all glyphs of the primary font and emoji on every font size switch, since setPixelSize internally calls clearCache.
        std::vector<unsigned int> faceSizes_;

        unsigned int                                pixelSize_ = 0;   /// < default font size (used when FontDesc does not specify one)

        /// @brief Sets each face to font size px (does not touch any uploaded glyph texture)
        void            EnsureFaceSize(unsigned int px);

        // Glyph pipeline: main thread owns faces_/faceSizes_/caches_/sink_/texture handles;
        // glyph thread owns workerFaces_/workerLib_.
        // tasks_/done_ are shared and must be accessed only under mtx_.
        // The glyph thread uses its own independent FT_Library; never share a FreeType library instance across threads.

        struct GlyphTask {
            unsigned int px = 0;
            char32_t     cp = 0;
            uint64_t     epoch = 0;   /// < size epoch; returned results with a mismatched epoch are discarded
        };

        struct GlyphDone {
            GlyphTask        task;
            ftw::GlyphBitmap bmp;     /// < the bitmap itself (produced by the worker thread, consumed by the main thread)
            bool             found = false;   /// < false = the font genuinely does not contain this glyph
        };

        std::thread                       worker_;
        mutable std::mutex                mtx_;
        std::condition_variable           cv_;
        std::deque<GlyphTask>             tasks_;      /// < main thread -> glyph thread
        std::deque<GlyphDone>             done_;       /// < glyph thread -> main thread
        std::atomic<bool>                 stopping_{ false };
        std::atomic<int>                  queued_{ 0 };   /// < number of glyphs in the pipeline (including in-flight)
        std::atomic<uint64_t>             epoch_{ 0 };    /// < size epoch (+1 on SetScale / DropAll)

        std::shared_ptr<ftw::Library>              workerLib_;     /// < library exclusive to the glyph thread
        std::vector<std::unique_ptr<ftw::FontFace>> workerFaces_;   /// < font faces exclusive to the glyph thread
        std::vector<unsigned int>                  workerFaceSizes_; /// < confirmed font sizes, same length as workerFaces_
        unsigned int                               workerFacePx_ = 0;
        uint32_t                                   workerFontEpoch_ = 0;   /// < preferred-font epoch workerFaces_ were built with

        std::function<void()>   wake_;            /// < callback when new glyphs are ready (executed on the glyph thread)

        int  syncBudget_ = 24;      /// < number allowed to rasterize synchronously when there is no backlog (per "batch")
        int  syncUsed_ = 0;         /// < how many were done synchronously this round

        /// @brief Glyph content epoch; read/written only on the main thread.
        uint64_t contentEpoch_ = 1;
        uint64_t dropEpoch_ = 1;    /// < texture destruction epoch (+1 only in DropAllGlyphTextures)
        uint64_t missCount_ = 0;    /// < layout missing-glyph counter (monotonically increasing)

        void StartWorker();
        void StopWorker();
        void WorkerMain();

        /// @brief Implementation of PumpReadyGlyphs (**does not reset** the synchronous budget)
        /// @details LayoutText's fallback fetch runs here once per widget;
        /// resetting the budget would amplify synchronous rasterization per screen.
        int PumpInternal(int budget);

        /// @brief Gets the cache entry for codepoint cp at font size px (creates it if absent;
        /// queues it into the pipeline when needed)
        /// @return pointer to the cache entry (may not be in a drawable state)
        const GlyphTex* Resolve(char32_t cp, unsigned int pxPhys);

        /// @brief Synchronous rasterization + upload (main thread, fast path when there is no backlog)
        /// @return whether a drawable glyph was successfully produced
        bool RasterizeSync(char32_t cp, unsigned int pxPhys, GlyphTex& out);

        /// @brief Queues a task into the pipeline
        /// @return false = queue is full (limit kMaxQueuedTasks); the caller should keep it Pending
        bool Enqueue(char32_t cp, unsigned int pxPhys);

        /// @brief Advance width of a codepoint at that physical font size (metrics only, does not trigger rasterization)
        /// @details Results are cached in SizeCache::advances; FreeType computes metrics only, 2~5 microseconds per call.
        int AdvanceOf(char32_t cp, unsigned int pxPhys);

        /// @brief Whether the pipeline is idle (nothing queued / in flight / awaiting upload)
        bool PipelineIdle() const;

        /// @brief Commits one rasterization result into the cache (main thread; texture creation happens here)
        void CommitResult(GlyphDone&& r);
    };

} // namespace Kit
