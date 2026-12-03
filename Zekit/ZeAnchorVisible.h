/// @file ZeAnchorVisible.h
/// @brief Library internal: single criterion for whether a popup anchor is still somewhere visible.
/// Starts from self and checks visibility layer by layer; only ancestors are queried for clip region.
/// Coordinates are window absolute, so self.x()/y() can be compared directly with an ancestor's clip rect.

#pragma once

#include "include/ZeWidget.h"

namespace Kit {
    namespace detail {

        /// @brief Whether the anchor and its ancestor chain are visible now.
        /// @return false if self or an ancestor is hidden, or a clipping ancestor excludes the anchor rect;
        /// the popup should not be shown.
        /// Ancestors that do not clip children are skipped, not treated as clipping to empty.
        inline bool AnchorVisibleInAncestors(const Widget& self) {
            const float ax = self.x();
            const float ay = self.y();
            const float aw = self.width();
            const float ah = self.height();

            for (const Widget* p = &self; p; p = p->parent()) {
                if (!p->isVisible()) return false;

                // The self layer is skipped in the clip check: clipping children is unrelated to whether self is visible.
                if (p == &self) continue;

                float cx = 0.0f, cy = 0.0f, cw = 0.0f, ch = 0.0f;
                if (!p->clipChildrenRect(cx, cy, cw, ch)) continue;   // Does not clip children: does not constitute occlusion

                if (ax + aw <= cx || ax >= cx + cw) return false;
                if (ay + ah <= cy || ay >= cy + ch) return false;
            }
            return true;
        }

    } // namespace detail
} // namespace Kit
