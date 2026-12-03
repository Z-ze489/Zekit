/// @file ZeStatusBar.h
/// @brief Status bar: an information strip at the bottom of a window / panel (`Ready  |  Ln 3, Col 12`)
/// AddSection inserts a left-aligned Label and a divider only between sections (none before the first).

#pragma once
#include "ZePanel.h"
#include "ZeTheme.h"

#include <cstddef>
#include <string>
#include <vector>

namespace Kit {

    class Label;   /// < `AddSection` returns a reference to it (a forward declaration suffices)

    /// @brief Status bar
    /// Reads the `statusBar` theme section: `background`, `dividerColor`, `padding`, `body` (muted by default).
    class StatusBar : public Panel {
    public:
        // Theme section patched by Kit::style<StatusBar>;
        // declared by the widget so a type is never given a section it does not read.
        static SurfaceStyle& StyleSlot(Theme& t) { return t.statusBar; }
        StatusBar();

        // Sections

        /// @brief Appends a text section (automatically inserts a divider before it)
        /// @param text section text
        /// @return reference to the `Label` that holds it (use it to change text / style)
        Label& AddSection(std::string text);

        /// @brief Appends a stretch: pushes the following sections to the other end
        /// @param grow stretch weight; default 1
        void AddStretch(float grow = 1.0f);

        /// @brief Sets the text of the index-th section (out of range is silently ignored)
        /// @note The index is the section ordinal (excluding automatically inserted dividers) and corresponds to `sectionCount()`.
        void SetSectionText(int index, const std::string& text);

        /// @brief Returns the text of the index-th section (returns a static empty string if out of range)
        const std::string& sectionText(int index) const;

        /// @brief Number of sections
        std::size_t sectionCount() const { return sections_.size(); }

        /// @brief Clears all sections (together with the automatically inserted dividers)
        void ClearSections();

        // Appearance

        /// @brief Whether automatically inserted dividers are enabled (default true)
        void SetShowDividers(bool on);

        // Measurement protocol: the status bar is a horizontal container.
        // Width = sum of children; height = tallest child + top and bottom padding.
        float hintWidth() const override;
        float hintHeight() const override;

        // @brief Re-injects from the theme `statusBar` section (background / divider / padding)
        void ApplyTheme(const Theme& t) override;

        // @brief Skeleton (border + background + top-edge divider)
        void Paint(FrameCollector& fc) const override;

    private:
        /// @brief Placeholder child widget: a vertical divider (same technique as `ToolBar::Strip`)
        /// @note Each widget keeps its own copy;
        /// the theme sections differ on each side (`toolbar.dividerColor` vs `statusBar.dividerColor`).
        class Divider : public Widget {
        public:
            void Paint(FrameCollector& fc) const override;
            void ApplyTheme(const Theme& t) override;
            void SetThickness(float thickness);
            float thickness() const { return thickness_; }

        private:
            float thickness_ = 1.0f;
            float ratio_ = 0.62f;
        };

        /// @brief Stretch (paints nothing, only contributes `flexGrow`)
        class Stretch : public Widget {
        public:
            void Paint(FrameCollector& fc) const override { (void)fc; }
            void ApplyTheme(const Theme&) override {}
        };

        /// @brief Prepares a divider for the next section; not added before the first section.
        void ensureLeadingDivider();

        std::vector<Divider*> dividers_;   /// < automatically inserted dividers (borrowed; addresses stable)
        std::vector<Label*>   sections_;   /// < sections (borrowed; addresses stable)
        bool showDividers_ = true;
        SurfaceStyle styleTheme_;          /// < skeleton style injected from the theme (plain value)
    };

} // namespace Kit
