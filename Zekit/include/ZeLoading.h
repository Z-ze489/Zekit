/// @file ZeLoading.h
/// @brief Loading animation: nine variants driven by one shared phase;
/// phase, speed, running, color, thickness and count are universal.
/// @details Each frame must call window()->RequestFrameWake(16) while running;

#pragma once
#include "ZeBoxWidget.h"
#include "ZeTextStyle.h"
#include "ZeTheme.h"   // the StyleSlot return type

#include <string>

namespace Kit {

    /// @brief Variant of the loading animation
    /// All nine variants consume only one `phase`, so `SetSpeed` / `SetPhase` / `SetRunning` / `SetColor` / `SetThickness` apply to every one of them.
    enum class LoadingVariant {
        Ring,     /// < Spinner (a 270-degree arc rotating)
        Dots,     /// < A ring of dots with a fading tail
        Bars,     /// < A row of vertical bars rising and falling
        Spinner,  /// < Spinner: a ring of short bars, brightness decreasing along the rotation direction
        Pulse,    /// < Ripple: concentric halos expanding outward from the center and fading
        Grid,     /// < Dot matrix: 3x3 dots scaling in a diagonal wave
        Bounce,   /// < Bouncing balls: several balls bounce in turn, squashed on landing
        Wave,     /// < Wave: two offset sine waves flowing
        Orbit,    /// < Dual orbit: two small balls revolving in opposite directions on two orbits
        Skeleton  /// < Text skeleton: a few placeholder bars + a highlight sweeping across (loading file content / paragraphs)
    };

    /// @brief Loading animation widget
    class Loading : public BoxWidget {
    public:
        // Theme section patched by `Kit::style<Loading>`;
        // declared by the widget so a type is never given a section it does not read.
        static LoadingStyle& StyleSlot(Theme& t) { return t.loading; }
        /// @brief Constructs (default `Ring`; spinning right after construction)
        explicit Loading(LoadingVariant variant = LoadingVariant::Ring);

        // Variant / running
        // SetVariant must be called before the next frame; it resets the animation state.

        void SetVariant(LoadingVariant v);
        LoadingVariant variant() const { return variant_; }

        /// @brief Starts / stops (spins by default). After stopping the phase freezes and no next frame is reserved.
        void SetRunning(bool on);
        bool isRunning() const { return running_; }

        // Determinate progress (only `Ring`): percent >= 0 stops spinning and draws the arc clockwise from straight up.
        // percent < 0 -> indeterminate progress (spins). Default -1.

        /// @brief Sets progress 0..1 (clamped); passing a negative value = back to "indeterminate"
        void SetPercent(float k);
        float percent() const { return percent_; }
        /// @brief Whether it is in "indeterminate progress" (still spinning)
        bool indeterminate() const { return percent_ < 0.0f; }

        // Appearance (value interface)

        /// @brief Indicator side length (pixels); <= 0 = follow theme
        /// @note Size-only overload; Widget::SetSize(float, float) stays visible via the using declaration below.
        void SetSize(float px);
        // Keep the inherited Widget::SetSize(width, height) visible alongside the indicator-size overload.
        using Widget::SetSize;
        float size() const { return size_; }

        /// @brief Line width (ring) / dot diameter / bar width: one field shared by three variants
        void SetThickness(float px);
        float thickness() const { return thickness_; }

        void SetColor(const Color4f& c);
        const Color4f& color() const { return color_; }
        /// @brief Track color (only `Ring`; transparent = do not draw the base circle)
        void SetTrackColor(const Color4f& c);
        const Color4f& trackColor() const { return trackColor_; }

        /// @brief Milliseconds per revolution (smaller is faster); <= 0 is treated as 1
        void SetSpeed(int ms);
        int speed() const { return speedMs_; }

        /// @brief Number of dots / bars (>= 3); under `Skeleton` it is the number of lines (1~8); the ring ignores it
        void SetItemCount(int n);
        int itemCount() const { return itemCount_; }

