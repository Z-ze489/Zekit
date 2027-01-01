/// @file ZeAvatar.h
/// @brief Avatar: square/circular base + image or initials + optional status dot; SetSize sets the fixed edge length.
/// @note Circular avatars with an image fill it as an inscribed square (clip is rectangle-only);
/// use a pre-circular PNG for a true circle.

#pragma once
#include "ZeBoxWidget.h"
#include "ZeTextStyle.h"
#include "ZeTheme.h"   // the StyleSlot return type

#include <string>

namespace Kit {

    /// @brief Avatar shape
    enum class AvatarShape {
        Circle,    /// < Circle (default)
        Rounded,   /// < Rounded square
        Square     /// < Square with right angles
    };

    /// @brief Status dot (bottom-right)
    enum class AvatarStatus {
        None,      /// < Not painted (default)
        Online,    /// < Online (green)
        Offline,   /// < Offline (gray)
        Busy,      /// < Busy (red)
        Away       /// < Away (yellow)
    };

    /// @brief Avatar widget
    class Avatar : public BoxWidget {
    public:
        // Which Theme section `Kit::style<Avatar>` patches. Declared by the widget
        // itself: a type must never be handed a section it does not read.
        static AvatarStyle& StyleSlot(Theme& t) { return t.avatar; }
        /// @brief Constructs
        /// @param name Name (used for initials and automatic coloring; may be empty)
        explicit Avatar(std::string name = std::string());

        // Data

        /// @brief Sets the name (also updates initials and automatic coloring)
        void SetName(std::string name);
        const std::string& name() const { return name_; }

        /// @brief Sets the text shown when there is no image;
        /// empty means use name initials, and also paint a default person shape.
        void SetFallbackText(std::string text);
        const std::string& fallbackText() const { return fallbackText_; }

        // @brief Sets the avatar image (empty string = clear, back to initials)
        // Only the path is stored; decoding / texture upload is done in the render layer (same as the `Button` icon).
        void SetImage(std::string path);
        void ClearImage();
        const std::string& imagePath() const { return imagePath_; }
        bool hasImage() const { return !imagePath_.empty(); }

        // Appearance (value interface)

        /// @brief Sets the edge length (square, pixels); also serves as `hintWidth` / `hintHeight`
        /// Not named `SetSize` to avoid shadowing `Widget::SetSize(w, h)`.
        void SetSide(float side);
        /// @brief Current edge length
        float side() const { return side_; }

        void SetShape(AvatarShape shape);
        AvatarShape shape() const { return shape_; }

        /// @brief Overrides the base color; after this call the color is no longer picked by name.
        void SetAvatarColor(const Color4f& c);
        /// @brief Clears the override, back to "color picked by name"
        void ClearAvatarColor();
        /// @brief Whether the base color has been explicitly overridden
        bool hasAvatarColor() const { return colorSet_; }

        /// @brief Sets the status dot
        void SetStatus(AvatarStatus s);
        AvatarStatus status() const { return status_; }

        /// @brief Outer ring stroke width (pixels; 0 = no stroke)
        /// @note Named SetRingWidth, not SetBorderWidth: the latter is the BoxWidget box border, not the avatar outer ring;
        /// do not shadow each other.
        void SetRingWidth(float px);

        // Measure protocol (square)
        float hintWidth() const override;
        float hintHeight() const override;

        // Theme
        void ApplyTheme(const Theme& t) override;

        /// @brief Avatar is merge-safe for theme re-injection: ApplyTheme only writes
        ///        theme-derived fields (ring / palette / initials / status dot), while every
        ///        user setting (SetAvatarColor / SetRingWidth / SetImage / SetShape / ...)
        ///        lives in separate fields it never touches. Opt in so avatars inside
        ///        custom-styled subtrees still follow the window theme instead of keeping
        ///        their construction-time Light snapshot (the "white ring" bug).
        bool rethemeMergesUserStyle() const override { return true; }

    protected:
        /// @brief Shape base -> image / initials -> stroke -> status dot
        void paintContent(FrameCollector& fc) const override;

    private:
        /// @brief Currently effective base color (override value first, otherwise palette picked by name hash)
        Color4f resolvedColor() const;
        /// @brief Text to show when there is no image (fallbackText_ first, otherwise first character of the name)
        std::string resolvedInitials() const;
        /// @brief Name hash -> palette index
        int paletteIndex() const;

        std::string name_;
        std::string fallbackText_;
        std::string imagePath_;

        float side_ = 40.0f;
        AvatarShape shape_ = AvatarShape::Circle;
        AvatarStatus status_ = AvatarStatus::None;

        bool    colorSet_ = false;
        Color4f colorOverride_{ 0.0f, 0.0f, 0.0f, 1.0f };

        bool    borderSet_ = false;
        float   borderWidthOverride_ = -1.0f;

        // Theme injection
        TextStyle initialsStyle_;
        float     themeBorderWidth_ = 2.0f;
        Color4f   themeBorderColor_{ 1.0f, 1.0f, 1.0f, 1.0f };
        Color4f   fallbackColor_{ 0.0f, 0.0f, 0.0f, 1.0f };
        float     statusSize_ = 10.0f;
        float     statusBorderWidth_ = 2.0f;
        Color4f   statusBorderColor_{ 1.0f, 1.0f, 1.0f, 1.0f };
        Color4f   statusOnline_{ 0.0f, 1.0f, 0.0f, 1.0f };
        Color4f   statusOffline_{ 0.5f, 0.5f, 0.5f, 1.0f };
        Color4f   statusBusy_{ 1.0f, 0.0f, 0.0f, 1.0f };
        Color4f   statusAway_{ 1.0f, 0.75f, 0.0f, 1.0f };
        Color4f   palette_[6]{};
    };

} // namespace Kit
