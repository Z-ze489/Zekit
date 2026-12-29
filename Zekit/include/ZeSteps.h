/// @file ZeSteps.h
/// @brief Steps: `①──②──③` a progress flow indicator
/// @details Inherits item model, hover/click/keyboard navigation and shared paint/hit-test geometry from ItemStripBase;
/// adds circles with index or check mark, connector lines, completed/in-progress/pending state, and equal-width layout.

#pragma once
#include "../ZeItemStripBase.h"

#include <cstddef>
#include <string>
#include <vector>

namespace Kit {

    /// @brief Steps bar
    /// Theme uses the `itemStrip` section: `itemActiveColor` fills completed/in-progress circles, `itemActive` styles current step text,
    /// `item` styles remaining text, `separatorColor` styles incomplete connector lines.
    class Steps : public ItemStripBase {
    public:
        Steps();

        // Steps (data)

        /// @brief Appends a step
        /// @param title Name of this step
        /// @return Index of the new step (0-based)
        int AddStep(std::string title);

        /// @brief Sets all steps at once
        void SetSteps(const std::vector<std::string>& titles);

        /// @brief Renames a step (out of range is silently ignored)
        void SetStepTitle(int index, std::string title);
        /// @brief Returns the name of a step (out of range returns an empty string)
        const std::string& stepTitle(int index) const { return itemLabel(index); }

        /// @brief Step count
        std::size_t stepCount() const { return itemCount(); }

        // Current step, 0-based externally (a steps bar is naturally 0-based, unlike pagination's page number).

        /// @brief Sets the current step programmatically;
        /// does not trigger the callback, out-of-range values are silently ignored.
        void SetCurrentStep(int index) { SetCurrentIndex(index);  RequestWindowRedraw();}
        /// @brief Current step index (-1 when there are no steps)
        int currentStep() const { return currentIndex(); }

        /// @brief Whether a step is completed (index < current step)
        bool isStepDone(int index) const {
            return index >= 0 && index < currentIndex();
        }

        // Appearance

        /// @brief Circle diameter (pixels; 0 = follow theme `itemStrip.itemHeight`)
        void SetCircleSize(float diameter);
        /// @brief Current circle diameter
        float circleSize() const { return circleSize_; }

        /// @brief Horizontal spacing between circle and name (pixels)
        void SetTitleGap(float gap);
        /// @brief Current spacing
        float titleGap() const { return titleGap_; }

        // Callbacks (triggered only on the user path)

        /// @brief Sets the "user switched step" callback (with sender + new step index)
        void SetOnStepChanged(SelfAction1<int> cb) { onStepChanged_ = std::move(cb); }
        /// @brief Sets the "user switched step" callback (form that only cares about the sender)
        void SetOnStepChanged(SelfAction cb) { onStepChangedSelf_ = std::move(cb); }

        // Theme

        /// @brief Injects itemStrip styles plus the panel surface and border
        void ApplyTheme(const Theme& t) override;

    protected:
        // Base class hooks

        /// @brief Equal width: each step occupies `available width / step count`, with a lower bound so it never squeezes to 0 when too narrow
        float measureStripItem(int index) const override;

        /// @brief 自然宽度按标题内容计算（等分填充不参与溢出判断，避免宽度充足时被多压一次）
        float measureStripItemNatural(int index) const override;

        /// @brief Connector line width (= circle radius;
        /// the line is drawn through the circle center, and the circle covers both ends)
        float separatorWidth() const override;

        /// @brief Treats the connector gap before a step as part of that step's hit area
        int itemAtPoint(float px, float py) const override;
        /// @brief Paints the connector lines (completed segments primary color / incomplete segments separator color)
        void paintStripSeparator(FrameCollector& fc, const ItemRect& r) const override;

        /// @brief Paints one step: circle (index / check mark) + name
        void paintStripItem(FrameCollector& fc, int index, const ItemRect& r) const override;

        /// @brief User switched step -> converted into a callback
        void OnCurrentChangedByUser(int index) override;

    private:
        /// @brief Placement of the circle within the current item (shared by paint and measure)
        void circleRect(const ItemRect& r, float& cx, float& cy, float& d) const;

        /// @brief Circle diameter (with fallback)
        float resolvedCircle() const;

        float circleSize_ = 0.0f;   /// < 0 = follow theme
        float titleGap_ = 8.0f;

        // ---- Callbacks ----
        SelfAction1<int> onStepChanged_;
        SelfAction       onStepChangedSelf_;
    };

} // namespace Kit
