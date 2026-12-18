/// @file ZeImage.h
/// @brief Image: places an image into a rectangle according to the specified mode
/// SetSource only stores the path; decoding and texture upload happen later in the render layer (ImageStore).
/// SetRadius rounds only the background box and stroke; the image itself is always drawn as a rectangle.

#pragma once
#include "ZeBoxWidget.h"
#include "ZeTheme.h"   // the StyleSlot return type

#include <string>

namespace Kit {

    /// @brief Image widget
    class Image : public BoxWidget {
    public:
        // Theme section patched by Kit::style<Image>;
        // declared by the widget so a type is never given a section it does not read.
        static ImageStyle& StyleSlot(Theme& t) { return t.image; }
        /// @brief Constructs
        /// @param path Image path (may be empty, call `SetSource` later)
        explicit Image(std::string path = std::string());

        // Data

        /// @brief Sets the image path (empty string = clear, back to placeholder state)
        void SetSource(std::string path);
        const std::string& source() const { return path_; }
        bool hasSource() const { return !path_.empty(); }

        // Appearance (value interface)

        /// @brief Scale mode (default `Fit`)
        void SetDrawMode(BgImageDrawMode mode);
        BgImageDrawMode drawMode() const { return drawMode_; }

        /// @brief Alignment (only effective in `Origin` mode, consistent with `image_types.h`)
        void SetImageAlign(BgImageHAlign h, BgImageVAlign v);

        /// @brief Tint (multiplied component-wise with the texture; white = output as-is)
        void SetTint(const Color4f& c);
        const Color4f& tint() const { return tint_; }

        /// @brief Aspect ratio of the source image (w/h), used to derive the other side when only one side is set;
        /// <= 0 = unknown
        void SetAspectRatio(float ratio);
        float aspectRatio() const { return aspectRatio_; }

        /// @brief Radius (pixels) -- applies to the outer frame, not to the image itself (see the file header note)
        void SetCornerRadius(float radius);

        /// @brief Placeholder background color when there is no image
        void SetPlaceholderColor(const Color4f& c);

        // Measurement protocol
        float hintWidth() const override;
        float hintHeight() const override;

        // Theme
        void ApplyTheme(const Theme& t) override;

    protected:
        /// @brief Default box style taken from the theme `image` section
        const BoxStyle& themeBox(const Theme& t) const override;

        /// @brief Placeholder state ignores hover/press/focus (non-interactive display);
        /// disabled still maps to WidgetState::Disabled so existing fade behavior is kept.
        WidgetState currentState() const override;

        /// @brief Paints the image (or the placeholder)
        void paintContent(FrameCollector& fc) const override;

    private:
        /// @brief Drop the placeholder box chrome (fill / border / shadow / outline).
        /// A sourced image is drawn on its own; the box frame belongs to the empty
        /// placeholder state only. The dropped frame is kept in placeholderBox_
        /// so clearing/failing the source can restore it.
        void clearFrame();
        /// @brief Restore the placeholder frame saved by clearFrame().
        void restoreFrame();
        /// @brief Whether a non-empty source path currently points at a readable file.
        bool sourceFileExists() const;

        std::string     path_;
        BoxStyle        placeholderBox_;
        bool            frameCleared_ = false;
        BgImageDrawMode drawMode_ = BgImageDrawMode::Fit;
        BgImageHAlign   hAlign_ = BgImageHAlign::Center;
        BgImageVAlign   vAlign_ = BgImageVAlign::Middle;
        Color4f         tint_{ 1.0f, 1.0f, 1.0f, 1.0f };
        float           aspectRatio_ = 0.0f;

        bool    placeholderSet_ = false;
        Color4f placeholderColor_{ 0.0f, 0.0f, 0.0f, 0.0f };
        Color4f placeholderGlyph_{ 0.0f, 0.0f, 0.0f, 1.0f };
    };

} // namespace Kit
