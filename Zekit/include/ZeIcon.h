/// @file ZeIcon.h
/// @brief Icon: built-in vector glyphs or an image; image paths are decoded and uploaded by the render layer.
/// @brief Resource icons read RCDATA on Windows, or bytes registered via Kit::RegisterEmbeddedResource elsewhere.
/// @brief Size, color and stroke default to theme icon.size/icon.color/icon.stroke when unset.

#pragma once
#include "ZeBoxWidget.h"
#include "ZeTheme.h"   // the StyleSlot return type

#include <string>

namespace Kit {

    /// @brief Built-in glyphs
    enum class IconGlyph {
        None,          /// < Draws no glyph (used together with `SetImage`)
        Check,         /// < Check
        Close,         /// < Cross
        Plus,          /// < Plus
        Minus,         /// < Minus
        ChevronUp,     /// < Chevron (up)
        ChevronDown,   /// < Chevron (down)
        ChevronLeft,   /// < Chevron (left)
        ChevronRight,  /// < Chevron (right)
        ArrowUp,       /// < Triangle arrow (up)
        ArrowDown,     /// < Triangle arrow (down)
        Search,        /// < Magnifier
        More,          /// < Three dots (more)
        Info,          /// < Info (circle + i)
        Warning,       /// < Warning (triangle + !)
        Maximize,      /// < Hollow square (maximize)
        Restore        /// < Overlapped squares (restore down)
    };

    /// @brief Icon widget
    class Icon : public BoxWidget {
    public:
        // Which Theme section `Kit::style<Icon>` patches. Declared by the widget
        // itself: a type must never be handed a section it does not read.
        static IconStyle& StyleSlot(Theme& t) { return t.icon; }
        /// @brief Constructs
        /// @param glyph Built-in glyph (default `None`; for an image icon leave it empty and call `SetImage`)
        explicit Icon(IconGlyph glyph = IconGlyph::None);

        // Glyph / image
        // SetGlyph and SetImage are mutually exclusive; the last one set wins.

        /// @brief Switches the built-in glyph; clears the image icon (mutually exclusive, last one set wins).
        void SetGlyph(IconGlyph glyph);
        IconGlyph glyph() const { return glyph_; }

        /// @brief Sets the image icon (empty string = clear, back to the built-in glyph)
        void SetImage(std::string path);
        void ClearImage();
        const std::string& imagePath() const { return imagePath_; }
        bool hasImage() const { return !imagePath_.empty(); }

        /// @brief Sets the image icon from an embedded resource of the executable (cross-platform)
        /// @param resId Resource ID pointing to image bytes (embedded PNG/JPG);
        /// not a Windows ICON resource; .ico is not decoded by the built-in decoder.
        /// Mutually exclusive with SetImage / SetGlyph;
        void SetImageFromResource(int resId);
        void ClearImageResource();
        int  imageResource() const { return imageResId_; }
        bool hasResourceImage() const { return imageResId_ != 0; }

        /// @brief Tint of the image icon (white = as-is; used to tint a monochrome icon with the theme color)
        void SetImageTint(const Color4f& c);

        // Appearance (value interface)

        /// @brief Side length (square, pixels); <= 0 = follow theme
        void SetIconSize(float px);
        float iconSize() const { return sizeOverride_; }

        /// @brief Glyph color
        void SetColor(const Color4f& c);
        const Color4f& color() const { return color_; }

        /// @brief Stroke width (pixels); <= 0 = follow theme
        void SetStroke(float px);
        float stroke() const { return strokeOverride_; }

        // Measure protocol: hintWidth/hintHeight report the icon's preferred size.
        float hintWidth() const override;
        float hintHeight() const override;

        // Theme
        void ApplyTheme(const Theme& t) override;

    protected:
        /// @brief Paints the glyph or image
        void paintContent(FrameCollector& fc) const override;

    private:
        /// @brief Current effective side length
        float resolvedSize() const;
        /// @brief Current effective stroke width
        float resolvedStroke() const;

        IconGlyph   glyph_ = IconGlyph::None;
        std::string imagePath_;
        int         imageResId_ = 0;   /// < RCDATA resource icon (mutually exclusive with imagePath_, "last one set wins")
        Color4f     imageTint_{ 1.0f, 1.0f, 1.0f, 1.0f };

        bool    glyphSet_ = false;      /// < User explicitly set the glyph color
        Color4f color_{ 0.0f, 0.0f, 0.0f, 1.0f };
        float   sizeOverride_ = 0.0f;
        float   strokeOverride_ = 0.0f;

        // Theme injection
        float   themeSize_ = 16.0f;
        float   themeStroke_ = 1.6f;
    };

} // namespace Kit
