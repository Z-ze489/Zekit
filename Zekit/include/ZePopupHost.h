/// @file ZePopupHost.h
/// @brief Base class for widgets with a native popup carrier (combo box / time / date / color).
/// Carrier is shared per layer, so opening one popup may require collapsing another via SetOnTakenOver.

#pragma once

#include "ZeTextWidget.h"

#include <memory>

namespace Kit {
    class OverlayWindow;      /// < Native popup carrier (the complete type is only needed in the .cpp)
    class FrameCollector;     /// < Display list collector

    /// @brief Common base class for popup widgets: handles the carrier lifecycle, not what the popup looks like
    /// Carrier is created on first real popup and must be on screen before Show; collapse only calls Hide;
    /// destroyed with the widget.
    /// If OverlayWindow::SupportsNative() is false, returns silently and the derived class uses the paintsOnTop() self-paint path.
    class PopupHostWidget : public TextWidget {
    public:
        ~PopupHostWidget() override;

        /// @brief Move-only: the move constructor is restored because the explicit destructor suppresses the implicit one.
        /// @note No move assignment: the base `Widget` assignment operator is deleted.
        PopupHostWidget(PopupHostWidget&&) noexcept;

        PopupHostWidget(const PopupHostWidget&) = delete;
        PopupHostWidget& operator=(const PopupHostWidget&) = delete;

    protected:
        PopupHostWidget();

        // Hooks the derived class must implement.

        /// @brief Popup rectangle (window absolute coordinates, same terms as the anchor)
        /// @param x,y,w,h Output
        /// @return false = should not pop up now (size cannot be computed / data empty / anchor clipped)
        /// @note Give only where and how large the carrier is placed; do not compute a second geometry set here.
        virtual bool popupRect(float& x, float& y, float& w, float& h) const = 0;

        /// @brief Paints only the popup (without the host background)
        /// @param localPopup true = origin is the popup top-left corner (carrier path);
        /// false = host coordinates (self-paint path)
        virtual void paintPopupInto(FrameCollector& fc, bool localPopup) const = 0;

        /// @brief Mouse inside the popup (coordinates converted by the carrier back to host terms)
        virtual bool onPopupPress(MouseEvent& e) = 0;
        virtual bool onPopupRelease(MouseEvent& e) = 0;
        virtual bool onPopupMove(MouseEvent& e) = 0;
        virtual bool onPopupWheel(MouseEvent& e) = 0;
        virtual void onPopupLeave() = 0;

        /// @brief Paints the content on the face (color block / date text / icon...)
        /// Empty by default; ColorPicker / DateTimePicker override it, ComboBox / TimePicker paint in paintContent instead.
        virtual void paintFace(FrameCollector& fc) const { (void)fc; }

        /// @brief "Face pressed" in the collapsed state (default: record the press and consume it, toggle on release)
        /// @return true = consumed
        virtual bool popupFacePress(MouseEvent& e);

        /// @brief "Collapse the popup" (taken over by the same layer / clicked elsewhere in the host)
        /// Derived class implements it; side effects differ per widget (clear draft, clear highlighted row).
        /// The implementation should also set `open_` to false and call `hidePopupOverlay()`.
        virtual void dismissPopup() = 0;

        // Shared skeleton: call directly from the derived class; no need to rewrite it.

        /// @brief Paints the host pass: box + face + self-painted popup
        /// @note Order matters: TextWidget::Paint (box/text/clip), then paintFace, then popup last outside the content clip, only when paintsOnTop() is true.
        /// @note The popup must be painted outside the content clip region or it gets cut off.
        void paintHostAndPopup(FrameCollector& fc) const;

        // Carrier (implemented by the base class; the derived class only uses it)

        /// @brief Whether it is logically open (maintained by the derived class in state transitions)
        bool popupOpen() const { return open_; }

        /// @brief Whether the popup is currently carried by the native carrier
        bool popupOverlayVisible() const;

        // Widget overrides (default implementations; override again when the derived class has more complex face logic)

        /// @brief Press: when the popup is open, give it to the popup first; clicking outside the popup collapses it;
        /// otherwise it lands on the face
        /// @note `ComboBox` / `TimePicker` have their own handling (scroll bar, row hit testing) and override this implementation.
        bool OnMousePress(MouseEvent& e) override;

        /// @brief Carrier pointer (may be null: not popped yet / insufficient capability)
        /// @note Derived classes may forward to it (e.g. push the theme on skin change);
        /// the carrier is a shared window whose background and corner radius must follow the host theme.
        OverlayWindow* popupOverlay() const { return popupOverlay_.get(); }

        /// @brief Collapses the open popup through the widget's own state machine; no-op when closed.
        /// @note Called by Window on Plat::EventKind::Deactivated.
    public:
        void CollapsePopup();

    protected:

        /// @brief Creates the carrier (first time), wires it up, places it by `popupRect()` and shows it.
        /// @note Returns silently when capability is insufficient or the window is not ready;
        /// the caller then still paints on the standard `paintsOnTop()` path.
        void showPopupOverlay();

        /// @brief Hides the carrier (only Hide, no destroy -- the same window is reused next time)
        void hidePopupOverlay();

        // State

        /// @brief Popup logical switch ("open in the user's eyes")
        /// @note Not equal to "popup visible": self-paint path shows when `open_ && paintsOnTop()`, carrier path when `open_ && popupOverlayVisible()`;
        /// paths are mutually exclusive.
        bool open_ = false;

        /// @brief "Face pressed" in the collapsed state; opens only when released at the same point, cancelled on leave.
        bool popupPressedInFace_ = false;

        /// @brief Native carrier (null when capability is insufficient / not popped yet; shared per layer, see OverlayHost)
        std::unique_ptr<OverlayWindow> popupOverlay_;

        /// @brief Window-level filter that lets an open popup claim Tab (closes the popup, keeps focus on the trigger)
        std::unique_ptr<EventFilter> tabFilter_;
    };

} // namespace Kit
