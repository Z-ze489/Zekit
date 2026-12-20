/// @file ZeDragDrop.h
/// @brief Widget-to-widget drag and drop protocol (payload, context, source/target interfaces).
///
/// @details
/// The protocol is driven by Kit::Window inside a single window: at most one drag is active at a
/// time, Esc cancels it, and cross-window / cross-process drags are NOT supported. External file
/// drops (from the operating system) remain the separate FileDropZone / Window::SetOnFileDrop path.
///
/// A widget becomes a drag source with SetDragEnabled(true) and a payload (either a fixed
/// DragPayload, a builder function, or an OnDragBegin callback). A widget becomes a drop target by
/// calling SetDropTypes(...); during a drag the window walks the hit chain from the innermost widget
/// upward and calls OnDragEnter / OnDragOver / OnDragLeave / OnDrop on the first matching enabled
/// target. An empty drop-type list accepts every payload type.
///
/// Visuals provided by the library:
///  - a semi-transparent preview following the pointer (+8 px offset), by default a snapshot of the
///    source widget (or a custom painter via SetDragPreview);
///  - a default drop indicator (Highlight box / insertion Line) that the target may reposition or
///    replace with SetDropIndicatorPainter;
///  - a cursor derived from DropEffect (Move -> grabbing, Copy -> grab, Link -> pointer, None -> not allowed).

#pragma once

#include <any>
#include <functional>
#include <string>
#include <vector>

#include "color4f.h"
#include "FontDesc.h"
#include "ZeCursorKind.h"
#include "ZeInputEvents.h"

namespace Kit {

    class Widget;

    /// @brief Payload carried by one widget drag.
    struct DragPayload {
        std::string type;                    /// < Payload type: "text", "files", "item", or an application-defined string
        std::string text;                    /// < Optional plain-text representation
        std::vector<std::string> files;      /// < Optional file path list
        std::any user;                       /// < Optional application-defined data (C++17 std::any)
        std::vector<int> itemIndices;        /// < Item indices (ListView/TreeView reorder payloads)

        /// @brief Whether every field is empty (the window treats an empty payload as "do not start a drag")
        bool empty() const {
            return type.empty() && text.empty() && files.empty() && !user.has_value() && itemIndices.empty();
        }
    };

    /// @brief Effect the drop would have at the current pointer position.
    enum class DropEffect {
        None,   /// < Drop rejected / not allowed
        Copy,   /// < Copy onto the target
        Move,   /// < Move into the target
        Link    /// < Create a link / reference on the target
    };

    /// @brief Cursor corresponding to a DropEffect (Move = grabbing, Copy = grab, Link = pointer, None = not allowed).
    inline Cursor CursorForDropEffect(DropEffect effect) {
        switch (effect) {
        case DropEffect::Move: return Cursor::Grabbing;
        case DropEffect::Copy: return Cursor::Grab;
        case DropEffect::Link: return Cursor::Pointer;
        default:               return Cursor::NotAllowed;
        }
    }

    /// @brief State of the single active widget drag, passed to source/target/drop callbacks.
    /// @note Fields are owned by the window; callbacks may modify effect / accepted for the current step.
    class DragContext {
    public:
        Widget* source = nullptr;                  /// < Widget that started the drag (nullptr when none)
        Widget* target = nullptr;                  /// < Current drop target widget (nullptr when over nothing)
        DragPayload payload;                       /// < Payload snapshot taken when the drag began
        float x = 0.0f;                            /// < Current pointer X in window client coordinates
        float y = 0.0f;                            /// < Current pointer Y in window client coordinates
        float startX = 0.0f;                       /// < Pointer X where the drag gesture started
        float startY = 0.0f;                       /// < Pointer Y where the drag gesture started
        DropEffect effect = DropEffect::None;      /// < Effect for the current position (None = rejected)
        bool accepted = false;                     /// < Whether the current target accepts the drop here
        bool cancelled = false;                    /// < True while delivering a cancellation (Esc / lifecycle abort)
        KeyboardModifiers modifiers = KeyboardModifiers::NoModifier; /// < Modifier keys held at the last pointer event

