/// @brief Button: rounded box (background + border) + content (icon + text), with click interaction
/// Inherits text from TextWidget, box painting from BoxWidget, geometry/events from Widget;
/// only overrides paintContent().
/// Click fires on press -> not moved out -> release; moving out cancels. Theme is applied by Window via ApplyTheme().

#pragma once
#include <functional>
#include <string>
#include <utility>

#include "ZeSelfAction.h"    // Event callback protocol: self is injected by the library at dispatch time
#include "ZeTextWidget.h"
#include "ZeTheme.h"   // the StyleSlot return type

namespace Kit {

    /// @brief Placement direction of the icon relative to the text
    /// Sets icon/text arrangement (Left/Right horizontal, Top/Bottom vertical);
    /// spacing via SetIconSpacing, block position via TextStyle hAlign/vAlign.
    /// None leaves the icon unarranged (text only); empty text shows icon only.
    enum class IconPosition {
        Left,   /// < icon on the left of the text (default)
        Right,  /// < icon on the right of the text
        Top,    /// < icon above the text
        Bottom, /// < icon below the text
        None    /// < do not arrange the icon
    };

    class Button : public TextWidget {
    public:
        // Theme section patched by Kit::style<Button>;
        // declared by the widget so a type is never given a section it does not read.
        static ButtonStyle& StyleSlot(Theme& t) { return t.button; }
        /// @brief Constructs the button
        /// @param text initial text
        /// @note Uses the built-in light theme at construction; it is re-injected after registration with Window
        explicit Button(std::string text = std::string());

        // Action callbacks: the outward notification extension point; assign in place, no derivation needed.
        // Callbacks fire synchronously during event dispatch, left mouse button only, and never when disabled.
        // SelfAction receives the tree entity at dispatch time, not the object captured at registration.

        /// @brief Action callback type (no parameters): the simplest form when the sender is not needed
        /// Alias of std::function<void()>, shorter to write.
        using Action = std::function<void()>;

        /// @brief Sets the press callback (fires when the left mouse button is pressed and lands on this button)
        /// @param handler callback; pass empty (nullptr / {}) to clear
        /// Does not fire in the disabled state;
        /// fires after pressed_ is set, so isPressed() is already true inside the callback.
        void SetOnPress(Action handler);

        /// @brief Press callback (with sender); register this to modify yourself on press
        /// @param handler callback;
        /// `self` is the button itself (`Widget&`, use Kit::As<T> to get the concrete interface), pass empty to clear
        /// @note Can be registered together with the `Action` version;
        void SetOnPress(SelfAction handler);

        /// @brief Sets the release callback
        /// @param handler callback; pass empty to clear
        /// Fires only if this release concludes a press that began on this button; pressed_ is already false when it fires.
        void SetOnRelease(Action handler);

        /// @brief Release callback (with sender); see the no-parameter version for details
        /// @param handler callback; `self` is the button itself, pass empty to clear
        void SetOnRelease(SelfAction handler);

        /// @brief Sets the click callback, the most commonly used one.
        /// @param handler callback; pass empty to clear.
        /// Fires when press is established, not moved out, then released;
        /// calls Activate(). Releasing after moving out or pressing outside does not fire it.
        void SetOnClick(Action handler);

        /// @brief Click callback (with sender); register this to modify yourself on click (text/size/...)
        /// @param handler callback; `self` is the button itself, pass empty to clear
        void SetOnClick(SelfAction handler);

        /// @brief Activates the button, equivalent to a click, and fires the onClick callback.
        /// Returns immediately when disabled without firing any callback.
        /// Callbacks run synchronously; do not call Activate() again inside a callback, it recurses infinitely.
        void Activate();

        // Icon (foreground image): stores only the path;
        // decoding, texture upload and caching live in the render layer (ZeImageStore).
        // SetImage may be called before AddWidget, when no window or GL context exists yet;
        // Paint passes the path to FrameCollector.

        /// @brief Sets the icon (foreground image)
        /// @param path image file path (PNG / JPG / BMP / TGA / DDS..., supported by the built-in decoder); empty string = remove the icon
        /// @note Only records the path, does not load; actual loading is done by the render layer at paint time.
        /// @note If the path does not exist, the button still paints the text (the icon is silently skipped);
        void SetImage(std::string path);

        /// @brief Current icon path (empty = no icon)
        const std::string& Image() const { return iconPath_; }

        /// @brief Sets the icon position relative to the text (default Left)
        void SetIconPosition(IconPosition pos);
        /// @brief Current icon position
        IconPosition iconPosition() const { return iconPos_; }

