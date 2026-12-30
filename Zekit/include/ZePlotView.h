/// @file ZePlotView.h
/// @brief Plot view: draws a batch of triangle vertices plus text labels
/// Vertices are content-area local pixels;
/// Paint is const and reads data once per frame, so call SetVertices again to change the picture.

#pragma once
#include "ZeBoxWidget.h"
#include "ZePlotTypes.h"
#include "ZeTheme.h"   // the StyleSlot return type

#include <functional>
#include <vector>

namespace Kit {

    /// @brief One mouse event received on the canvas (coordinates already converted to content-area local)
    /// x/y are content-area local pixels with widget position, border and padding already subtracted;
    /// do not subtract again.
    /// Not clipped: during dragging x/y may be negative or exceed the content-area size; dragging relies on dx/dy.
    struct PlotMouseEvent {
        float x = 0.0f;      /// < Content-area local X (pixels, origin at content-area top-left)
        float y = 0.0f;      /// < Content-area local Y (pixels, Y axis downward)

        /// @brief Displacement (pixels) compared with the previous event of the same kind
        /// Move events use it for panning;
        /// it is always 0 in press events. The first move's displacement is computed relative to the press point.
        float dx = 0.0f;     /// < Horizontal displacement (right positive)
        float dy = 0.0f;     /// < Vertical displacement (down positive)

        int wheelDelta = 0;  /// < Wheel delta (plus or minus 120 per notch, positive = scroll forward / zoom-in direction)

        MouseButton       button = MouseButton::None;                  /// < Triggering button (None in move events)
        KeyboardModifiers modifiers = KeyboardModifiers::NoModifier;   /// < Modifier keys held at the same time
    };

    /// @brief Canvas mouse callback; reports facts only, click/drag splitting is up to the caller.
    /// Alias for std::function<void(const PlotMouseEvent&)>.
    using PlotMouseAction = std::function<void(const PlotMouseEvent&)>;

    /// @brief Canvas: displays a batch of triangle vertices and text labels computed externally
    /// Inherits BoxWidget, so background, border, rounded corners, padding, shadow, outline and opacity are available.
    /// Padding defaults to 0 because vertex coordinates are content-area coordinates;
    /// SetPadding moves the vertex origin with the content area.
    class PlotView : public BoxWidget {
    public:
        // Theme section patched by Kit::style<PlotView>;
        // declared by the widget so a type is never given a section it does not read.
        static BoxStyle& StyleSlot(Theme& t) { return t.plot; }
        /// @brief Constructs the canvas
        /// @note Default style uses the theme's plot section; default size 320 x 200 pixels, no content auto-sizing.
        /// Give the size explicitly via SetGeometry / SetSize, or place it in a layout and let flexGrow expand it.
        PlotView();

        // Data

        /// @brief Sets vertices (whole-batch replacement, not append)
        /// @param verts Every 3 consecutive vertices form one triangle; trailing vertices fewer than 3 are ignored
        /// Empty array draws nothing; background still shows.
        void SetVertices(std::vector<PlotVertex> verts);

        /// @brief Sets text labels (whole-batch replacement, not append)
        /// @param texts Segments of text + anchors; entries with empty text are skipped
        void SetTexts(std::vector<PlotText> texts);

        /// @brief Current vertex array (read-only; to change, call SetVertices with a new batch)
        const std::vector<PlotVertex>& vertices() const { return verts_; }

        /// @brief Current text labels (read-only)
        const std::vector<PlotText>& texts() const { return texts_; }

        /// @brief Clears vertices and text (keeps size and style; background still shows)
        /// @note Requests a repaint so the view immediately switches to its empty state.
        void Clear();

        /// @brief Sets the default text color for labels whose PlotText::color is left at its default black
        /// @param c Explicit color; overrides the automatic dark-theme text color and is never replaced by it
        void SetTextColor(const Color4f& c);

        /// @brief Disables interaction and clears drag bookkeeping while keeping the painted box identical to the enabled state
        void onSetEnabled(bool enabled) override;

        // Content-area size

