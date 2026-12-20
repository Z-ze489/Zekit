/// @file ZeDrawer.h
/// @brief Drawer: a floating panel that slides out from one edge, optionally with a scrim.
/// Open()/Close() fire SetOnOpened/SetOnClosed but not SetOnRequestClose; call fc.ResetClip() before painting.

#pragma once
#include "ZePanel.h"
#include "ZeSelfAction.h"
#include "ZeTheme.h"

#include <cstddef>
#include <memory>
#include <string>

namespace Kit {

    class OverlayWindow;   /// < native panel carrier (shared per layer, see ZeOverlayWindow.h)

    /// @brief Which edge the drawer appears from
    enum class DrawerSide {
        Left,    /// < left
        Right,   /// < right
        Top,     /// < top
        Bottom   /// < bottom
    };

    /// @brief Drawer (floating panel)
    /// Theme section `drawer` (`SurfaceStyle`): background / border / title text / inner divider.
    /// Scrim color comes from theme `subwindow.scrimColor` (same scrim layer as modal dialogs, defined once library-wide).
    class Drawer : public Panel {
    public:
        Drawer();

        /// @brief Destructor (defined in .cpp -- `unique_ptr<OverlayWindow>` needs the complete type)
        ~Drawer() override;

        /// @brief Move constructor; the explicit destructor suppresses the implicit move, so it is restored here.
        Drawer(Drawer&&) noexcept;

        // Open / close

        /// @brief Opens (programmatic path; fires `SetOnOpened`)
        /// @note After opening, pair with `RequestRedraw` -- this function already does it internally.
        void Open();

        /// @brief Closes (programmatic path; fires `SetOnClosed`)
        void Close();

        /// @brief Toggles
        void Toggle() { if (isOpen()) Close(); else Open(); }

        /// @brief Whether currently open
        bool isOpen() const { return open_; }

        // Position and size

        /// @brief Which edge it appears from (default `Right`)
        void SetSide(DrawerSide side);
        /// @brief Current edge
        DrawerSide side() const { return side_; }

        /// @brief Panel thickness (left/right: width; top/bottom: height); the other axis is always the whole window
        /// @param size pixels; <= 0 falls back to theme `ctrlHL * 8`
        void SetPanelSize(float size);
        /// @brief Current panel thickness
        float panelSize() const { return panelSize_; }

        // Appearance / parts

        /// @brief Title (empty string = no title bar painted)
        void SetTitle(std::string title);
        /// @brief Current title
        const std::string& title() const { return title_; }

        /// @brief Title bar height (pixels; 0 = follow theme `ctrlHL`)
        void SetTitleHeight(float h);
        /// @brief Current title bar height
        float titleHeight() const { return titleHeight_; }

        /// @brief Whether to show the top-right close button (default true)
        void SetClosable(bool closable);
        /// @brief Whether the close button is shown
        bool isClosable() const { return closable_; }

        /// @brief Whether to show the scrim (default true)
        void SetScrimVisible(bool visible);
        /// @brief Whether the scrim is shown
        bool isScrimVisible() const { return scrimVisible_; }

        /// @brief Overrides the scrim color (default from theme `subwindow.scrimColor`)
        void SetScrimColor(const Color4f& c);
        /// @brief Current scrim color
        const Color4f& scrimColor() const { return scrimColor_; }

        /// @brief Whether **Esc** closes it (default true)
        void SetCloseOnEscape(bool on) {
            if (rejectIfMovedFrom(__func__)) return;
                closeOnEscape_ = on;  RequestWindowRedraw();}        /// @brief Whether clicking the scrim closes it (default true)
        void SetCloseOnScrimClick(bool on) {
            if (rejectIfMovedFrom(__func__)) return;
                closeOnScrimClick_ = on;  RequestWindowRedraw();}
        // Content area

        /// @brief Content area container;
        /// add widgets into it, the height taken by the title / close button is already reserved by the layout.
        /// @return content area `Panel*` (stable; its address does not change when this widget moves)
        Panel* bodyPanel() { return body_; }
        /// @brief Content area container (read-only)
        const Panel* bodyPanel() const { return body_; }

        // Callbacks

        /// @brief After opening (with sender)
        void SetOnOpened(SelfAction cb) {
            if (rejectIfMovedFrom(__func__)) return;
                onOpened_ = std::move(cb); }        /// @brief After closing (with sender)
        void SetOnClosed(SelfAction cb) {
            if (rejectIfMovedFrom(__func__)) return;
                onClosed_ = std::move(cb); }
        /// @brief User requests close (close button / `Esc` / click the scrim) -- query hook
        /// @note When unset, all three paths call `Close()` directly;
        /// once set, the library no longer closes for you, so call `Close()` in the callback.
        /// All three paths share this single exit, so behavior is always consistent.
        void SetOnRequestClose(SelfAction cb) {
            if (rejectIfMovedFrom(__func__)) return;
                onRequestClose_ = std::move(cb); }
        // Floating-layer protocol

        /// @brief Injects fallback values from theme section `drawer` (title bar height / panel thickness / scrim color)
        /// Skeleton colors are not cached; they are read from `fc.GetTheme()` at paint time.
        void ApplyTheme(const Theme& t) override;

