#pragma once
#include "include/color4f.h"
#include "include/FontDesc.h"
#include "include/ZePlotTypes.h"    // PlotVertex: foreign vertices, triangles fed in by the canvas
#include "include/ZeTheme.h"        // Theme: the single source of style values
#include "include/image_types.h"    // ImageHandle / BackgroundImage / BgImageDrawMode: image draw params
#include "ZeFontRenderer.h"

#include "Shape.h"      // Primitive layer (project root, internal; include/ is the public API)

#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

namespace Kit {

    class ImageStore;   // Image resource cache (see ZeImageStore.h in the render layer)

    // Vertex: position + color + UV + five rounded-rect SDF params (cx/cy center, hw/hh half extents, rad corner radius;
    // 0 for plain rect).
    // SDF params apply only to solid-color primitives; AddText fills all five with 0.
    // Edge alpha fades over exactly 1 px to match MSAA;
    struct UIVertex {
        float x = 0.f, y = 0.f;
        float r = 0.f, g = 0.f, b = 0.f, a = 1.f;
        float u = 0.f, v = 0.f;
        float cx = 0.f, cy = 0.f;    // Rounded-rect center
        float hw = 0.f, hh = 0.f;    // Half width / half height
        float rad = 0.f;             // Corner radius (0 = square rect, no SDF)
    };
    static_assert(sizeof(UIVertex) == 13 * sizeof(float),
        "UIVertex must be exactly 13 tightly packed floats");

    class FrameCollector {
    public:
        struct Batch {
            uint32_t texture = 0;   // 0 = solid color, no texture
            uint32_t indexOffset = 0;
            uint32_t indexCount = 0;
            bool     isColor = false;   // True when the texture is a color glyph (emoji)
        };

        // Clip stack (primitive-level rect clipping; keeps overlays unclipped).
        // Layout containers call PushClip(content rect) before their children;
        // overlay widgets call ResetClip() before drawing popups.
        // PushClip intersects with the current clip domain, so it only shrinks.

        // Push a clip rect, intersected with the current clip domain (only shrinks).
        void PushClip(float x, float y, float w, float h);

        // Pop one clip level, restoring the clip domain from before the push.
        void PopClip();

        // Clear the whole clip stack back to "no clipping" (overlays escape containers).
        void ResetClip();

        // Read the current effective clip rect in absolute client coordinates.
        // Returns false when nothing is clipped; out params are then meaningless.
        // Read-only probe used by Window for viewport culling to skip Paint of fully hidden widgets.
        bool CurrentClip(float& x, float& y, float& w, float& h) const {
            if (!hasClip_) return false;
            x = currentClip_.x; y = currentClip_.y;
            w = currentClip_.w; h = currentClip_.h;
            return true;
        }

        void AddRect(float x, float y, float w, float h, const Color4f& c, float radius = 0.0f);

        // Axis-aligned solid rectangle without the SDF shape path (faster on
        // software rasterizers for large fills / hairlines / selection).
        void AddFlatRect(float x, float y, float w, float h, const Color4f& c);

        // Same as AddRect but ignores the active clip (focus rings that peek 2px outside a layout box).
        void AddRectUnclipped(float x, float y, float w, float h, const Color4f& c, float radius = 0.0f);

        // Stroke a dashed or dotted line along a rounded-rect path, inset by width/2 so the stroke fills the outer band.
        // Returns true when appended; false on degenerate params (w/h/width <= 0, dashLen/gapLen <= 0), appending nothing.
        // @return false appends nothing.
        bool AddDashedRect(float x, float y, float w, float h, float radius,
            float width, float dashLen, float gapLen, const Color4f& color);

        // Append a segment of primitive geometry; the caller supplies the color.
        // cx/cy/hw/hh/rad are rounded-rect SDF params: non-zero half extents give exact 1 px edge fade and pad geometry by 1.5 px;
        // 0 falls back to hard edges plus MSAA.
        // Returns true when appended; false when DrawMode is not Triangles (skipped with a one-time log).
        bool AddGeometry(const Geometry& geo, const Color4f& color,
            float cx = 0.f, float cy = 0.f,
            float hw = 0.f, float hh = 0.f, float rad = 0.f);

        // Append one shape (calls shape.build() internally); same as AddGeometry.
        // Always pass all five SDF params for circles and rounded rects, else the edge falls back to plain MSAA (polygonal circles).
        // cx, cy must be the shape's own center; geometry padding is done around it.
        bool AddShape(const Shape& shape, const Color4f& color,
            float cx = 0.f, float cy = 0.f,
            float hw = 0.f, float hh = 0.f, float rad = 0.f);