        /// @brief Marks the current target position accepted
        void accept() { accepted = true; }
        /// @brief Marks the current target position rejected (clears effect)
        void reject() { accepted = false; effect = DropEffect::None; }
    };

    /// @brief Drop indicator description (position/shape are in window client coordinates).
    /// @note For Line: rect is the exact line rectangle (horizontal: w = length, h can be 0 and
    ///       thickness is used; vertical: h = length, w can be 0). For Highlight: rect (or the
    ///       target widget bounds when hasRect == false) is outlined with thickness.
    enum class DropIndicatorStyle {
        None,       /// < Do not paint an indicator
        Line,       /// < Insertion line (list/tree reorder)
        Highlight   /// < Highlight box around the drop area
    };

    struct DropIndicator {
        DropIndicatorStyle style = DropIndicatorStyle::Highlight; /// < Indicator shape (default: highlight box)
        bool  hasRect = false;                    /// < True = use x/y/w/h; false = use the target widget bounds
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f; /// < Client-coordinate rect
        float thickness = 2.0f;                   /// < Line / border thickness in pixels
        bool  vertical = false;                   /// < Line orientation (false = horizontal)
        Color4f color = Color4f(0.15f, 0.39f, 0.92f, 0.85f); /// < Indicator color

        static DropIndicator NoneIndicator() {
            DropIndicator d;
            d.style = DropIndicatorStyle::None;
            return d;
        }
        static DropIndicator HighlightRect(float x, float y, float w, float h,
            const Color4f& color = Color4f(0.15f, 0.39f, 0.92f, 0.85f), float thickness = 2.0f) {
            DropIndicator d;
            d.style = DropIndicatorStyle::Highlight;
            d.hasRect = true;
            d.x = x; d.y = y; d.w = w; d.h = h;
            d.color = color;
            d.thickness = thickness;
            return d;
        }
        static DropIndicator LineRect(float x, float y, float w, float h,
            const Color4f& color = Color4f(0.15f, 0.39f, 0.92f, 0.95f), float thickness = 2.0f,
            bool vertical = false) {
            DropIndicator d;
            d.style = DropIndicatorStyle::Line;
            d.hasRect = true;
            d.x = x; d.y = y; d.w = w; d.h = h;
            d.thickness = thickness;
            d.vertical = vertical;
            d.color = color;
            return d;
        }
    };

    /// @brief Minimal drawing surface handed to custom preview / indicator painters.
    /// @details Coordinates are local to the preview (top-left = 0,0); the library adds the pointer
    ///          offset and the semi-transparent overlay multiplier. For indicator painters the origin
    ///          is the window client origin (draw in client coordinates).
    class DragPreviewCanvas {
    public:
        /// @brief Filled rounded rectangle at local (x, y)
        void AddRect(float x, float y, float w, float h, const Color4f& color, float radius = 0.0f);
        /// @brief Text run at local (x, y) (top-left of the text box)
        void AddText(const std::string& utf8, float x, float y, const Color4f& color, const FontDesc& font);
        /// @brief Text run using the default preview font (14 px normal)
        void AddText(const std::string& utf8, float x, float y, const Color4f& color);
        /// @brief Preview surface width hint (source widget width by default)
        float width() const { return w_; }
        /// @brief Preview surface height hint (source widget height by default)
        float height() const { return h_; }
        /// @brief Overrides the reported width/height hints (custom painters may call this)
        void SetSize(float w, float h) { w_ = w; h_ = h; }

    private:
        friend struct DragPreviewCanvasBridge;
        void* fc_ = nullptr;    /// < Internal FrameCollector* (opaque here so this header stays public-only)
        float ox_ = 0.0f, oy_ = 0.0f;
        float w_ = 0.0f, h_ = 0.0f;
    };

