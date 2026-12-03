/// @file ZeHitTest.h
/// @brief Stateless hit test: given a point, returns the topmost widget hit.
/// Traverses children before parent and later-added before earlier;
/// skips invisible subtrees and children clipped by clipChildrenRect.

#pragma once
#include <cstddef>
#include <span>
#include <vector>

#include "ZeWidget.h"

namespace Kit {
    namespace HitTest {

        // Internal implementation: recursion and reverse order.

        /// @brief Reverse-order recursive lookup; needs Widget hierarchy access to call HitTest before returning.
        /// @note Gets children() via friend struct HitTestAccess, without exposing extra interfaces.
        namespace Detail {

            /// @brief Finds the hit target within a single widget and its subtree (children first, reverse order within a level)
            /// @param w Which widget to start searching downward from
            /// @return The topmost hit widget; nullptr if nothing is hit
            /// @note Before entering children, ask the parent container for its "child clip region": when the point falls outside the clip region, the entire subtree does not participate in hit testing -- aligned with paint (what is not visible should not be clickable).
            inline Widget* FindInSubtree(Widget* w, float x, float y) {
                if (!w || !w->isVisible()) return nullptr;

                // The parent container's child clip region (children scrolled out by ScrollView, parts outside the layout content area)
                float cx = 0.0f, cy = 0.0f, cw = 0.0f, ch = 0.0f;
                const bool clips = w->clipChildrenRect(cx, cy, cw, ch);
                // Half-open interval, same convention as Widget::HitTest: adjacent edges belong only to the former
                const bool inClip = !clips ||
                    (x >= cx && x < cx + cw && y >= cy && y < cy + ch);

                if (inClip) {
                    // Check children first (children above, later-added above -> reverse order)
                    const std::vector<Widget*>& kids = w->children();
                    for (std::size_t i = kids.size(); i > 0; --i) {
                        if (Widget* hit = FindInSubtree(kids[i - 1], x, y))
                            return hit;
                    }
                }

                // If no child hits (or they are blocked by the clip region), then ask itself.
                // This line is outside inClip: the clip region only governs children, not itself.
                return w->HitTest(x, y) ? w : nullptr;
            }

            /// @brief Finds the hit target among overlays (paintsOnTop) within a single widget and its subtree
            /// @return The topmost hit overlay; nullptr if no overlay in that subtree is hit
            /// Skips ancestor clip regions (overlays escape them in Paint) but applies the overlay's own clip;
            /// traverses in reverse paint order.
            inline Widget* FindInOverlay(Widget* w, float x, float y) {
                if (!w || !w->isVisible()) return nullptr;

                // Overlay: search the entire subtree in the usual order; hierarchy inside the overlay still holds.
                if (w->paintsOnTop()) return FindInSubtree(w, x, y);

                // Otherwise only search among children (reverse order = higher in paint order first)
                const std::vector<Widget*>& kids = w->children();
                for (std::size_t i = kids.size(); i > 0; --i) {
                    if (Widget* hit = FindInOverlay(kids[i - 1], x, y))
                        return hit;
                }
                return nullptr;
            }

        } // namespace Detail

        // Public interface

        /// @brief Finds the topmost widget hit by the point among a set of top-level widgets
        /// @param roots Top-level widget sequence (order = paint order, the last one is painted on top)
        /// @return The topmost hit widget; nullptr when the point falls outside all widgets
        /// Traverses roots in reverse order, recursing into each root's subtree;
        inline Widget* Topmost(std::span<Widget* const> roots, float x, float y) {
            // Overlays are checked first, in reverse paint order (later-painted on top), since they are drawn last.
            // Without overlays this pass is all nullptr, equivalent to a single pass.
            for (std::size_t i = roots.size(); i > 0; --i) {
                if (Widget* hit = Detail::FindInOverlay(roots[i - 1], x, y))
                    return hit;
            }
            for (std::size_t i = roots.size(); i > 0; --i) {
                if (Widget* hit = Detail::FindInSubtree(roots[i - 1], x, y))
                    return hit;
            }
            return nullptr;
        }

        /// @brief Finds the topmost widget hit by the point within a single widget's subtree (including the widget itself).
        /// @param root Subtree root.
        /// @param x Client-area X coordinate (pixels).
        /// @param y Client-area Y coordinate (pixels).
        inline Widget* Topmost(Widget& root, float x, float y) {
            if (Widget* hit = Detail::FindInOverlay(&root, x, y))
                return hit;
            return Detail::FindInSubtree(&root, x, y);
        }

    } // namespace HitTest
} // namespace Kit