        // Append a batch of foreign triangles (position + per-vertex color), merged triangle by triangle.
        // count must be a multiple of 3; dx/dy translate the batch into client coordinates.
        // Returns false on degenerate input (count 0 or not a multiple of 3), appending nothing.
        bool AddTriangles(const PlotVertex* verts, std::size_t count,
            float dx = 0.f, float dy = 0.f);

        void AddText(std::string_view utf8, const FontDesc& font,
            float x, float y, const Color4f& color, float letterSpacing = 0.0f);

        // Deferred text run for batch-coalesced overlay text (built-in inspector).
        // Layout is deferred until AddTextBatch so glyphs can be grouped by texture into
        // one draw batch per glyph instead of one batch per glyph occurrence.
        struct DeferredText {
            std::string text;
            FontDesc    font;
            float       x = 0.0f;
            float       y = 0.0f;   // baseline
            Color4f     color;
            float       letterSpacing = 0.0f;
        };

        // Lays out and appends a batch of text runs, sorted by glyph texture so identical
        // glyphs share a batch regardless of which string they came from.
        // Intended for overlay/debug text; widget text keeps the verified AddText path.
        void AddTextBatch(const std::vector<DeferredText>& runs);

        // Measure a text run (forwarded to the internal FontRenderer) for alignment.
        // Returns the text bounding box (width = advance sum, height = ascent + descent), or 0 when there is no font or the text is empty.
        TextMetrics MeasureText(std::string_view utf8, const FontDesc& font,
            float letterSpacing = 0.0f);

        // Images (texture primitives)
        // Widgets store only the image path and pass it at Paint time;
        // decoding and texture upload are done by ImageStore, deduplicated and cached by path.
        // Drawing uses AppendQuadClipped plus a (texture, isColor=true) batch;

        // Image cache in effect for this frame (injected by Window every frame, borrowed).
        void SetImageStore(ImageStore* store) { images_ = store; }
        // Currently injected image cache (may be nullptr).
        ImageStore* GetImageStore() const { return images_; }

        // Final draw rect and matching UVs for one image (a draw-mode conversion).
        // Produced by ComputeImageRect; Tiled mode describes only the first tile.
        struct ImageDrawRect {
            float x = 0.f, y = 0.f, w = 0.f, h = 0.f;   // Draw rect (client coordinates)
            float u0 = 0.f, v0 = 0.f, u1 = 1.f, v1 = 1.f; // Matching texture UVs
        };

        // Convert draw mode and alignment into a draw rect plus UVs (pure, no GL).
        // Returns an all-zero rect when w / h or the image is invalid; Tiled returns only the first tile.
        // hAlign / vAlign apply to Origin only (see the contract in image_types.h).
        static ImageDrawRect ComputeImageRect(const BackgroundImage& img,
            float x, float y, float w, float h,
            BgImageDrawMode mode = BgImageDrawMode::Stretch,
            BgImageHAlign   hAlign = BgImageHAlign::Center,
            BgImageVAlign   vAlign = BgImageVAlign::Middle);

        // Append an image by path (the widget-facing entry point).
        // Returns true when appended; false when no image cache is injected or the path fails to load.
        // Requires a current GL context, same as AddText.
        bool AddImage(std::string_view path,
            float x, float y, float w, float h,
            BgImageDrawMode mode = BgImageDrawMode::Stretch,
            BgImageHAlign   hAlign = BgImageHAlign::Center,
            BgImageVAlign   vAlign = BgImageVAlign::Middle,
            const Color4f& tint = Color4f::White());

        // Same as AddImage, with an explicit raster target size for vector
        // formats (0,0 = codec default). The ImageStore cache key includes it.
        bool AddImageSized(std::string_view path,
            float x, float y, float w, float h,
            uint32_t targetWidth, uint32_t targetHeight,
            BgImageDrawMode mode = BgImageDrawMode::Stretch,
            BgImageHAlign   hAlign = BgImageHAlign::Center,
            BgImageVAlign   vAlign = BgImageVAlign::Middle,
            const Color4f& tint = Color4f::White());

        // Append an image by RCDATA resource ID, cached by ImageStore under ":res:<id>".
        // Returns false when no image cache is injected or the resource is missing or fails to decode.
        // The resource must be RCDATA, not ICON; the image decoder cannot read .ico containers.
        bool AddImageResource(int resId,
            float x, float y, float w, float h,
            BgImageDrawMode mode = BgImageDrawMode::Stretch,
            BgImageHAlign   hAlign = BgImageHAlign::Center,
            BgImageVAlign   vAlign = BgImageVAlign::Middle,
            const Color4f& tint = Color4f::White());