    /// @brief Custom drag preview painter: draw into canvas for the active context
    using DragPreviewPainter = std::function<void(DragPreviewCanvas& canvas, const DragContext& ctx)>;

    /// @brief Custom drop indicator painter: draw into canvas for the active context
    using DropIndicatorPainter = std::function<void(DragPreviewCanvas& canvas, const DragContext& ctx)>;

    /// @brief Drag source interface (implemented by Kit::Widget; all widgets can be sources when enabled).
    class DragSource {
    public:
        virtual ~DragSource() = default;

        /// @brief Enables / disables this widget as a drag source
        virtual void SetDragEnabled(bool on) = 0;
        /// @brief Whether this widget is currently a drag source
        virtual bool isDragEnabled() const = 0;

        /// @brief Fixed payload returned when a drag starts (clears any builder / OnDragBegin)
        virtual void SetDragPayload(DragPayload payload) = 0;
        /// @brief Payload builder called when a drag starts (clears fixed payload / OnDragBegin)
        virtual void SetDragPayload(std::function<DragPayload()> builder) = 0;
        /// @brief OnDragBegin callback (context-aware) called when a drag starts
        virtual void SetOnDragBegin(std::function<DragPayload(DragContext&)> cb) = 0;
        /// @brief OnDragBegin callback (no-argument form)
        virtual void SetOnDragBegin(std::function<DragPayload()> cb) = 0;

        /// @brief Custom preview painter; empty = default snapshot of the source widget
        virtual void SetDragPreview(DragPreviewPainter painter) = 0;
        /// @brief Uses a snapshot of `widget` as the drag preview instead of this widget
        virtual void SetDragPreviewFromWidget(const Widget& widget) = 0;
        /// @brief Restores the default preview (snapshot of the source widget)
        virtual void ClearDragPreview() = 0;
        /// @brief Whether a custom preview painter or preview widget is configured
        virtual bool hasDragPreview() const = 0;

        /// @brief Pointer travel (pixels) before a press turns into a drag (default 4)
        virtual void SetDragThreshold(float pixels) = 0;
        /// @brief Current drag gesture threshold in pixels
        virtual float dragThreshold() const = 0;
    };

    /// @brief Drop target interface (implemented by Kit::Widget; all widgets can be targets).
    class DropTarget {
    public:
        virtual ~DropTarget() = default;

        /// @brief Declares the accepted payload types (empty list = accept all types) and enables targeting
        virtual void SetDropTypes(std::vector<std::string> types) = 0;
        /// @brief Currently accepted payload types (empty = accept all)
        virtual const std::vector<std::string>& dropTypes() const = 0;

        /// @brief Default effect offered when a drag hovers this target (default Move)
        virtual void SetDropEffect(DropEffect effect) = 0;
        /// @brief Current default drop effect
        virtual DropEffect dropEffect() const = 0;

        /// @brief Sets the drop indicator shown while this target is active
        virtual void SetDropIndicator(const DropIndicator& indicator) = 0;
        /// @brief Convenience: switches only the indicator style
        virtual void SetDropIndicator(DropIndicatorStyle style) = 0;
        /// @brief Current drop indicator
        virtual const DropIndicator& dropIndicator() const = 0;
        /// @brief Replaces the default indicator painting with a custom painter (empty = default)
        virtual void SetDropIndicatorPainter(DropIndicatorPainter painter) = 0;

        /// @brief Whether this target accepts payloads of `type`
        virtual bool acceptsDropType(const std::string& type) const = 0;

        /// @brief Drag entered this target; return true (or set ctx.accepted) to accept
        virtual bool OnDragEnter(DragContext& ctx) = 0;
        /// @brief Drag moved over this target; return true to keep accepting at the new position
        virtual bool OnDragOver(DragContext& ctx) = 0;
        /// @brief Drag left this target (or was cancelled)
        virtual void OnDragLeave(DragContext& ctx) = 0;
        /// @brief Drop released on this target; return true when handled
        virtual bool OnDrop(DragContext& ctx) = 0;
    };

} // namespace Kit