        /// @brief Returns true when open; `Window` then paints it in the second pass, covering all ordinary widgets.
        bool paintsOnTop() const override { return open_; }

        /// @brief When open, counts both the scrim and the panel as hittable;
        /// otherwise clicks on the scrim hit the widget underneath.
        bool HitTest(float x, float y) const override;

        /// @brief Does not clip children; the floating layer must paint outside the parent container's clip region.
        bool clipChildrenRect(float& x, float& y, float& w, float& h) const override;

        // Paint / events
        // @brief Manual arrangement: places the content area container into the panel rect;
        // this is the only step that positions it.
        // Must run before painting;
        void DoLayout() override;

        /// @brief Scrim -> panel skeleton -> title bar + close button (content is painted recursively by the window)
        void Paint(FrameCollector& fc) const override;
        bool fadesWhenDisabled() const override { return true; }

        /// @brief Records a press when on the close button; consumes when inside the panel (no pass-through)
        bool OnMousePress(MouseEvent& e) override;
        /// @brief Release: requests close only when on the same close button (dragging away = cancel)
        bool OnMouseRelease(MouseEvent& e) override;
        /// @brief Maintains close button hover
        bool OnMouseMove(MouseEvent& e) override;
        /// @brief Clears hover on leave
        void OnMouseLeave() override;
        /// @brief `Esc` = request close
        bool OnKeyPress(KeyEvent& e) override;

        /// @brief While open, prevents focus from moving outside the drawer (floating-layer semantics)
        bool isFocusTarget() const override { return open_; }

    private:
        /// @brief Keeps the content area clear of the title bar;
        /// writes the title bar height as the content area container's top padding.
        void syncBodyPadding();

        /// @brief Panel rect (client-area absolute coordinates) -- shared by paint and hit
        void panelRect(float& px, float& py, float& pw, float& ph) const;

        // Native panel carrier (OverlayWindow path; always empty on fallback platforms).
        // On open, body_ is detached and taken over by the carrier;
        // on close it is moved back so the developer's pointer stays valid.
        // Scrim is not carried: it is still painted in the host's second pass.

        /// @brief Whether the panel is currently hosted by the native carrier
        bool nativePopup() const;
        /// @brief Syncs the carrier to the panel rect;
        /// unloads and hides when closed, repaints only when geometry is unchanged.
        void syncOverlay() const;
        /// @brief Moves `body_` into / out of the carrier (idempotent)
        void mountBody() const;
        void unmountBody() const;
        /// @brief Panel skeleton (shadow / background / border / title / close button)
        /// @param local true = origin at the panel's top-left corner (used inside the carrier)
        void paintChrome(FrameCollector& fc, bool local) const;

        /// @brief Mouse inside the carrier;
        /// coordinates are already in host space, matching the geometry used when painted in the host.
        bool onPopupPress(MouseEvent& e);
        bool onPopupRelease(MouseEvent& e);
        bool onPopupMove(MouseEvent& e);
        void onPopupLeave();
        /// @brief Close button rect (shared by paint and hit); returns false when not closable
        bool closeButtonRect(float& bx, float& by, float& bw, float& bh) const;

        /// @brief User-path close exit (close button / Esc / scrim): ask first, then close
        void requestCloseByUser();

        /// @brief Requests a repaint (silently skipped when there is no window)
        void requestRepaint();

        // ---- State ----
        bool        open_ = false;
        DrawerSide  side_ = DrawerSide::Right;
        float       panelSize_ = 0.0f;        /// < 0 = follow theme fallback

        std::string title_;
        float       titleHeight_ = 0.0f;      /// < 0 = follow theme
        bool        closable_ = true;
        bool        scrimVisible_ = true;
        Color4f     scrimColor_{ 0.0f, 0.0f, 0.0f, 0.0f };   /// < alpha 0 = follow theme
        bool        closeOnEscape_ = true;
        bool        closeOnScrimClick_ = true;

        bool        hoverClose_ = false;
        bool        pressedClose_ = false;

        // Panel shadow, set by ApplyTheme; the floating layer relies on it to convey "above the content".
        Color4f     shadowColor_{ 0.0f, 0.0f, 0.0f, 0.20f };
        float       shadowOffset_ = 4.0f;   /// < offset toward the content side (the edge side should have no shadow)
        float       shadowSpread_ = 2.0f;

        Panel*      body_ = nullptr;          /// < content area container (borrowed; heap object address is stable)

        /// @brief Native panel carrier (non-null only on desktop platforms with Popup capability; shared per layer)
        /// @note `mutable`: sync happens in `Paint` (const)
        mutable std::unique_ptr<OverlayWindow> overlay_;
        /// @brief Whether `body_` is currently taken over by the carrier (yes -> this widget no longer writes geometry for it)
        mutable bool bodyMounted_ = false;
        /// @brief Last panel geometry pushed to the carrier (debounce)
        mutable float overlayX_ = 0.0f, overlayY_ = 0.0f;
        mutable float overlayW_ = 0.0f, overlayH_ = 0.0f;

        // ---- Callbacks ----
        SelfAction onOpened_;
        SelfAction onClosed_;
        SelfAction onRequestClose_;
    };

} // namespace Kit