        // Append a textured quad with explicit UVs using the grayscale coverage path
        // (texture .r multiplies the vertex color alpha). Used by text atlases so many
        // glyphs sharing one texture collapse into a single batch.
        bool AddCoverageQuad(ImageHandle handle,
            float x, float y, float w, float h,
            float u0, float v0, float u1, float v1,
            const Color4f& color);

        // Append an image by resolved handle (atlases, or a reused texture).
        // handle comes from ImageStore::Load. Returns true when appended;
        // false on an invalid handle or a missing image cache.
        bool AddImageHandle(ImageHandle handle,
            float x, float y, float w, float h,
            BgImageDrawMode mode = BgImageDrawMode::Stretch,
            BgImageHAlign   hAlign = BgImageHAlign::Center,
            BgImageVAlign   vAlign = BgImageVAlign::Middle,
            const Color4f& tint = Color4f::White());

        // Query an image's natural pixel size for layout measurement (may load it).
        // Returns true when the size is available; false when no image cache is injected or the load fails.
        // Widgets use it to size icons when no explicit icon size is given.
        bool ImageSize(std::string_view path, float& w, float& h) const;

        void Clear();
        bool Empty() const;
        const std::vector<UIVertex>& Vertices() const { return verts_; }
        const std::vector<uint32_t>& Indices()  const { return idx_; }
        const std::vector<Batch>& Batches()  const { return batches_; }

        // Fragments (the retained-mode payload): a snapshot of the primitives one widget drew, in absolute client coords.
        // A clean widget (same invalidation key) is merged verbatim instead of repainted;
        // each fragment carries its own batch list.
        // indexOffset is 0-based at the fragment's own start, so a fragment can be merged anywhere without knowing its frame offset.
        struct Fragment {
            std::vector<UIVertex> verts;
            std::vector<uint32_t> idx;
            std::vector<Batch>    batches;

            void Clear() { verts.clear(); idx.clear(); batches.clear(); }
            bool Empty() const { return idx.empty(); }
        };

        // Merge a fragment verbatim (vertices copied, indices offset by the current vertex count, batches re-coalesced).
        // Merging only happens when the frame's last batch shares the fragment's first texture;
        // indices are already contiguous,
        // so this yields the same batch split as individual RegisterBatch calls.
        void AppendFragment(const Fragment& f);

        // Merge a fragment with a translation and an extra alpha multiplier (drag preview overlay).
        // Positions and SDF centers are translated; all vertex alphas are multiplied by alphaMul; batches re-coalesced.
        void AppendFragmentTranslated(const Fragment& f, float dx, float dy, float alphaMul);

        // Append another collector's geometry translated by (dx, dy); positions and SDF centers move, all other data is kept.
        // Used by the built-in canvas surface to map host client coordinates into the canvas-local surface.
        void AppendTranslated(const FrameCollector& src, float dx, float dy);

        // Enter "record into fragment" mode: swaps this collector's three containers with those of f.
        // Must be paired with EndCapture on the same f.
        void BeginCapture(Fragment& f);

        // Swap the accumulated primitives with a snapshot in O(1) (capacity follows the buffers).
        // Used by the frame-skip gate to keep the last submitted frame without copying it.
        void SwapPayload(Fragment& other) {
            std::swap(verts_, other.verts);
            std::swap(idx_, other.idx);
            std::swap(batches_, other.batches);
        }

        // Leave record mode: hand the accumulated primitives back to f.
        void EndCapture(Fragment& f);

        // Current clip stack depth; recording uses it to confirm a widget left the stack in balance.
        int ClipDepth() const { return static_cast<int>(clipStack_.size()); }

        // ---- 整体透明度栈（显示型控件 disabled 时整体淡出用）----
        // 契约：作用域内所有颜色发射入口（AddRect/AddDashedRect/AddGeometry/AddShape/
        // AddTriangles/AddText/AddImage*）都会把颜色 alpha 乘以当前倍率，保证背景、描边、
        // 文字、图片在同一 disabled 表达下一致变淡；不影响几何位置与布局。Push/Pop 必须成对。
        static constexpr int kMaxOpacityDepth = 32;

        void PushOpacity(float mul) {
            const float cur = opacityDepth_ > 0 ? opacityStack_[opacityDepth_ - 1] : 1.0f;
            if (mul < 0.0f) mul = 0.0f;
            if (mul > 1.0f) mul = 1.0f;
            if (opacityDepth_ < kMaxOpacityDepth)
                opacityStack_[opacityDepth_++] = cur * mul;
        }
        void PopOpacity() { if (opacityDepth_ > 0) --opacityDepth_; }
        float CurrentOpacity() const {
            return opacityDepth_ > 0 ? opacityStack_[opacityDepth_ - 1] : 1.0f;
        }
        // Task-facing aliases: same multiplication contract, fixed-capacity (no per-frame heap allocation).
        void PushAlpha(float mul) { PushOpacity(mul); }
        void PopAlpha() { PopOpacity(); }

