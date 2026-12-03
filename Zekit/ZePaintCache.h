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
            if (env.glyphDropEpoch != e.glyphDropEpoch) return false;
            // Only fragments that were missing glyphs at record time are affected by newly landed glyphs;
            // complete fragments reference existing texture handles.
            if (hadMissingGlyph && env.glyphContentEpoch != e.glyphContentEpoch) return false;
            return true;
        }
    };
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