        /// @brief Sets the icon box size (pixels)
        /// @param w, h icon drawing area; either being 0 means "use the image's original size"
        /// @note This is the box;
        /// actual drawing is decided by iconDrawMode (default Fit). To force stretching, pair with SetIconDrawMode(BgImageDrawMode::Stretch).
        void SetIconSize(float w, float h);

        /// @brief Spacing between icon and text (pixels, default 6)
        void SetIconSpacing(float gap);

        /// @brief Sets the icon scaling mode (Stretch / Fit / Fill / Tiled / Origin)
        void SetIconDrawMode(BgImageDrawMode mode);

        /// @brief Sets the icon tint, multiplied with the texture;
        /// white outputs the texture as-is, usable for recoloring monochrome icons.
        void SetIconTint(const Color4f& c);

        // Interaction events: left button only; after pressing, this click is consumed (no further bubbling).
        // hover / cancel-press-on-leave are handled by BoxWidget's default implementation and not rewritten here.

        bool OnMousePress(MouseEvent& e) override;
        bool OnMouseRelease(MouseEvent& e) override;
        /// @brief Space / Enter activates the focused button (standard button keyboard behavior)
        bool OnKeyPress(KeyEvent& e) override;
        /// @brief Paints a 2px primary outer ring + 2px white inner ring when focused
        void Paint(FrameCollector& fc) const override;

        // @brief Natural width = content block width (icon + spacing + text per iconPos) + padding + border
        // @note Returns the explicit value when width was set via SetSize;
        // icon size comes from ImageStore or SetIconSize, 0 if unavailable.
        float hintWidth() const override;

        /// @brief Pure content-based width ignoring any explicit SetSize width (used by wrapping button rows)
        float naturalHintWidth() const;
        /// @brief Pure content block width (icon + spacing + text) without padding or border
        float naturalContentWidth() const;

        /// @brief Natural height = content block height + padding + border
        float hintHeight() const override;

    protected:
        virtual void onActivate();

        /// @brief Button state resolution: hover takes precedence over focus so a focused primary
        /// button still shows its hover fill (focus is drawn separately as the ring in Paint()).
        WidgetState currentState() const override;

        /// @brief Content painting: aligns "icon + spacing + text" as one whole within the content area
        /// @note The three box layers (shadow/outline/background) are handled by BoxWidget::Paint.
        void paintContent(FrameCollector& fc) const override;

        /// @brief Size of the content block (icon + spacing + text, in the arrangement direction determined by iconPos)
        /// @param[out] w,h content block width / height (excluding padding and border)
        /// @return false = neither icon nor text (content empty, size 0)
        /// @note Must match the arrangement rules of `paintContent`, or the measured box will be misaligned with the painted content.
        bool contentBlockSize(float& w, float& h) const;

    private:
        // 友元访问器：仅用于模态框键盘处理查询按钮是否挂有 OnClick（不新增公开 API）。
        friend struct ModalButtonAccess;

        // ---- Icon (foreground image) ----
        // Path only: decoding and texture upload belong to the render layer (ZeImageStore), so these fields can be set
        // during the configuration phase before a window exists and are moved along with the value by AddWidget.
        std::string     iconPath_;                             /// < image path (empty = no icon)
        IconPosition    iconPos_ = IconPosition::Left;         /// < icon position relative to the text
        float           iconW_ = 0.0f, iconH_ = 0.0f;          /// < icon box size (0 = use original image size)

        // Per-widget memo of contentBlockSize (see the .cpp).
        void invalidateHintCache() const override {
            Kit::Widget::invalidateHintCache();
            contentCacheValid_ = false;
        }
        bool contentBlockSizeUncached(float& w, float& h) const;
        mutable uint32_t contentCacheEpoch_ = 0;
        mutable float    contentCacheW_ = 0.0f;
        mutable float    contentCacheH_ = 0.0f;
        mutable bool     contentCacheHas_ = false;
        mutable bool     contentCacheValid_ = false;
        float           iconGap_ = 6.0f;                       /// < spacing between icon and text (pixels)
        BgImageDrawMode iconMode_ = BgImageDrawMode::Fit;      /// < icon scaling mode
        Color4f         iconTint_ = Color4f::White();          /// < icon tint (white = as-is)

        // Action callbacks; std::function is movable and moved with this class's implicit move constructor by AddWidget.
        // The no-parameter and self versions are stored separately and may be registered together;
        // both are called at dispatch.
        Action     onPress_;        /// < press callback (no parameters)
        Action     onRelease_;      /// < release callback (no parameters, conclusion of OnPress)
        Action     onClick_;        /// < click callback (no parameters, fired by Activate)
        SelfAction selfOnPress_;    /// < press callback (with self)
        SelfAction selfOnRelease_;  /// < release callback (with self)
        SelfAction selfOnClick_;    /// < click callback (with self)
    };

} // namespace Kit
