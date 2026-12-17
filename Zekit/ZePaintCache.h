#pragma once
// Retained-mode per-widget paint cache: reuses last frame's vertices/indices/batches when the record-time key (geometry, clip, theme token, glyph tokens) is unchanged.
// Widgets that animate, scheduled a timed wakeup, or paint on top are not cached;
// appearance-only changes must call RequestRedraw() to mark dirty.
// A missed mark causes stale drawing, not wrong drawing, since any geometry/theme/glyph change re-records.

#include "ZeFrameCollector.h"

#include <cstdint>
#include <memory>

namespace Kit {

    struct Theme;   // include/ZeTheme.h -- only the pointer and token are compared here, it is not included
    class Widget;

    /// @brief Environment at fragment record time (the part identical for all widgets within a frame)
    struct PaintEnv {
        const Theme* theme = nullptr;
        uint64_t themeEpoch = 0;         /// < theme content token (in-place color change also counts as changed)
        uint64_t glyphDropEpoch = 0;     /// < glyph texture **destroy** token (all handles invalid)
        uint64_t glyphContentEpoch = 0;  /// < glyph content token (includes "a few more landed")
        uint64_t paintAllEpoch = 0;      /// < 全局“全量重绘”代次（懒失效：代次变化则任何旧 fragment 均不可复用）
    };

    /// @brief Cache of the primitives a widget painted itself, plus the key deciding whether it can be reused
    struct PaintFragment {
        FrameCollector::Fragment frag;   /// < vertices / indices / batches (client-area absolute coordinates)

        // Environment at record time; all items must be equal to allow reuse.
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;   /// < widget geometry
        bool  hasClip = false;                          /// < whether there was a clip region at record time
        float clipX = 0.0f, clipY = 0.0f, clipW = 0.0f, clipH = 0.0f;
        PaintEnv env;

        // ---- state ----
        bool valid = false;             /// < fragment usable (recorded successfully and not marked dirty)
        bool hadMissingGlyph = false;   /// < glyphs were missing at record time
        bool timed = false;             /// < a timed wakeup was scheduled at record time (cursor blinking and the like)

        void Invalidate() { valid = false; }

        /// @brief Whether this fragment can still be reused directly
        /// @param animatingSelf animating widgets are never reused
        /// @param hasClipNow / cx,cy,cw,ch clip region of this frame
        bool Reusable(const PaintEnv& e, bool animatingSelf,
                      float wx, float wy, float ww, float wh,
                      bool hasClipNow, float cx, float cy, float cw, float ch) const {
            if (!valid || timed || animatingSelf) return false;
            if (x != wx || y != wy || w != ww || h != wh) return false;
            if (hasClip != hasClipNow) return false;
            if (hasClipNow && (clipX != cx || clipY != cy || clipW != cw || clipH != ch))
                return false;
            if (env.theme != e.theme || env.themeEpoch != e.themeEpoch) return false;
            // 懒全量失效：全量重绘代次变化后，旧 fragment 一律不得复用（等价于全树标脏）
            if (env.paintAllEpoch != e.paintAllEpoch) return false;
            if (env.glyphDropEpoch != e.glyphDropEpoch) return false;
            // Only fragments that were missing glyphs at record time are affected by newly landed glyphs;
            // complete fragments reference existing texture handles.
            if (hadMissingGlyph && env.glyphContentEpoch != e.glyphContentEpoch) return false;
            return true;
        }
    };
    /// @brief 全局“某控件绘制缓存被标脏”版本号（只增不减，O(1) 读取）。
    /// 供静止帧早退判定使用：早退不遍历控件树，必须靠它发现 MarkDirty 类变化（悬停/按压等）。
    uint64_t PaintDirtyEpochNow();
    /// @brief 推进脏标记版本号（任何控件被标脏时调用）。
    void BumpPaintDirtyEpoch();

    /// @brief 全局“全量重绘”代次（只增不减，O(1) 读取）。
    /// 供全量失效使用：RequestRedraw/invalidateAllPaint 只推进代次，不再遍历整树 MarkDirty；
    /// 下一帧 PaintEnv 携带当代次，Reusable() 对比不一致即拒绝复用旧 fragment。
    uint64_t PaintAllEpochNow();
    /// @brief 推进全量重绘代次（全量失效入口调用，O(1)）。
    void BumpPaintAllEpoch();

    /// @brief The only channel for the render side to read and write the fragment cache (friend of `Widget`)
    /// Uses an Access struct instead of making members public: the fragment cache is a render implementation detail, the public header should only keep a `unique_ptr` forward pointer, so the delivery surface is not polluted.
    struct PaintCacheAccess {
        static PaintFragment* Get(const Widget& w);
        static PaintFragment& Ensure(Widget& w);
        static bool IsDirty(const Widget& w);
        static void MarkDirty(const Widget& w);
        static void ClearDirty(const Widget& w);
        static bool Timed(const Widget& w);
        static void SetTimed(const Widget& w, bool v);
    };

} // namespace Kit