        // ---- 2D transform stack (used by widget scale / rotation animations) ----
        // The transform applies to primitives appended while active. When the stack is empty
        // (the normal case) every append path takes the original zero-overhead route.
        void PushTransform(float originX, float originY,
                           float scaleX, float scaleY, float rotationRadians);
        /// @brief Pushes a pure translation (used by scroll views); cheap per-vertex path.
        void PushTranslate(float dx, float dy);
        void PopTransform();
        bool HasTransform() const { return xfDepth_ > 0; }
        bool HasRotation() const {
            return xfDepth_ > 0 && xfStack_[xfDepth_ - 1].rotated;
        }

        // RAII 守卫：mul >= 1 时不入栈（normal 状态零开销、像素零变化）；析构自动出栈。
        class OpacityGuard {
        public:
            OpacityGuard(FrameCollector& fc, float mul) : fc_(&fc) {
                if (mul < 1.0f) { fc.PushOpacity(mul); active_ = true; }
            }
            ~OpacityGuard() { if (active_) fc_->PopOpacity(); }
            OpacityGuard(const OpacityGuard&) = delete;
            OpacityGuard& operator=(const OpacityGuard&) = delete;
        private:
            FrameCollector* fc_;
            bool active_ = false;
        };

        // Injected by Window every frame (borrowed, not owned).
        void SetFontRenderer(FontRenderer* fr) { font_ = fr; }

        // Inject the theme for this frame (Window calls this every frame; borrowed).
        void SetTheme(const Theme* theme) { theme_ = theme; }

        // Theme in effect for this frame.
        // Falls back to a built-in light theme when nothing was injected, so widgets always get a value instead of null-checking.
        const Theme& GetTheme() const {
            static const Theme kFallback = Themes::Light();
            return theme_ ? *theme_ : kFallback;
        }

    private:
        std::vector<UIVertex>  verts_;
        std::vector<uint32_t>  idx_;
        std::vector<Batch>     batches_;
        FontRenderer* font_ = nullptr;
        const Theme*  theme_ = nullptr;
        ImageStore*   images_ = nullptr;   // Image cache (borrowed, injected by Window each frame)

        // 颜色 alpha 乘以当前整体透明度倍率（normal 时倍率为 1，原样返回）。
        Color4f OpacityScaled(const Color4f& c) const {
            const float op = CurrentOpacity();
            if (op >= 1.0f) return c;
            Color4f out = c;
            out.a *= op;
            return out;
        }

        // ---- 整体透明度栈（固定容量，绘制期零堆分配） ----
        float opacityStack_[kMaxOpacityDepth] = {};
        int   opacityDepth_ = 0;

        // ---- 2D affine transform stack (identity fast path when empty) ----
        struct Xf2D {
            float a = 1.f, b = 0.f, c = 0.f, d = 1.f;
            float tx = 0.f, ty = 0.f;
            bool rotated = false;
            bool translationOnly = false;
        };
        static constexpr int kMaxTransformDepth = 16;
        Xf2D xfStack_[kMaxTransformDepth] = {};
        int  xfDepth_ = 0;

        void ApplyCurrentTransform(UIVertex& v) const;

        // ---- Clip stack ----
        // 每层存储“压栈后的生效矩形”（已与下层求交），PopClip 直接取新栈顶，O(1)。
        // currentClip_ 始终等于栈顶生效矩形；空栈表示无裁剪（hasClip_ == false）。
        struct ClipRect { float x, y, w, h; };
        std::vector<ClipRect> clipStack_;
        ClipRect              currentClip_{ 0, 0, 0, 0 };
        bool                  hasClip_ = false;

        void AppendQuad(const UIVertex& a, const UIVertex& b,
            const UIVertex& c, const UIVertex& d,
            uint32_t texture, bool isColor);

        // Clip a single quad against the current clip domain, or append it as is.
        // Returns false when the quad lies entirely outside the domain (skipped).
        bool AppendQuadClipped(const UIVertex& a, const UIVertex& b,
            const UIVertex& c, const UIVertex& d,
            uint32_t texture, bool isColor);

        // Raw append without applying the active transform (callers already transformed).
        void AppendQuadRaw(const UIVertex& a, const UIVertex& b,
            const UIVertex& c, const UIVertex& d,
            uint32_t texture, bool isColor);

        // Single entry point for batch registration; merge rules live only here so they cannot drift apart.
        void RegisterBatch(uint32_t texture, bool isColor,
            uint32_t indexStart, uint32_t indexCount);
    };

} // namespace Kit