        /// @brief Returns the content-area size in pixels, shared by vertex and mouse coordinates.
        /// @param[out] w Widget width minus left/right border and padding;
        /// @param[out] h Widget height minus top/bottom border and padding.
        /// Do not use width()/height() for coordinates;
        void contentSize(float& w, float& h) const;

        // Mouse interaction: forwards raw events only, does not interpret them.
        // Coordinates are already converted to content-area local. An empty callback lets the event bubble to the parent;
        // a set callback consumes it (returns true).
        // The canvas keeps no view state, so any interaction (pan, zoom, selection, crosshair) is built from these four outlets.

        /// @brief Sets the mouse-press callback
        /// @param handler Callback; pass empty (nullptr / {}) to clear
        /// @note dx/dy is always 0 in the event, and the displacement baseline is reset to the press point, so the first move after pressing has displacement equal to "how far from the press point".
        void SetOnMousePress(PlotMouseAction handler);

        /// @brief Sets the mouse-move callback
        /// @param handler Callback; pass empty to clear
        /// Move events are delivered and consumed only while a mouse button is held;
        /// hover moves without a press return false without mutating state or requesting a redraw.
        void SetOnMouseMove(PlotMouseAction handler);

        /// @brief Sets the mouse-release callback
        /// @param handler Callback; pass empty to clear
        /// Always arrives, even if released outside the canvas, so click-vs-drag can use press-to-release distance safely.
        void SetOnMouseRelease(PlotMouseAction handler);

        /// @brief Sets the mouse-wheel callback
        /// @param handler Callback; pass empty to clear
        /// @note wheelDelta is raw, one notch = ±120; sign is system-decided, zoom factor is caller-decided;
        /// x/y is the cursor position for cursor-anchored zoom.
        void SetOnMouseWheel(PlotMouseAction handler);

    protected:
        /// @brief Paints: vertices are translated to the content-area origin then appended;
        /// text landing points are converted by alignment
        void paintContent(FrameCollector& fc) const override;

        /// @brief Default style uses the theme's plot section (t.plot)
        const BoxStyle& themeBox(const Theme& t) const override;

        /// @brief Keeps the box colors identical to the enabled state while disabled (content fading is handled separately)
        WidgetState currentState() const override;

        // Event virtual functions: convert window coordinates to content-area local then forward to callbacks.
        // Return value = whether consumed (true means no further bubbling, and one frame request is triggered).
        bool OnMousePress(MouseEvent& e) override;
        bool OnMouseMove(MouseEvent& e) override;
        bool OnMouseRelease(MouseEvent& e) override;
        bool OnMouseWheel(MouseEvent& e) override;

    private:
        /// @brief Coordinates of the content-area top-left in the window client area (= widget position + left border + left padding)
        /// @note Uses the same basis as paintContent; the two must agree, so it is factored into one function.
        void contentOrigin(float& cx, float& cy) const;

        /// @brief Window client-area coordinates -> content-area local coordinates
        void toLocal(float winX, float winY, float& lx, float& ly) const;

        std::vector<PlotVertex> verts_;   /// < Triangle vertices to paint this frame
        std::vector<PlotText>   texts_;   /// < Text labels to paint this frame

        Color4f textColor_{ 0.0f, 0.0f, 0.0f, 1.0f };  /// < Explicit default text color (overrides dark-theme adaptation)
        bool    hasTextColor_ = false;                 /// < Whether SetTextColor was called

        // Mouse callbacks (std::function is movable, moved along with this class's implicit move constructor by AddWidget)
        PlotMouseAction onPress_;      /// < Press callback
        PlotMouseAction onMove_;       /// < Move callback
        PlotMouseAction onRelease_;    /// < Release callback
        PlotMouseAction onWheel_;      /// < Wheel callback

        // Displacement baseline: content-area local coordinates of the previous event (reset on press, used to compute dx/dy)
        float lastX_ = 0.0f;
        float lastY_ = 0.0f;
        bool  lastValid_ = false;      /// < false when no event has been received yet (dx/dy is 0 in that case)

        bool  held_ = false;           /// < Whether a mouse button is currently pressed on the canvas (decides whether move events are consumed)
    };

} // namespace Kit