        // @brief Proportion of the full line width taken by the last line (default 0.62)
        // Shrinks the last line so the skeleton reads as a paragraph rather than equal-length bars.
        void SetLastLineRatio(float k);
        float lastLineRatio() const { return lastLineRatio_; }

        /// @brief Highlight sweep switch (on by default)
        /// On: a bright band sweeps left to right in sync across all lines; off: only static placeholder bars remain.
        /// @note Only affects `Skeleton`; other variants ignore it.
        void SetShimmer(bool on);
        bool isShimmerEnabled() const { return shimmer_; }

        /// @brief Text on the right (empty string = takes no space)
        void SetText(std::string text);
        const std::string& Text() const { return text_; }
        bool hasText() const { return !text_.empty(); }
        TextStyle& textStyle() { return textStyle_; }

        // Phase (external drive / testing)

        /// @brief Current phase (radians, always in `[0, 2pi)`)
        float phase() const { return phase_; }
        /// @brief Writes the phase directly; call SetRunning(false) first for frame-by-frame inspection.
        void SetPhase(float radians);

        // Measurement protocol
        float hintWidth() const override;
        float hintHeight() const override;

        /// @brief Override: tells the host "I need another frame" while spinning (not needed for determinate progress)
        bool wantsAnimationFrame() const override;

        // Theme
        void ApplyTheme(const Theme& t) override;

    protected:
        /// @brief Indicator + optional text
        void paintContent(FrameCollector& fc) const override;

    private:
        /// @brief Advances the phase (called during paint) and reserves the next frame
        void advance() const;
        /// @brief Indicator geometry: side length of the square bounding box (already clamped to available space)
        float indicatorSide() const;
        /// @brief Currently effective line width / dot diameter
        float resolvedThickness() const;

        void paintRing(FrameCollector& fc, float ax, float ay, float side) const;
        void paintDots(FrameCollector& fc, float ax, float ay, float side) const;
        void paintBars(FrameCollector& fc, float ax, float ay, float side) const;
        void paintSpinner(FrameCollector& fc, float ax, float ay, float side) const;
        void paintPulse(FrameCollector& fc, float ax, float ay, float side) const;
        void paintGrid(FrameCollector& fc, float ax, float ay, float side) const;
        void paintBounce(FrameCollector& fc, float ax, float ay, float side) const;
        void paintWave(FrameCollector& fc, float ax, float ay, float side) const;
        void paintOrbit(FrameCollector& fc, float ax, float ay, float side) const;
        /// @brief Text skeleton; not a square: fills the widget width, line height / spacing follow their own rules
        void paintSkeleton(FrameCollector& fc) const;

        LoadingVariant variant_ = LoadingVariant::Ring;
        bool  running_ = true;
        float percent_ = -1.0f;

        std::string text_;
        TextStyle   textStyle_;

        float size_ = 0.0f;         /// < Explicit side length (0 = follow theme)
        float thickness_ = 0.0f;    /// < Explicit line width (0 = follow theme)
        int   speedMs_ = 0;         /// < Explicit speed (0 = follow theme)
        int   itemCount_ = 0;       /// < Explicit dot / bar count (0 = follow theme)

        Color4f color_{ 0.0f, 0.0f, 0.0f, 1.0f };
        Color4f trackColor_{ 0.0f, 0.0f, 0.0f, 0.0f };

        // ---- Text skeleton (Skeleton) ----
        float lastLineRatio_ = 0.62f;   /// < Proportion of line width taken by the last line
        bool  shimmer_ = true;          /// < Highlight sweep

        bool colorSet_ = false;        /// < User explicitly set foreground color -> no longer overridden by theme
        bool trackColorSet_ = false;   /// < Same as above (track color)

        // Theme injection
        float themeSize_ = 28.0f;
        float themeThickness_ = 3.0f;
        float themeTextGap_ = 8.0f;
        int   themeItemCount_ = 8;
        int   themeSpeedMs_ = 900;

        // Animation state (rewritten during paint -> mutable)
        mutable float phase_ = 0.0f;
        mutable long long lastTickMs_ = 0;
    };

} // namespace Kit
