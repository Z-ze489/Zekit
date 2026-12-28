/// @file ZeTooltip.h
/// @brief Kit::Tooltip -- a tooltip bubble that shows on hover (pure overlay widget)
/// Non-blocking overlay: paints on top, never hit-tested, resets clip; mount to the window before Attach/ShowFor.

#pragma once
#include "ZeTextWidget.h"
#include "ZeTheme.h"   // the StyleSlot return type

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace Kit {

    class OverlayWindow;

    /// @brief Which side of the target the bubble shows on (parameter of `Tooltip::SetPlacement`)
    enum class Placement {
        Auto,     /// < Below preferred, flips above automatically if it does not fit (default; historical behavior)
        Top,      /// < Force above (clamped into the window if it does not fit, no flip)
        Bottom,   /// < Force below
        Left,     /// < Force left of the target (vertically centered)
        Right     /// < Force right of the target (vertically centered)
    };

    /// @brief Tooltip content (pure data: icon + title + body)
    /// Fields may be empty; icon is a file path only, not loaded here (decoding happens in the render layer).
    /// `\n` in the body breaks lines; no auto-wrap by width.
    struct TooltipContent {
        std::string title;   /// < Title (one bold line; may be empty)
        std::string text;    /// < Body (`\n` breaks lines; may be empty)
        std::string icon;    /// < Left icon path (may be empty)

        /// @brief All three items empty (empty content does not pop, `Show*` treats it as retract)
        bool empty() const { return title.empty() && text.empty() && icon.empty(); }

        /// @brief Field-by-field equality;
        /// used as the idempotency criterion for delayed requests, so identical target and content does not pop twice.
        bool operator==(const TooltipContent& o) const {
            return title == o.title && text == o.text && icon == o.icon;
        }
        bool operator!=(const TooltipContent& o) const { return !(*this == o); }
    };

    /// @brief Window-level hover filter: reports the mouse position to the Tooltip (implementation in ZeTooltip.cpp)
    /// Must be installed on the Window, not the target widget, to receive the pointer-left event.
    /// Definition must stay in the header: Tooltip holds it via std::unique_ptr, whose destructor needs the complete type.
    class TooltipHoverFilter : public EventFilter {
    public:
        std::string name_;   /// < objectName of the target Tooltip

        /// @brief Observe only, do not intercept (always returns false)
        bool onMouse(Window& win, MouseEvent& e) override;
    };

    /// @brief Tooltip bubble: can be popped manually, or bound to a widget to pop automatically on hover
    class Tooltip : public TextWidget {
    public:
        // Theme section patched by Kit::style<Tooltip>;
        // declared by the widget so a type is never given a section it does not read.
        static TooltipStyle& StyleSlot(Theme& t) { return t.tooltip; }
        /// @brief Arrow direction (the arrow always points from the bubble back to the target)
        enum class Arrow {
            None,   /// < No arrow (when positioning manually with `ShowAt` there is no "target")
            Up,     /// < Bubble below the target, arrow on the top edge of the bubble pointing up
            Down,   /// < Bubble flipped above the target, arrow on the bottom edge of the bubble pointing down
            Left,   /// < Bubble right of the target, arrow on the left edge of the bubble pointing left
            Right   /// < Bubble left of the target, arrow on the right edge of the bubble pointing right
        };

        Tooltip();

        // Show / hide (immediate)

        /// @brief Shows the bubble at window coordinates (x, y) ((x, y) = top-left corner of the bubble)
        /// @param text Text (`\n` breaks lines)
        void ShowAt(float x, float y, std::string text);

        /// @brief Shows a rich-content bubble at window coordinates ((x, y) = top-left corner of the bubble)
        void ShowAt(float x, float y, TooltipContent content);

        /// @brief Shows next to a widget (centered below by default; flips above if it does not fit below)
        /// @param target Reference widget (must be in the tree, otherwise falls back to the top-left corner)
        /// @param text Text (`\n` breaks lines); horizontally clamped into the window (4px margin), never off-screen.
        void ShowFor(Widget& target, std::string text);

        /// @brief Shows rich content (icon + title + body) next to a widget
        void ShowFor(Widget& target, TooltipContent content);

        /// @brief Retracts the bubble (idempotent no-op when already retracted)
        void Hide();

        /// @brief Whether it is currently shown
        bool isVisible() const { return visible_; }

        /// @brief Current bubble text (empty string when not shown; for rich content takes the body item)
        const std::string& currentText() const { return Text(); }

        /// @brief Current bubble content
        const TooltipContent& content() const { return content_; }

        // Delayed show: the single implementation of the hover rhythm.

        /// @brief Requests showing next to target after delayMs (idempotent for same target and content).
        /// @param delayMs Delay (<= 0 = immediate; defaults to showDelay()).
        /// Timing needs no caller timer: a frame wake is scheduled and advanced by the render phase;
        /// switching target cancels the previous request.
        void RequestShowFor(Widget& target, TooltipContent content, int delayMs = -1);

        /// @brief Requests showing at window coordinates after delayMs (no arrow, no flip).
        void RequestShowAt(float x, float y, TooltipContent content, int delayMs = -1);

        /// @brief Cancels a pending delayed request and retracts the shown bubble
        void Dismiss();

        /// @brief Whether a delayed request is waiting (not yet popped)
        bool isPending() const { return pendingShow_; }

        // Auto hover (window-level filter)

        /// @brief Binds a widget to a tooltip: shows automatically `showDelay` after mouse enter, hides on leave
        /// @param target Target widget (must be mounted)
        /// @note Attaching the same target again overwrites its content (does not stack).
        /// @note Requires the Tooltip to be mounted to the window, otherwise the filter cannot be installed (silently ineffective).
        void Attach(Widget& target, std::string text);

        /// @brief Binds a widget to a rich-content tooltip
        void Attach(Widget& target, TooltipContent content);

        /// @brief Unbinds a target
        void Detach(Widget& target);

        /// @brief Unbinds all targets (the filter is uninstalled as well)
        void DetachAll();

        // Appearance

        /// @brief Bubble shape (a "graphic container" drawn by the renderer, kinds see `TooltipShape`)
        /// The container body is transparent with no border; the renderer draws fill, stroke, arrow and bar from the Shape.
        /// Changing the shape does not change content layout;
        /// it follows the theme (`tooltip.shape`) or is overridden per instance.
        void SetShape(TooltipShape shape);
        /// @brief Current bubble shape
        TooltipShape shape() const { return shape_; }

        // Custom image bubble (TooltipShape::Custom): container draws nothing (no fill/border/shadow/arrow);
        // image and bubble rect are edge to edge.
        // Text is centered over the image; use SetPadding to control its distance from the image edge.
        // Size: SetBubbleSize > image natural size > content + padding;

        /// @brief Uses an image as the bubble: equivalent to SetBackgroundImage(path) + SetShape(Custom)
        /// @param path Image path (PNG / JPG / BMP / TGA / DDS..., supports alpha channel)
        /// @note Passing an empty string clears the image; the shape stays Custom, so also call SetShape.
        void SetBubbleImage(std::string path);

        /// @brief Fixed size of the custom bubble (pixels)
        /// @param w,h Width and height; `<= 0` = automatic (image natural size, then content + padding)
        /// @note Once set explicitly it no longer follows the image or content;
        /// image scaling is controlled by `SetBackgroundDrawMode`.
        void SetBubbleSize(float w, float h);

        /// @brief Position nudge for centered layout (pixels, positive X right / positive Y down; default 0,0)
        /// Moves only the text, not the bubble geometry;
        /// use for Circle/Star/Info/Cloud/Ribbon/Custom shapes whose visible area is off-center.
        /// Do not use SetPadding for this: padding changes bubble size and breaks edge-to-edge custom images.
        void SetContentOffset(float dx, float dy);

        // Background image: inherited from BoxWidget (SetBackgroundImage/ClearBackgroundImage/backgroundImagePath/
        // SetBackgroundDrawMode/SetBackgroundAlign/SetBackgroundTint); fields live in BoxStyle and ApplyTheme preserves them.
        // Geometry follows the shape, see the table at the top of the file.

        /// @brief Bubble fill color
        void SetBackground(const Color4f& c);
        /// @brief Bubble border (line width <= 0 = no border)
        void SetBorder(float width, const Color4f& c);
        /// @brief Bubble text (body) color
        void SetTextColor(const Color4f& c);
        /// @brief Bubble text (body) font size (pixels)
        void SetFontSize(unsigned int pixelSize);
        /// @brief Title color (defaults to theme `tooltip.title`, brightened from the body color when not configured)
        void SetTitleColor(const Color4f& c);
        /// @brief Title font size (pixels); 0 = body font size +2
        void SetTitleFontSize(unsigned int pixelSize);
        /// @brief Icon side length (pixels, default 18; 0 = do not draw the icon)
        void SetIconSize(float size);
        /// @brief Corner radius (pixels)
        void SetRadius(float radius);
        /// @brief Padding on all four sides (pixels)
        void SetPadding(float all);
        /// @brief Gap to the reference widget (used by `ShowFor`; default 6)
        void SetOffset(float offset);
        /// @brief Minimum margin between the bubble and the window edge (default 4)
        void SetWindowMargin(float margin);

        /// @brief Hover delay (milliseconds, default 400; `<= 0` = immediate)
        void SetShowDelay(int ms);
        int  showDelay() const { return delayMs_; }
        /// @brief Fade-in duration in milliseconds, default 120; `<= 0` disables fade-in.
        void SetFadeDuration(int ms);
        int  fadeDuration() const { return fadeMs_; }

        /// @brief Whether to draw the arrow pointing at the target (default: drawn)
        void SetArrowEnabled(bool on);
        bool arrowEnabled() const { return arrow_; }
        /// @brief Arrow length / half base width (pixels, default 6)
        void SetArrowSize(float size);

        /// @brief Which side of the target the bubble shows on (default Auto = below, flips above if it does not fit)
        /// Top/Bottom center horizontally and clamp horizontally;
        /// Left/Right center vertically and clamp vertically, arrow pointing sideways.
        /// Forced placements never flip; if they do not fit they are clamped to the window edge.
        void SetPlacement(Placement p);
        /// @brief Current placement strategy
        Placement placement() const { return placement_; }

        // @brief Returns the user's explicit SetSize if any, otherwise 0 (see the file header)
        float hintWidth() const override;
        /// @brief Same as hintWidth
        float hintHeight() const override;

        // @brief Waiting on the delay, or fade-in not finished -> needs another frame
        bool wantsAnimationFrame() const override;
        /// @brief Returns true while shown (or about to show); Window defers it to the top-level overlay phase paint.
        bool paintsOnTop() const override;
        /// @brief Always returns false: the bubble does not participate in hit testing (mouse events pass through to the widget below)
        bool HitTest(float x, float y) const override;

    protected:
        /// @brief Default box style takes the tooltip section of the theme
        const BoxStyle& themeBox(const Theme& t) const override;
        /// @brief Default text style takes the tooltip section of the theme
        const TextStyle& themeText(const Theme& t) const override;

        /// @brief Theme injection: shape / glass opacity / arrow outline / card vertical bar color follow along
        /// @note If the user explicitly called `SetShape`, the theme no longer overrides it (same convention as titleColor).
        void ApplyTheme(const Theme& t) override;

        /// @brief Takes over the base class paint template entirely: draws nothing when retracted (same as MenuModal)
        void Paint(FrameCollector& fc) const override;
        /// @brief Paints the bubble (shadow + arrow + border + fill + icon + title + multi-line body)
        void paintContent(FrameCollector& fc) const override;

        // Native carrier (desktop Popup capability platforms; always empty on fallback platforms)

        /// @brief Whether the bubble is currently carried by a native carrier
        bool nativePopup() const;

        /// @brief Paints the bubble into the given collector
        /// @param localPopup true = relative to the carrier window origin (carrier rect includes the arrow overhang, see showNativePopup);
        /// false = host window coordinates
        /// @param drawArrow Whether to draw the arrow pointing at the target
        void paintPopupInto(FrameCollector& fc, bool localPopup, bool drawArrow) const;

        /// @brief Shows the native carrier (bubble moved into Popup + click-through; silently skipped on fallback platforms)
        void showNativePopup();

        /// @brief Retracts the native carrier
        void hideNativePopup();

    private:
        friend class TooltipHoverFilter;

        /// @brief Bubble geometry shared by paint and hit-testing so both use the same rect.
        struct BubbleGeom {
            float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;   /// < Bubble body (excluding the arrow)
            float arrowX = 0.0f;                            /// < Arrow tip X (the tip touches the target)
            float arrowY = 0.0f;                            /// < Arrow tip Y
            Arrow arrow = Arrow::None;                      /// < Arrow direction
            bool  valid = false;
        };

        /// @brief Computes the bubble geometry (pure query, does not write state)
        BubbleGeom computeBubble() const;

        /// @brief Natural content size (width / height, excluding padding and border)
        void measureContent(float& w, float& h) const;

        /// @brief Window origin of the native carrier (window rect = bubble + arrow overhang, see showNativePopup)
        /// @note paintPopupInto paints the bubble with this as the local origin; always (0,0) on the fallback path.
        mutable float popupOriginX_ = 0.0f;
        mutable float popupOriginY_ = 0.0f;

        /// @brief Body / title line height (asks the font if there is a window, otherwise estimates from the font size)
        float lineHeightFor(const FontDesc& font) const;

        /// @brief Title font (body font size +2, bold)
        FontDesc titleFont() const;

        /// @brief Whether the current shape has an arrow / tail pointing at the target (Balloon long tail / Rounded small arrow /
        /// Info round tail; Pill / Square / Card / Glass / Circle / Star none)
        /// @note Both positioning and painting query this;
        /// shapes without an arrow leave only `offset_` between them and the target.
        bool shapeHasArrow() const;

        /// @brief Whether the current shape's container is non-rectangular (Circle / Star / Info);
        /// text in these shapes is centered horizontally and vertically instead of left to right.
        bool centerContent() const;

        /// @brief Arrow length of the current shape (the Balloon tail is one step longer than the small arrow)
        /// Positioning (gap to the target) and painting (triangle height) must use the same value, or the tail pokes into the target or floats.
        float arrowLength() const;

        /// @brief Bubble corner radius (derived from the shape; Square=0, Pill/Circle/Info=half height, others take the theme)
        float bubbleRadius(float themeRadius) const;

        /// @brief Derives the bubble size from the natural content size (shape-dependent: circle / star / info icon are square)
        void sizeBubble(float contentW, float contentH);

        /// @brief Positions next to a widget: computes the bubble top-left corner + arrow tip / orientation
        /// @param target Widget to anchor against; must be laid out before calling.
        void anchorForTarget(const Widget& target, float bw, float bh,
                             float& ax, float& ay, Arrow& arrow) const;

        /// @brief Commits the show (widget-relative version): the single "show immediately" exit
        void applyShowFor(Widget& target, TooltipContent content);

        /// @brief Advances during the render phase: pops when the delay expires, advances the fade-in one step, continues frames as needed
        /// @note `const`: called by `Paint` / `wantsAnimationFrame`; the shown state is marked mutable
        void stepTimers() const;

        /// @brief Binding record for one target
        struct AttachEntry {
            Widget*         target = nullptr;
            TooltipContent  content;
        };

        /// @brief Called back by the filter when the mouse position changes (only arrives when Attach has bindings)
        void NotifyHover(float px, float py);
        /// @brief Installs / uninstalls the window-level filter as needed
        void syncHoverFilter();
        /// @brief Requests a repaint (silently skipped when there is no window)
        void requestRepaint();
        /// @brief Current time (steady_clock milliseconds; same time source as Toast / ProgressBar)
        static long long nowMs();

        // ---- Content ----
        TooltipContent content_;

        // ---- Shown state (mutable: delay expiry / fade-in advance happen in the render phase) ----
        mutable bool      visible_ = false;
        mutable float     anchorX_ = 0.0f;   /// < Top-left corner of the bubble body (window coordinates)
        mutable float     anchorY_ = 0.0f;
        mutable float     bw_ = 0.0f;        /// < Bubble body width (measured once when committed, shared by paint and positioning)
        mutable float     bh_ = 0.0f;        /// < Bubble body height
        mutable Arrow     arrowDir_ = Arrow::None;
        mutable float     arrowTipX_ = 0.0f; /// < Arrow tip (the end touching the target)
        mutable float     arrowTipY_ = 0.0f;
        mutable float     fade_ = 1.0f;      /// < Current opacity (0~1)
        mutable long long shownAtMs_ = 0;    /// < Start time of this show (for fade-in)
        mutable Widget*   shownTarget_ = nullptr; /// < Widget the current bubble is attached to (idempotency criterion)

        // ---- Delayed request (mutable: expiry is decided in the render phase) ----
        mutable bool           pendingShow_ = false;
        mutable Widget*        pendingTarget_ = nullptr;
        mutable TooltipContent pendingContent_;
        mutable float          pendingX_ = 0.0f;
        mutable float          pendingY_ = 0.0f;
        mutable bool           pendingHasAnchor_ = false;
        mutable long long      pendingSinceMs_ = 0;
        mutable int            pendingDelayMs_ = 0;

        // ---- Layout parameters ----
        float   offset_ = 6.0f;       /// < Gap to the reference widget (used by ShowFor)
        float   winMargin_ = 4.0f;    /// < Minimum margin between the bubble and the window edge
        float   iconSize_ = 18.0f;    /// < Icon side length (0 = do not draw)
        float   iconGap_ = 8.0f;      /// < Gap between icon and text
        int     delayMs_ = 400;       /// < Hover delay
        int     fadeMs_ = 120;        /// < Fade-in duration
        bool    arrow_ = true;        /// < Whether to draw the arrow
        float   arrowSize_ = 6.0f;    /// < Arrow length / half base width
        unsigned titlePixelSize_ = 0; /// < Title font size override (0 = body +2)
        Placement placement_ = Placement::Auto;  /// < Which side of the target to show on

        // Bubble shape: theme tooltip.shape supplies the default; SetShape is a per-instance override.
        TooltipShape shape_ = TooltipShape::Rounded;
        bool    shapeSet_ = false;    /// < The user explicitly called SetShape -> the theme no longer overrides
        float   glassAlpha_ = 0.78f;  /// < Fill opacity of the Glass shape (given by the theme)
        Color4f arrowBorder_{ 0.0f, 0.0f, 0.0f, 0.0f };  /// < Arrow outline color (given by the theme)
        Color4f accent_{ 0.0f, 0.0f, 0.0f, 0.0f };       /// < Card left vertical bar color (given by the theme)

        // ---- Custom image bubble (Custom) ----
        float customW_ = 0.0f;   /// < Width set explicitly by SetBubbleSize (0 = automatic)
        float customH_ = 0.0f;   /// < Height (0 = automatic)
        /// Position nudge for centered content (see SetContentOffset)
        float   contentDX_ = 0.0f;
        float   contentDY_ = 0.0f;
        /// Image natural size, known only during the paint phase (decoding happens in the render layer). 0 = not known yet.
        mutable float customImgW_ = 0.0f;
        mutable float customImgH_ = 0.0f;
        /// During paint, if the size computed from the image differs from the current bubble, set the flag.
        /// The next `stepTimers()` (in the host frame, not in the carrier paint) re-lays out once.
        mutable bool  customResize_ = false;

        /// @brief Title / icon color override (transparent = derived from the theme / body color)
        Color4f titleColor_{ 0.0f, 0.0f, 0.0f, 0.0f };
        bool    titleColorSet_ = false;

        // ---- Hover bindings ----
        std::vector<AttachEntry> attach_;
        Widget* hoverTarget_ = nullptr;   /// < Target the pointer is currently on (nullptr if none)

        /// @brief Window-level filter (created lazily; empty = not installed)
        std::unique_ptr<TooltipHoverFilter> hoverFilter_;
        FilterId installedId_ = 0;        /// < Handle installed on the window (0 = not installed)

        // shared_ptr keeps Tooltip's implicit move/destructor inline;
        // unique_ptr would emit a strong symbol colliding with the old COMDAT in Zekit.cpp.obj.
        std::shared_ptr<OverlayWindow> overlay_; /// < Native carrier (non-empty only on desktop Popup capability platforms)
    };

} // namespace Kit
