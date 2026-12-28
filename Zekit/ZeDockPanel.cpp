
#include "pch.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "include/ZeDockPanel.h"
#include "include/ZeTitleBar.h"
#include "include/Zekit.h"
#include "include/ZeJSON.h"

#include "ZeDrawUtil.h"
#include "ZeFrameCollector.h"

namespace Kit {

    namespace {

        constexpr float kHitSlop = 3.0f;

        // Torn-off float windows default to at least 15% of the monitor work area
        // on each axis: both the initial tear-out size floor and the minimum window
        // size lower bound use this ratio.
        constexpr float kFloatMinScreenRatio = 0.15f;

        constexpr float kFallbackTitleH = 26.0f;
        constexpr float kFallbackMinW = 56.0f;
        constexpr float kFallbackMinH = 40.0f;

        // Tab strip metrics (multi-pane cells).
        constexpr float kTabPadX = 10.0f;
        constexpr float kTabCloseW = 20.0f;
        constexpr float kTabMinWidth = 58.0f;
        constexpr float kTabMaxWidth = 170.0f;
        constexpr float kTabArrowW = 18.0f;
        constexpr float kTabScrollStep = 96.0f;

        // Counts UTF-8 code points; only used to estimate tab widths without a FrameCollector.
        int Utf8Codepoints(const std::string& s) {
            int n = 0;
            for (unsigned char c : s) {
                if ((c & 0xC0u) != 0x80u) ++n;
            }
            return n;
        }

        float TabNaturalWidth(const std::string& title) {
            const float w = 34.0f + static_cast<float>(Utf8Codepoints(title)) * 8.0f;
            return std::clamp(w, kTabMinWidth, kTabMaxWidth);
        }

        // Paints a solid cardinal arrow glyph inside a square helper box.
        void PaintArrowGlyph(FrameCollector& fc, DockSide side, float cx, float cy,
            float size, const Color4f& color) {
            if (size <= 0.0f || color.a <= 0.0f) return;

            float dx = 0.0f, dy = 0.0f;
            switch (side) {
            case DockSide::Left:   dx = -1.0f; dy = 0.0f;  break;
            case DockSide::Right:  dx = 1.0f;  dy = 0.0f;  break;
            case DockSide::Top:    dx = 0.0f;  dy = -1.0f; break;
            case DockSide::Bottom: dx = 0.0f;  dy = 1.0f;  break;
            case DockSide::Center:
            default:               dx = 0.0f;  dy = 0.0f;  break;
            }
            if (dx == 0.0f && dy == 0.0f) return;

            const float half = size * 0.5f;
            const float px = -dy;
            const float py = dx;

            // Shaft from the tail to the head base.
            const float tailX = cx - dx * half;
            const float tailY = cy - dy * half;
            const float baseX = cx + dx * size * 0.10f;
            const float baseY = cy + dy * size * 0.10f;
            const float shaftH = std::max(1.0f, size * 0.14f);

            if (dx != 0.0f) {
                const float x0 = std::min(tailX, baseX);
                const float x1 = std::max(tailX, baseX);
                drawutil::PaintRoundedRect(fc, x0, cy - shaftH * 0.5f,
                    x1 - x0, shaftH, shaftH * 0.5f, color);
            } else {
                const float y0 = std::min(tailY, baseY);
                const float y1 = std::max(tailY, baseY);
                drawutil::PaintRoundedRect(fc, cx - shaftH * 0.5f, y0,
                    shaftH, y1 - y0, shaftH * 0.5f, color);
            }

            // Triangular head.
            const float tipX = cx + dx * half;
            const float tipY = cy + dy * half;
            const float headHalf = size * 0.38f;
            const std::vector<Vec2> tri{
                Vec2{ tipX, tipY },
                Vec2{ baseX + px * headHalf, baseY + py * headHalf },
                Vec2{ baseX - px * headHalf, baseY - py * headHalf },
            };
            fc.AddShape(PolygonShape(tri, true), color, 0.f, 0.f, 0.f, 0.f, 0.f);
        }

        // Paints the center "swap" glyph used in the main dock (two opposed arrows).
        void PaintSwapGlyph(FrameCollector& fc, float cx, float cy,
            float size, const Color4f& color) {
            if (size <= 0.0f || color.a <= 0.0f) return;
            const float arrowSize = size * 0.42f;
            const float offset = size * 0.22f;
            PaintArrowGlyph(fc, DockSide::Left, cx - offset, cy, arrowSize, color);
            PaintArrowGlyph(fc, DockSide::Right, cx + offset, cy, arrowSize, color);
        }

        // Live floating root docks (all in this process, UI thread only).
        // Lets a floated window drop onto a peer floating window as well as onto the host.
        std::vector<DockPanel*>& FloatRegistry() {
            static std::vector<DockPanel*> registry;
            return registry;
        }

        // Minimum torn-off float size: kFloatMinScreenRatio (15%) of the work area of
        // the monitor hosting the reference window. Falls back to the primary display
        // (work area, then full size) and finally to the reference window size.
        void FloatMinSizeFor(const Window& ref, int& minW, int& minH) {
            int wx = 0, wy = 0, ww = 0, wh = 0;
            const bool haveWork = ref.GetScreenWorkArea(wx, wy, ww, wh) &&
                ww > 0 && wh > 0;
            if (!haveWork) {
                Screen::Display d;
                if (Screen::Primary(d) && d.workWidth > 0 && d.workHeight > 0) {
                    ww = d.workWidth;
                    wh = d.workHeight;
                } else if (Screen::Primary(d) && d.width > 0 && d.height > 0) {
                    ww = d.width;
                    wh = d.height;
                } else {
                    ww = std::max(ref.width(), 1);
                    wh = std::max(ref.height(), 1);
                }
            }
            const auto ratioOf = [](int extent) {
                const int v = static_cast<int>(std::lround(
                    static_cast<float>(extent) * kFloatMinScreenRatio));
                return std::clamp(v, 1, std::max(extent, 1));
            };
            minW = ratioOf(ww);
            minH = ratioOf(wh);
        }
    }

    DockPanel::DockPane::DockPane(std::string title)
        : title_(std::move(title)) {
        SetPadding(0.0f, 0.0f, 0.0f, 0.0f);

        // Use the reusable TitleBar as the pane title bar: title on the leading edge, close on the right.
        titleBar_ = &AddChild(TitleBar());
        titleBar_->SetTitleAtLeading(true);
        titleBar_->SetPadding(10.0f, 0.0f, 0.0f, 0.0f);   // Matches the old hand-drawn kTitlePadX
        titleBar_->SetMinimizeEnabled(false);
        titleBar_->SetMaximizeEnabled(false);
        titleBar_->SetCloseEnabled(true);
        titleBar_->SetTitle(title_);
        // Capture the stable TitleBar pointer, not `this`: the DockPane value is moved into
        // the widget tree, while the TitleBar child's heap address never changes.
        TitleBar* bar = titleBar_;
        auto paneFromBar = [bar]() -> DockPane* {
            return bar ? dynamic_cast<DockPane*>(bar->parent()) : nullptr;
        };
        titleBar_->SetOnClose([paneFromBar] {
            if (DockPane* pane = paneFromBar()) {
                if (DockPanel* o = pane->ownerPane()) o->requestPaneClose(*pane);
            }
        });
        // Coordinate contract: TitleBar forwards the raw MouseEvent position, which Zekit
        // delivers in window-client coordinates (ZeInputEvents.h "Client X coordinate";
        // Window::dispatchMousePress/Move/Release assign e.x = x, e.y = y with no widget-local
        // translation). Widget geometry and DockPanel::DoLayout's Node::cx/cy are in that
        // same client space (contentLeft() == x() + padding.left). The TitleBar -> DockPanel
        // mapping is therefore the identity; adding pane->x()/y() here would double-count the
        // offset. Press, move and release all go through this one mapping.
        titleBar_->SetOnBarPress([paneFromBar](float px, float py) -> bool {
            if (DockPane* pane = paneFromBar()) {
                if (DockPanel* o = pane->ownerPane()) {
                    o->beginPaneDrag(*pane, px, py);
                    return true;
                }
            }
            return false;
        });
        titleBar_->SetOnBarMove([paneFromBar](float px, float py) {
            if (DockPane* pane = paneFromBar()) {
                if (DockPanel* o = pane->ownerPane()) o->updatePaneDrag(px, py);
            }
        });
        titleBar_->SetOnBarRelease([paneFromBar](float px, float py) {
            if (DockPane* pane = paneFromBar()) {
                if (DockPanel* o = pane->ownerPane()) {
                    // Settle the last pointer position before finishing so a release
                    // without an intervening move still picks the right drop target.
                    o->updatePaneDrag(px, py);
                    o->finishPaneDrag();
                }
            }
        });
        titleBar_->SetHeight(titleBarHeight_);

        ApplyTheme(Themes::Light());
    }

    DockPanel* DockPanel::DockPane::ownerPane() const {
        return dynamic_cast<DockPanel*>(parent());
    }

    void DockPanel::DockPane::SetTitle(std::string title) {
        title_ = std::move(title);
        if (titleBar_) titleBar_->SetTitle(title_);
        if (DockPanel* o = ownerPane()) o->updateFloatTitle();
        RequestWindowRedraw();
    }

    void DockPanel::DockPane::setTitleBarVisible(bool on) {
        if (titleBar_) titleBar_->SetVisible(on);
    }

    void DockPanel::DockPane::setStyle(const DockPanelStyle& s, float titleBarHeight) {
        background_ = s.paneBackground;

        if (DockPanel* o = ownerPane()) {
            radius_ = o->paneRadius();
            borderWidth_ = o->paneBorderWidth();
            borderColor_ = o->paneBorderColor();
        } else {
            radius_ = s.paneRadius;
            borderWidth_ = s.paneBorderWidth;
            borderColor_ = s.paneBorderColor;
        }

        const float h = (titleBarHeight > 0.0f) ? titleBarHeight : 0.0f;
        const float padBottom = std::min(radius_, 12.0f);
        if (h != titleBarHeight_ || padBottom != padBottom_) {
            titleBarHeight_ = h;
            padBottom_ = padBottom;
            SetPadding(0.0f, 0.0f, 0.0f, padBottom_);
            Invalidate();
        }
        if (titleBar_) titleBar_->SetHeight(titleBarHeight_);
        RequestWindowRedraw();
    }

    void DockPanel::DockPane::ApplyTheme(const Theme& t) {
        DockPanel* o = ownerPane();
        setStyle(t.dockPanel, o ? o->titleBarHeight() : titleBarHeight_);
        if (titleBar_) titleBar_->ApplyTheme(t);
    }

    void DockPanel::DockPane::Paint(FrameCollector& fc) const {
        const float px = x(), py = y(), pw = width(), ph = height();
        if (pw <= 0.0f || ph <= 0.0f) return;

        const float r = std::min(radius_, std::min(pw, ph) * 0.5f);
        drawutil::PaintBox(fc, px, py, pw, ph, r, borderWidth_, borderColor_, background_);
    }

    bool DockPanel::DropIndicator::paintsOnTop() const {
        DockPanel* o = dynamic_cast<DockPanel*>(parent());
        if (!o) return false;
        float x = 0, y = 0, w = 0, h = 0;
        return o->dropRect(x, y, w, h);
    }

    void DockPanel::DropIndicator::Paint(FrameCollector& fc) const {
        DockPanel* o = dynamic_cast<DockPanel*>(parent());
        if (!o) return;

        int nodeIdx = -1;
        DockSide activeSide = DockSide::Center;
        if (o->extPreviewOn_ && o->extNode_ >= 0) {
            nodeIdx = o->extNode_;
            activeSide = o->extSide_;
        } else if (o->dragging_ && o->dropNode_ >= 0) {
            nodeIdx = o->dropNode_;
            activeSide = o->dropSide_;
        }
        if (nodeIdx < 0 || nodeIdx >= static_cast<int>(o->nodes_.size())) return;
        const Node& n = o->nodes_[nodeIdx];
        if (!n.leaf || n.cw <= 0.0f || n.ch <= 0.0f) return;

        fc.ResetClip();

        // Build the zone info and give a custom painter first refusal (before the default pass,
        // and before the theme-alpha early-out so a custom painter works even with alpha 0).
        DockPanel::DropIndicatorInfo info;
        info.cellX = n.cx; info.cellY = n.cy;
        info.cellW = n.cw; info.cellH = n.ch;
        info.activeSide = activeSide;
        const DockSide zoneOrder[5] = {
            DockSide::Center, DockSide::Left, DockSide::Right, DockSide::Top, DockSide::Bottom
        };
        for (int i = 0; i < 5; ++i) {
            DockPanel::DropIndicatorZone& z = info.zones[static_cast<std::size_t>(i)];
            z.side = zoneOrder[i];
            z.visible = o->dropZoneRectOf(nodeIdx, z.side, z.x, z.y, z.w, z.h);
        }
        if (o->onDrawDropIndicator_ && o->onDrawDropIndicator_(*o, fc, info)) return;

        const Color4f dropColor = o->dropColor_;
        const float dropBorderWidth = o->dropBorderWidth_;
        const float baseA = dropColor.a;
        if (baseA <= 0.0f) return;
        const float passiveBgA = std::min(0.45f, baseA * 0.75f);
        const float activeBgA = std::min(0.75f, baseA * 1.9f);
        const float passiveInkA = std::min(0.90f, baseA * 2.2f + 0.08f);
        const float activeInkA = std::min(1.00f, baseA * 3.0f + 0.20f);

        auto drawZone = [&](DockSide s, bool active) {
            float zx = 0, zy = 0, zw = 0, zh = 0;
            if (!o->dropZoneRectOf(nodeIdx, s, zx, zy, zw, zh)) return;

            Color4f bg = dropColor;
            bg.a = active ? activeBgA : passiveBgA;
            const float rad = o->dropRadiusSet_
                ? std::min(std::max(0.0f, o->dropRadius_), std::min(zw, zh) * 0.5f)
                : std::min(zw, zh) * 0.24f;

            if (active) {
                Color4f edge = dropColor;
                edge.a = activeInkA;
                const float borderW = o->dropBorderWidthSet_
                    ? std::max(0.0f, dropBorderWidth)
                    : std::max(1.5f, dropBorderWidth);
                drawutil::PaintBox(fc, zx, zy, zw, zh, rad, borderW, edge, bg);
            } else {
                drawutil::PaintRoundedRect(fc, zx, zy, zw, zh, rad, bg);
            }

            Color4f ink = dropColor;
            ink.a = active ? activeInkA : passiveInkA;

            if (s == DockSide::Center) {
                // Center glyph: outlined box = merge as tab; opposed arrows = swap panes.
                // A main (non-floating) dock swaps; external previews always come from a
                // floating window and therefore merge; a floating root merges too.
                const bool canMerge = o->extPreviewOn_ ? true : o->floatRoot_;
                if (canMerge) {
                    const float side = std::min(zw, zh) * 0.42f;
                    const float thick = std::max(1.5f, side * 0.14f);
                    const float r = std::max(1.0f, side * 0.16f);
                    const float ix = zx + (zw - side) * 0.5f;
                    const float iy = zy + (zh - side) * 0.5f;
                    const Color4f clear{ ink.r, ink.g, ink.b, 0.0f };
                    drawutil::PaintBox(fc, ix, iy, side, side, r, thick, ink, clear);
                } else {
                    PaintSwapGlyph(fc, zx + zw * 0.5f, zy + zh * 0.5f,
                        std::min(zw, zh) * 0.55f, ink);
                }
            } else {
                PaintArrowGlyph(fc, s, zx + zw * 0.5f, zy + zh * 0.5f,
                    std::min(zw, zh) * 0.52f, ink);
            }
        };

        // Draw the four edge arrows first, then the center square on top.
        const DockSide edges[4] = {
            DockSide::Left, DockSide::Right, DockSide::Top, DockSide::Bottom
        };
        for (DockSide s : edges)
            drawZone(s, s == activeSide);
        drawZone(DockSide::Center, activeSide == DockSide::Center);
    }

    void DockPanel::DropIndicator::ApplyTheme(const Theme& t) {
        dropColor_ = t.dockPanel.dropColor;
        dropBorderWidth_ = t.dockPanel.dropBorderWidth;
    }

    // =====================================================================
    //  Keyboard accessibility: focusable splitter handles
    // =====================================================================

    void DockPanel::SplitterHandle::Paint(FrameCollector& fc) const {
        const Theme& th = fc.GetTheme();
        if (!owner_ || !showsFocusRing(th)) return;
        if (nodeIdx_ < 0 || nodeIdx_ >= static_cast<int>(owner_->nodes_.size())) return;
        const Node& n = owner_->nodes_[static_cast<std::size_t>(nodeIdx_)];
        if (n.leaf || n.hw <= 0.0f || n.hh <= 0.0f) return;

        // Focus ring: outline the whole splitter track using the theme focusRing style.
        // At rest the track is invisible, so the ring doubles as the "keyboard focus is here" cue.
        Color4f c = FocusRingColor(th);
        if (c.a <= 0.0f) c = Color4f{ 0.35f, 0.55f, 0.95f, 0.9f };

        const float inset = 1.0f;
        const float w = n.hw - inset * 2.0f;
        const float h = n.hh - inset * 2.0f;
        if (w <= 0.0f || h <= 0.0f) return;
        const float rad = std::min(4.0f, std::min(w, h) * 0.5f);
        const Color4f clear{ c.r, c.g, c.b, 0.0f };
        drawutil::PaintBox(fc, n.hx + inset, n.hy + inset, w, h, rad,
            th.focusRing.width, c, clear);
    }

    bool DockPanel::SplitterHandle::OnKeyPress(KeyEvent& e) {
        if (!owner_) return false;
        return owner_->handleSplitterKey(nodeIdx_, e);
    }

    void DockPanel::syncSplitterHandles() {
        std::size_t splitCount = 0;
        for (const Node& n : nodes_) {
            if (!n.leaf) ++splitCount;
        }
        // New handles are appended after the panes: Tab visits them last and
        // their Paint (focus ring) runs over the pane cards.
        while (splitterHandles_.size() < splitCount) {
            SplitterHandle& h = AddChild(SplitterHandle(this));
            h.SetVisible(false);
            splitterHandles_.push_back(&h);
        }

        std::size_t used = 0;
        for (std::size_t i = 0; i < nodes_.size(); ++i) {
            const Node& n = nodes_[i];
            if (n.leaf) continue;
            SplitterHandle* h = splitterHandles_[used++];
            if (!h) continue;
            h->nodeIdx_ = static_cast<int>(i);
            const bool vis = n.hw > 0.5f && n.hh > 0.5f;
            h->SetVisible(vis);
            if (vis) {
                LayoutAccess::SetActualPosition(*h, n.hx, n.hy);
                // Actual size only (never the user-intent pref): this runs inside
                // DoLayout, and RestorePref on the next round must not fight it.
                LayoutAccess::SetActual(*h, std::max(1.0f, n.hw), std::max(1.0f, n.hh));
            }
        }
        // Extra handles left over from a deeper tree: hide (and drop focus via SetVisible).
        for (std::size_t k = used; k < splitterHandles_.size(); ++k) {
            if (SplitterHandle* h = splitterHandles_[k]) {
                h->nodeIdx_ = -1;
                h->SetVisible(false);
            }
        }
    }

    void DockPanel::focusSplitterHandle(int nodeIdx) {
        for (SplitterHandle* h : splitterHandles_) {
            if (h && h->nodeIdx_ == nodeIdx && h->isVisible()) {
                h->focusFromMouse();
                return;
            }
        }
    }

    bool DockPanel::handleSplitterKey(int nodeIdx, KeyEvent& e) {
        if (nodeIdx < 0 || nodeIdx >= static_cast<int>(nodes_.size())) return false;
        Node& n = nodes_[static_cast<std::size_t>(nodeIdx)];
        if (n.leaf) return false;

        const bool horiz = n.horizontal;
        bool absolute = false;
        float dir = 0.0f;
        float target = 0.0f;
        switch (e.key) {
        case Key::LeftArrow:  if (!horiz) return false; dir = -1.0f; break;
        case Key::RightArrow: if (!horiz) return false; dir = +1.0f; break;
        case Key::UpArrow:    if (horiz)  return false; dir = -1.0f; break;
        case Key::DownArrow:  if (horiz)  return false; dir = +1.0f; break;
        case Key::Home:       absolute = true; target = 0.0f; break;
        case Key::End:        absolute = true; target = 1.0f; break;
        default: return false;
        }

        // Same bounds layoutNode applies: keep both cells at least minPane*.
        const float avail = std::max(0.0f, (horiz ? n.aw : n.ah) - splitterW_);
        const float minAxis = horiz ? minPaneW_ : minPaneH_;
        float lo = 0.0f, hi = 1.0f;
        if (avail > 0.0f) {
            const float m = std::min(0.5f, minAxis / avail);
            lo = m;
            hi = 1.0f - m;
        }
        float ratio = n.ratio;
        if (absolute) {
            ratio = target;
        } else {
            const float step = hasModifier(e.modifiers, KeyboardModifiers::Shift)
                ? 0.10f : 0.02f;
            ratio += dir * step;
        }
        ratio = std::clamp(ratio, lo, hi);
        if (std::fabs(ratio - n.ratio) > 1e-6f) {
            n.ratio = ratio;
            Invalidate();
            RequestWindowRedraw();
        }
        e.accept();
        return true;
    }

    DockPanel::DockPanel() {
        AddChild(DropIndicator());

        ApplyTheme(Themes::Light());
    }

    DockPanel::~DockPanel() {
        // Always unregister (harmless for non-floats); a destroyed float must never stay in the registry.
        unregisterFloat(this);
        // Detach any live floats that point back at this dock so their destructors/tear-off
        // follow paths never touch an already-destroyed DockPanel. Float host links point at the
        // root main dock, but a float can still hold a transient floatDock_/preview reference.
        auto& reg = FloatRegistry();
        for (DockPanel* d : reg) {
            if (!d || d == this) continue;
            if (d->hostDock_ == this) d->hostDock_ = nullptr;
            if (d->floatDock_ == this) d->floatDock_ = nullptr;
            if (d->tearSource_ == this) d->tearSource_ = nullptr;
            if (d->extTargetDock_ == this) d->extTargetDock_ = nullptr;
        }
        if (hostDock_) {
            if (hostDock_->floatDock_ == this) hostDock_->floatDock_ = nullptr;
            if (hostDock_->tearSource_ == this) hostDock_->tearSource_ = nullptr;
            hostDock_ = nullptr;
        }
        if (tearSource_) {
            if (tearSource_->floatDock_ == this) tearSource_->floatDock_ = nullptr;
            tearSource_ = nullptr;
        }
        floatDock_ = nullptr;
        floatTitle_ = nullptr;
        floatWin_ = nullptr;
        extTargetDock_ = nullptr;
    }

    DockPanel* DockPanel::rootHostDock() const {
        DockPanel* d = const_cast<DockPanel*>(this);
        // hostDock_ chains end at the main-window dock (hostDock_ == nullptr). Bounded walk
        // guards against a malformed cycle instead of hanging.
        for (int i = 0; i < 64 && d && d->hostDock_ && d->hostDock_ != d; ++i)
            d = d->hostDock_;
        return d;
    }

    void DockPanel::registerFloat(DockPanel* dock) {
        if (!dock) return;
        auto& reg = FloatRegistry();
        if (std::find(reg.begin(), reg.end(), dock) == reg.end())
            reg.push_back(dock);
    }

    void DockPanel::unregisterFloat(DockPanel* dock) {
        auto& reg = FloatRegistry();
        reg.erase(std::remove(reg.begin(), reg.end(), dock), reg.end());
    }

    bool DockPanel::hasFloatingPane() const {
        const auto& reg = FloatRegistry();
        for (DockPanel* d : reg) {
            if (!d || d == this || d->hostDock_ != this) continue;
            if (d->floatRoot_ && d->floatWin_ && !d->floatWin_->IsClosed())
                return true;
        }
        return false;
    }

    // =====================================================================
    //  Layout persistence
    // =====================================================================

    void DockPanel::SetPaneKey(Widget& content, std::string key) {
        if (rejectIfMovedFrom(__func__)) return;
        if (DockPane* p = paneOf(&content)) {
            p->key_ = std::move(key);
            RequestWindowRedraw();
        }
    }

    const std::string& DockPanel::paneKey(const Widget& content) const {
        static const std::string kEmpty;
        DockPane* p = paneOf(&content);
        if (!p) return kEmpty;
        return p->key_.empty() ? p->title_ : p->key_;
    }

    std::string DockPanel::SaveLayout() const {
        std::function<Json(int)> dump = [&](int idx) -> Json {
            Json out(Json::Object{});
            if (idx < 0 || idx >= static_cast<int>(nodes_.size())) {
                out.set("type", "empty");
                return out;
            }
            const Node& n = nodes_[static_cast<std::size_t>(idx)];
            if (n.leaf) {
                out.set("type", "leaf");
                Json arr(Json::Array{});
                for (std::size_t i = 0; i < n.panes.size(); ++i) {
                    DockPane* p = n.panes[i];
                    if (!p) continue;
                    Json pj(Json::Object{});
                    // Effective identity: explicit key, or the title when unset.
                    pj.set("key", p->key_.empty() ? p->title_ : p->key_);
                    pj.set("title", p->title_);
                    pj.set("hidden", p->hidden_);
                    pj.set("active", static_cast<int>(i) == n.active);
                    arr.push_back(std::move(pj));
                }
                out.set("panes", std::move(arr));
            } else {
                out.set("type", "split");
                out.set("horizontal", n.horizontal);
                out.set("ratio", static_cast<double>(n.ratio));
                out.set("first", dump(n.first));
                out.set("second", dump(n.second));
            }
            return out;
        };

        Json doc(Json::Object{});
        doc.set("version", 1);
        doc.set("empty", root_ < 0);
        doc.set("tree", dump(root_));
        return doc.dump(2);
    }

    bool DockPanel::LoadLayout(const std::string& json) {
        Json doc;
        try {
            doc = Json::parse(json);
        } catch (const std::exception&) {
            return false;
        }
        if (!doc.isObject()) return false;
        const Json* tree = doc.find("tree");
        if (!tree || !tree->isObject()) return false;
        const Json* type = tree->find("type");
        if (!type || !type->isString()) return false;
        if (type->asString() == "empty") {
            // Only an empty dock can adopt an empty tree; existing panes would be lost.
            if (!panes_.empty()) return false;
            nodes_.clear();
            root_ = -1;
            syncSplitterHandles();
            Invalidate();
            RequestWindowRedraw();
            return true;
        }

        // Identity maps: explicit key / effective key, plus title fallback for
        // layouts saved before a key was assigned.
        std::unordered_map<std::string, DockPane*> byKey;
        std::unordered_map<std::string, DockPane*> byTitle;
        for (DockPane* p : panes_) {
            if (!p) continue;
            const std::string& eff = p->key_.empty() ? p->title_ : p->key_;
            byKey.emplace(eff, p);
            byTitle.emplace(p->title_, p);
        }

        std::vector<Node> built;
        built.reserve(nodes_.size() + 1);
        std::unordered_set<DockPane*> placed;
        bool ok = true;

        // Builds a fresh node table bottom-up. A leaf that matches no pane is
        // pruned (returns -1) and its parent collapses to the surviving child.
        std::function<int(const Json&, int)> build = [&](const Json& j, int depth) -> int {
            if (!ok) return -1;
            if (depth > 64 || !j.isObject()) { ok = false; return -1; }
            const Json* jt = j.find("type");
            if (!jt || !jt->isString()) { ok = false; return -1; }
            const std::string& t = jt->asString();

            if (t == "leaf") {
                const Json* arr = j.find("panes");
                if (!arr || !arr->isArray()) { ok = false; return -1; }
                Node n;
                n.leaf = true;
                int activePos = -1;
                for (const Json& pj : arr->asArray()) {
                    if (!pj.isObject()) { ok = false; return -1; }
                    DockPane* p = nullptr;
                    if (const Json* k = pj.find("key"); k && k->isString()) {
                        auto it = byKey.find(k->asString());
                        if (it != byKey.end()) p = it->second;
                    }
                    if (!p) {
                        if (const Json* ti = pj.find("title"); ti && ti->isString()) {
                            auto it = byTitle.find(ti->asString());
                            if (it != byTitle.end()) p = it->second;
                        }
                    }
                    if (!p) continue;                 // pane gone: skip
                    if (placed.count(p)) continue;    // duplicate entry: keep first
                    placed.insert(p);
                    if (const Json* h = pj.find("hidden"); h && h->isBool())
                        p->hidden_ = h->asBool();
                    n.panes.push_back(p);
                    if (const Json* a = pj.find("active"); a && a->isBool() && a->asBool())
                        activePos = static_cast<int>(n.panes.size()) - 1;
                }
                if (n.panes.empty()) return -1;
                n.active = (activePos >= 0) ? activePos : 0;
                built.push_back(std::move(n));
                return static_cast<int>(built.size()) - 1;
            }

            if (t == "split") {
                const Json* jf = j.find("first");
                const Json* js = j.find("second");
                if (!jf || !js) { ok = false; return -1; }
                const int a = build(*jf, depth + 1);
                if (!ok) return -1;
                const int b = build(*js, depth + 1);
                if (!ok) return -1;
                if (a < 0 && b < 0) return -1;
                if (a < 0) return b;
                if (b < 0) return a;
                Node n;
                n.leaf = false;
                if (const Json* h = j.find("horizontal"); h && h->isBool())
                    n.horizontal = h->asBool();
                if (const Json* r = j.find("ratio"); r && r->isNumber())
                    n.ratio = std::clamp(static_cast<float>(r->asDouble()), 0.0f, 1.0f);
                n.first = a;
                n.second = b;
                built.push_back(std::move(n));
                return static_cast<int>(built.size()) - 1;
            }

            ok = false;
            return -1;
        };

        const int newRoot = build(*tree, 0);
        if (!ok || newRoot < 0 || built.empty() || placed.empty())
            return false;

        // Panes this dock has but the JSON never mentioned (newly added since
        // the layout was saved): append them as tabs of the first leaf so no
        // widget is dropped from the tree.
        std::vector<DockPane*> leftovers;
        for (DockPane* p : panes_) {
            if (p && !placed.count(p)) leftovers.push_back(p);
        }
        if (!leftovers.empty()) {
            std::function<int(int)> firstLeaf = [&](int idx) -> int {
                const Node& n = built[static_cast<std::size_t>(idx)];
                if (n.leaf) return idx;
                const int l = firstLeaf(n.first);
                return l >= 0 ? l : firstLeaf(n.second);
            };
            const int li = firstLeaf(newRoot);
            if (li >= 0) {
                Node& leaf = built[static_cast<std::size_t>(li)];
                for (DockPane* p : leftovers) {
                    leaf.panes.push_back(p);
                    placed.insert(p);
                }
            }
        }

        nodes_.swap(built);
        root_ = newRoot;
        // Clear per-frame geometry and transient pending state; DoLayout refills it.
        for (Node& n : nodes_) {
            n.pending = false;
            n.pendingPx = 0.0f;
            n.pendingIsFirst = false;
            n.tabScroll = 0.0f;
            n.hx = n.hy = n.hw = n.hh = 0.0f;
            n.cx = n.cy = n.cw = n.ch = 0.0f;
            n.aw = n.ah = 0.0f;
        }
        // Node indices shifted: handles are rebound by the next syncSplitterHandles().
        for (SplitterHandle* h : splitterHandles_) {
            if (h) h->nodeIdx_ = -1;
        }

        syncAllLeaves();
        syncSplitterHandles();
        Invalidate();
        RequestWindowRedraw();
        notifyDockChanged();
        return true;
    }

    bool DockPanel::SaveLayoutToFile(const std::string& path) const {
        const std::string text = SaveLayout();
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        return out.good();
    }

    bool DockPanel::LoadLayoutFromFile(const std::string& path) {
        std::ifstream in(path, std::ios::binary);
        if (!in) return false;
        const std::string text((std::istreambuf_iterator<char>(in)),
            std::istreambuf_iterator<char>());
        if (in.bad()) return false;
        return LoadLayout(text);
    }

    DockPanel::DockPane* DockPanel::paneOf(const Widget* content) const {
        if (!content) return nullptr;
        for (DockPane* p : panes_) {
            if (p && p->content() == content) return p;
        }
        return nullptr;
    }

    Widget* DockPanel::paneAt(std::size_t index) const {
        if (index >= panes_.size()) return nullptr;
        return panes_[index] ? panes_[index]->content() : nullptr;
    }

    const std::string& DockPanel::paneTitleAt(std::size_t index) const {
        static const std::string kEmpty;
        if (index >= panes_.size() || !panes_[index]) return kEmpty;
        return panes_[index]->title();
    }

    void DockPanel::SetPaneTitle(Widget& content, std::string title) {
        if (rejectIfMovedFrom(__func__)) return;
        if (DockPane* p = paneOf(&content)) {
            p->SetTitle(std::move(title));
            RequestWindowRedraw();
        }
        RequestWindowRedraw();
    }

    const std::string& DockPanel::paneTitle(Widget& content) const {
        static const std::string kEmpty;
        if (DockPane* p = paneOf(&content)) return p->title();
        return kEmpty;
    }

    int DockPanel::indexOf(const Widget& content) const {
        for (std::size_t i = 0; i < panes_.size(); ++i) {
            if (panes_[i] && panes_[i]->content() == &content) return static_cast<int>(i);
        }
        return -1;
    }

    bool DockPanel::RemovePane(Widget& content) {
        DockPane* pane = paneOf(&content);
        if (!pane) return false;

        if (removePaneFromNodes(pane)) {
            compact();
            syncAllLeaves();
        }
        for (std::size_t i = 0; i < panes_.size(); ++i) {
            if (panes_[i] == pane) { panes_.erase(panes_.begin() + static_cast<std::ptrdiff_t>(i)); break; }
        }
        if (hoverTabPane_ == pane) { hoverTabPane_ = nullptr; hoverTabClose_ = false; }
        if (tabClosePress_ == pane) tabClosePress_ = nullptr;
        if (dropTargetPane_ == pane) { dropTargetPane_ = nullptr; dropTargetContent_ = nullptr; }
        if (dragPane_ == pane) { dragPane_ = nullptr; dragging_ = false; }
        DestroyWidget(*pane);

        Invalidate();
        notifyDockChanged();
        return true;
    }

    void DockPanel::ClearPanes() {
        if (rejectIfMovedFrom(__func__)) return;
        for (DockPane* p : panes_) {
            if (p) DestroyWidget(*p);
        }
        panes_.clear();
        nodes_.clear();
        root_ = -1;
        retiredPane_.reset();
        dragging_ = false;
        dragPane_ = nullptr;
        dropNode_ = -1;
        dropTargetPane_ = nullptr;
        dropTargetContent_ = nullptr;
        hoverTabPane_ = nullptr;
        hoverTabClose_ = false;
        tabClosePress_ = nullptr;
        tabDragCapture_ = false;
        Invalidate();
        notifyDockChanged();
    }

    void DockPanel::HidePane(Widget& content) {
        DockPane* p = paneOf(&content);
        if (!p || p->hidden_) return;
        p->hidden_ = true;
        if (floatRoot_) syncAllLeaves();
        else {
            const int leaf = findLeaf(p);
            if (leaf >= 0) syncLeaf(leaf);
        }
        Invalidate();
    }

    void DockPanel::ShowPane(Widget& content) {
        DockPane* p = paneOf(&content);
        if (!p || !p->hidden_) return;
        p->hidden_ = false;
        if (floatRoot_) {
            const int leaf = findLeaf(p);
            if (leaf >= 0) {
                const int pos = paneIndexInLeaf(nodes_[leaf], p);
                if (pos >= 0) nodes_[leaf].active = pos;
            }
            syncAllLeaves();
        } else {
            const int leaf = findLeaf(p);
            if (leaf >= 0) {
                const int pos = paneIndexInLeaf(nodes_[leaf], p);
                if (pos >= 0) nodes_[leaf].active = pos;
                syncLeaf(leaf);
            }
        }
        Invalidate();
    }

    bool DockPanel::isPaneVisible(const Widget& content) const {
        const DockPane* p = paneOf(&content);
        return p && !p->hidden_;
    }

    int DockPanel::newLeaf(DockPane* pane) {
        Node n;
        n.leaf = true;
        n.panes.push_back(pane);
        n.active = 0;
        nodes_.push_back(std::move(n));
        return static_cast<int>(nodes_.size()) - 1;
    }

    int DockPanel::newLeafWith(const std::vector<DockPane*>& panes, int active) {
        Node n;
        n.leaf = true;
        n.panes = panes;
        n.active = active;
        nodes_.push_back(std::move(n));
        return static_cast<int>(nodes_.size()) - 1;
    }

    int DockPanel::newSplit(bool horizontal, int first, int second, float ratio) {
        Node n;
        n.leaf = false;
        n.horizontal = horizontal;
        n.first = first;
        n.second = second;
        n.ratio = ratio;
        nodes_.push_back(n);
        return static_cast<int>(nodes_.size()) - 1;
    }

    bool DockPanel::leafHasPane(const Node& n, const DockPane* pane) const {
        if (!pane) return false;
        for (DockPane* p : n.panes) {
            if (p == pane) return true;
        }
        return false;
    }

    int DockPanel::paneIndexInLeaf(const Node& n, const DockPane* pane) const {
        if (!pane) return -1;
        for (std::size_t i = 0; i < n.panes.size(); ++i) {
            if (n.panes[i] == pane) return static_cast<int>(i);
        }
        return -1;
    }

    DockPanel::DockPane* DockPanel::activePaneOf(const Node& n) const {
        if (!n.leaf || n.panes.empty()) return nullptr;
        if (n.active >= 0 && n.active < static_cast<int>(n.panes.size())) {
            DockPane* p = n.panes[static_cast<std::size_t>(n.active)];
            if (p && !p->hidden_) return p;
        }
        for (DockPane* p : n.panes) {
            if (p && !p->hidden_) return p;
        }
        return nullptr;
    }

    int DockPanel::visiblePaneCount(const Node& n) const {
        int count = 0;
        for (DockPane* p : n.panes) {
            if (p && !p->hidden_) ++count;
        }
        return count;
    }

    bool DockPanel::removePaneFromNodes(DockPane* pane) {
        const int leaf = findLeaf(pane);
        if (leaf < 0) return false;
        Node& n = nodes_[leaf];
        const int pos = paneIndexInLeaf(n, pane);
        if (pos < 0) return false;
        n.panes.erase(n.panes.begin() + pos);
        if (n.panes.empty()) {
            n.active = 0;
        } else if (n.active == pos) {
            if (n.active >= static_cast<int>(n.panes.size()))
                n.active = static_cast<int>(n.panes.size()) - 1;
        } else if (n.active > pos) {
            --n.active;
        }
        return true;
    }

    void DockPanel::setActiveTab(int leafIdx, DockPane* pane) {
        if (leafIdx < 0 || leafIdx >= static_cast<int>(nodes_.size())) return;
        Node& n = nodes_[leafIdx];
        if (!n.leaf) return;
        const int pos = paneIndexInLeaf(n, pane);
        if (pos < 0) return;
        n.active = pos;
        if (!pane->hidden_) {
            clampTabScroll(n);
            syncLeaf(leafIdx);
        }
        Invalidate();
        RequestWindowRedraw();
    }

    void DockPanel::syncLeaf(int idx) {
        if (idx < 0 || idx >= static_cast<int>(nodes_.size())) return;
        Node& n = nodes_[idx];
        if (!n.leaf || n.panes.empty()) return;

        if (n.active < 0 || n.active >= static_cast<int>(n.panes.size())) n.active = 0;

        DockPane* active = nullptr;
        if (n.panes[static_cast<std::size_t>(n.active)] &&
            !n.panes[static_cast<std::size_t>(n.active)]->hidden_) {
            active = n.panes[static_cast<std::size_t>(n.active)];
        } else {
            for (std::size_t i = 0; i < n.panes.size(); ++i) {
                DockPane* p = n.panes[i];
                if (p && !p->hidden_) {
                    n.active = static_cast<int>(i);
                    active = p;
                    break;
                }
            }
        }

        const bool grouped = visiblePaneCount(n) > 1;
        // A floating window's own title bar already provides the title and window
        // controls, so inline pane title bars inside a float root are always hidden.
        const bool showTitleBar = !grouped && titleBarHeight_ > 0.0f && !floatRoot_;
        for (DockPane* p : n.panes) {
            if (!p) continue;
            const bool show = (p == active);
            p->SetVisible(show);
            p->setTitleBarVisible(showTitleBar);
        }
        if (floatRoot_) updateFloatTitle();
    }

    void DockPanel::syncAllLeaves() {
        for (int i = 0; i < static_cast<int>(nodes_.size()); ++i) {
            if (nodes_[i].leaf) syncLeaf(i);
        }
    }

    void DockPanel::updateFloatTitle() {
        if (!floatRoot_ || !floatTitle_) return;
        std::string t;
        for (const Node& n : nodes_) {
            if (!n.leaf) continue;
            if (DockPane* p = activePaneOf(n)) { t = p->title(); break; }
        }
        if (t.empty()) {
            for (DockPane* p : panes_) {
                if (p && !p->hidden_) { t = p->title(); break; }
            }
        }
        if (t.empty() && !panes_.empty() && panes_.front()) t = panes_.front()->title();
        if (t == floatTitleText_) return;
        floatTitleText_ = t;
        floatTitle_->SetTitle(t);
        if (floatWin_) floatWin_->SetTitle(t);
    }

    int DockPanel::findLeaf(const DockPane* pane) const {
        if (!pane) return -1;
        for (std::size_t i = 0; i < nodes_.size(); ++i) {
            if (nodes_[i].leaf && leafHasPane(nodes_[i], pane)) return static_cast<int>(i);
        }
        return -1;
    }

    bool DockPanel::subtreeVisible(int idx) const {
        if (idx < 0 || idx >= static_cast<int>(nodes_.size())) return false;
        const Node& n = nodes_[idx];
        if (n.leaf) return visiblePaneCount(n) > 0;
        return subtreeVisible(n.first) || subtreeVisible(n.second);
    }

    void DockPanel::compact() {
        std::vector<Node> out;
        out.reserve(nodes_.size());

        std::function<int(int)> visit = [&](int idx) -> int {
            if (idx < 0 || idx >= static_cast<int>(nodes_.size())) return -1;
            Node n = nodes_[idx];
            if (n.leaf) {
                n.panes.erase(std::remove(n.panes.begin(), n.panes.end(), nullptr), n.panes.end());
                if (n.panes.empty()) return -1;
                if (n.active < 0 || n.active >= static_cast<int>(n.panes.size()))
                    n.active = 0;
                n.first = n.second = -1;
                out.push_back(std::move(n));
                return static_cast<int>(out.size()) - 1;
            }
            const int a = visit(n.first);
            const int b = visit(n.second);
            if (a < 0 && b < 0) return -1;
            if (a < 0) return b;
            if (b < 0) return a;
            n.first = a;
            n.second = b;
            out.push_back(n);
            return static_cast<int>(out.size()) - 1;
        };

        root_ = visit(root_);
        nodes_.swap(out);
    }

    void DockPanel::attachPane(DockPane* pane, DockSide side) {
        if (!pane) return;
        const bool empty = (root_ < 0);
        if (!empty && side == DockSide::Center) side = DockSide::Right;

        const int leaf = newLeaf(pane);
        if (empty) {
            root_ = leaf;
            syncAllLeaves();
            Invalidate();
            notifyDockChanged();
            return;
        }

        const bool horizontal = (side == DockSide::Left || side == DockSide::Right);
        const bool newFirst = (side == DockSide::Left || side == DockSide::Top);
        const int idx = newSplit(horizontal,
            newFirst ? leaf : root_,
            newFirst ? root_ : leaf,
            0.5f);

        nodes_[idx].pending = true;
        nodes_[idx].pendingIsFirst = newFirst;
        nodes_[idx].pendingPx = defaultDockSize_;

        root_ = idx;
        syncAllLeaves();
        Invalidate();
        notifyDockChanged();
    }

    void DockPanel::notifyDockChanged() {
        if (onDockChanged_) onDockChanged_(*this);
    }

    bool DockPanel::Dock(Widget& content, DockSide side) {
        DockPane* pane = paneOf(&content);
        if (!pane) return false;
        if (panes_.size() <= 1) return false;

        if (findLeaf(pane) >= 0) {
            removePaneFromNodes(pane);
            compact();
        }
        pane->hidden_ = false;
        attachPane(pane, side);
        return true;
    }

    bool DockPanel::Dock(Widget& content, Widget& target, DockSide side) {
        DockPane* a = paneOf(&content);
        DockPane* b = paneOf(&target);
        if (!a || !b || a == b) return false;
        if (b->hidden_) return false;
        // Main dock Center keeps the original swap semantics; a floating dock may merge tabs.
        return restructure(a, b, side, floatRoot_);
    }

    bool DockPanel::restructure(DockPane* dragged, DockPane* target, DockSide side, bool allowMerge) {
        if (!dragged || !target || dragged == target) return false;
        const int aLeaf = findLeaf(dragged);
        const int bLeaf = findLeaf(target);
        if (aLeaf < 0 || bLeaf < 0) return false;

        dragged->hidden_ = false;

        if (side == DockSide::Center) {
            if (aLeaf == bLeaf) {
                setActiveTab(aLeaf, dragged);
                return true;
            }
            if (!allowMerge) {
                // Main dock semantics: swap the dragged pane with the target pane in place.
                Node& na = nodes_[aLeaf];
                Node& nb = nodes_[bLeaf];
                const int ap = paneIndexInLeaf(na, dragged);
                const int bp = paneIndexInLeaf(nb, target);
                if (ap < 0 || bp < 0) return false;
                std::swap(na.panes[static_cast<std::size_t>(ap)],
                          nb.panes[static_cast<std::size_t>(bp)]);
                syncAllLeaves();
                Invalidate();
                notifyDockChanged();
                return true;
            }
            removePaneFromNodes(dragged);
            compact();

            const int ti = findLeaf(target);
            if (ti < 0) {
                // Target disappeared (defensive): re-attach the dragged pane as a leaf.
                const int dl = newLeaf(dragged);
                root_ = dl;
                syncAllLeaves();
                Invalidate();
                notifyDockChanged();
                return true;
            }
            Node& tn = nodes_[ti];
            tn.panes.push_back(dragged);
            tn.active = static_cast<int>(tn.panes.size()) - 1;
            syncAllLeaves();
            Invalidate();
            notifyDockChanged();
            return true;
        }

        // Split docking: detach the dragged pane, then wrap the target cell (including its
        // whole tab group) into a new split with a fresh leaf for the dragged pane.
        removePaneFromNodes(dragged);
        compact();

        const int ti = findLeaf(target);
        if (ti < 0) {
            const int dl = newLeaf(dragged);
            root_ = dl;
            syncAllLeaves();
            Invalidate();
            notifyDockChanged();
            return true;
        }

        const bool horizontal = (side == DockSide::Left || side == DockSide::Right);
        const bool draggedFirst = (side == DockSide::Left || side == DockSide::Top);

        const Node targetLeafCopy = nodes_[ti];
        const int targetLeaf = newLeafWith(targetLeafCopy.panes, targetLeafCopy.active);
        const int draggedLeaf = newLeaf(dragged);

        Node split;
        split.leaf = false;
        split.horizontal = horizontal;
        split.ratio = 0.5f;
        split.first = draggedFirst ? draggedLeaf : targetLeaf;
        split.second = draggedFirst ? targetLeaf : draggedLeaf;
        nodes_[ti] = split;

        syncAllLeaves();
        Invalidate();
        notifyDockChanged();
        return true;
    }

    float DockPanel::hintNode(int idx, bool alongWidth) const {
        if (idx < 0 || idx >= static_cast<int>(nodes_.size())) return 0.0f;
        const Node& n = nodes_[idx];
        if (n.leaf) {
            DockPane* p = activePaneOf(n);
            if (!p) return 0.0f;
            if (alongWidth) return p->hintWidth();
            const float strip = (visiblePaneCount(n) > 1) ? tabStripHeight() : 0.0f;
            return p->hintHeight() + strip;
        }
        const float a = hintNode(n.first, alongWidth);
        const float b = hintNode(n.second, alongWidth);
        if (n.horizontal == alongWidth) return a + splitterW_ + b;
        return std::max(a, b);
    }

    float DockPanel::hintWidth() const {
        if (prefWidth() > 0.0f) return prefWidth();
        if (root_ < 0) return 0.0f;
        return hintNode(root_, true) + padding().left + padding().right;
    }

    float DockPanel::hintHeight() const {
        if (prefHeight() > 0.0f) return prefHeight();
        if (root_ < 0) return 0.0f;
        return hintNode(root_, false) + padding().top + padding().bottom;
    }

    void DockPanel::layoutNode(int idx, float x, float y, float w, float h) {
        if (idx < 0 || idx >= static_cast<int>(nodes_.size())) return;
        Node& n = nodes_[idx];

        n.aw = w;
        n.ah = h;

        if (n.leaf) {
            n.cx = x; n.cy = y; n.cw = w; n.ch = h;
            clampTabScroll(n);
            DockPane* active = activePaneOf(n);
            if (active) {
                const float strip = (visiblePaneCount(n) > 1) ? tabStripHeight() : 0.0f;
                const float top = y + strip;
                const float availH = std::max(0.0f, h - strip);
                LayoutAccess::SetActualPosition(*active, x, top);
                LayoutAccess::SetActual(*active, std::max(0.0f, w), availH);
            }
            return;
        }

        const bool visA = subtreeVisible(n.first);
        const bool visB = subtreeVisible(n.second);

        if (!visA || !visB) {
            n.hx = n.hy = n.hw = n.hh = 0.0f;
            layoutNode(visA ? n.first : n.second, x, y, w, h);
            return;
        }

        const float axisLen = n.horizontal ? w : h;
        const float avail = std::max(0.0f, axisLen - splitterW_);

        if (n.pending) {
            n.pending = false;
            const float minAxis = n.horizontal ? minPaneW_ : minPaneH_;
            const float px = std::clamp(n.pendingPx, 0.0f,
                std::max(0.0f, avail - minAxis));
            const float firstLen = n.pendingIsFirst ? px : (avail - px);
            n.ratio = (avail > 0.0f) ? (firstLen / avail) : 0.5f;
        }

        const float minAxis = n.horizontal ? minPaneW_ : minPaneH_;
        const float lo = std::min(minAxis, avail);
        const float hi = std::max(lo, avail - minAxis);
        const float firstLen = std::clamp(n.ratio * avail, lo, hi);
        const float secondLen = std::max(0.0f, avail - firstLen);

        if (n.horizontal) {
            n.hx = x + firstLen; n.hy = y; n.hw = splitterW_; n.hh = h;
            layoutNode(n.first, x, y, firstLen, h);
            layoutNode(n.second, x + firstLen + splitterW_, y, secondLen, h);
        }
        else {
            n.hx = x; n.hy = y + firstLen; n.hw = w; n.hh = splitterW_;
            layoutNode(n.first, x, y, w, firstLen);
            layoutNode(n.second, x, y + firstLen + splitterW_, w, secondLen);
        }
    }

    void DockPanel::DoLayout() {
        const std::vector<Widget*> kids = children();
        if (!childrenPrefsRestoredThisRound()) {
            for (Widget* c : kids) {
                if (c) LayoutAccess::RestorePref(*c);
            }
        }

        const float cx = contentLeft();
        const float cy = contentTop();
        const float cw = contentAvailableW();
        const float ch = contentAvailableH();

        if (root_ < 0) {
            for (DockPane* p : panes_) {
                if (!p) continue;
                LayoutAccess::SetActualPosition(*p, cx, cy);
                LayoutAccess::SetActual(*p, 0.0f, 0.0f);
            }
            syncSplitterHandles();
            return;
        }
        layoutNode(root_, cx, cy, cw, ch);
        syncSplitterHandles();
    }

    float DockPanel::tabStripHeight() const {
        return std::max(18.0f, titleBarHeight_);
    }

    DockPanel::TabMetrics DockPanel::tabMetrics(const Node& n) const {
        TabMetrics m;
        if (!n.leaf || n.cw <= 0.0f) return m;
        float contentW = 0.0f;
        int visible = 0;
        for (DockPane* p : n.panes) {
            if (!p || p->hidden_) continue;
            ++visible;
            contentW += TabNaturalWidth(p->title());
        }
        if (visible <= 1) return m;
        m.contentW = contentW;
        m.overflow = contentW > n.cw + 0.5f;
        if (!m.overflow) {
            m.viewX = n.cx;
            m.viewW = n.cw;
            return m;
        }
        // Reserve arrow buttons only when the cell is wide enough to leave a usable strip.
        if (n.cw >= kTabArrowW * 2.0f + 48.0f) {
            m.arrows = true;
            m.arrowW = kTabArrowW;
            m.viewX = n.cx + kTabArrowW;
            m.viewW = std::max(0.0f, n.cw - kTabArrowW * 2.0f);
        } else {
            m.arrows = false;
            m.arrowW = 0.0f;
            m.viewX = n.cx;
            m.viewW = n.cw;
        }
        return m;
    }

    void DockPanel::clampTabScroll(Node& n) const {
        if (!n.leaf || n.cw <= 0.0f) { n.tabScroll = 0.0f; return; }
        const TabMetrics m = tabMetrics(n);
        if (!m.overflow || m.viewW <= 0.0f) { n.tabScroll = 0.0f; return; }
        const float maxScroll = std::max(0.0f, m.contentW - m.viewW);
        n.tabScroll = std::clamp(n.tabScroll, 0.0f, maxScroll);

        // Keep the active tab fully visible after resizes / tab switches.
        DockPane* active = activePaneOf(n);
        if (!active) return;
        float ax0 = 0.0f, ax1 = 0.0f, x = 0.0f;
        bool found = false;
        for (DockPane* p : n.panes) {
            if (!p || p->hidden_) continue;
            const float w = TabNaturalWidth(p->title());
            if (p == active) { ax0 = x; ax1 = x + w; found = true; break; }
            x += w;
        }
        if (!found) return;
        const float pad = 6.0f;
        if (ax0 - pad < n.tabScroll)
            n.tabScroll = std::max(0.0f, ax0 - pad);
        else if (ax1 + pad > n.tabScroll + m.viewW)
            n.tabScroll = std::min(maxScroll, std::max(0.0f, ax1 + pad - m.viewW));
    }

    void DockPanel::buildTabSlots(const Node& n, std::vector<TabSlot>& out) const {
        out.clear();
        if (!n.leaf || n.cw <= 0.0f || n.ch <= 0.0f) return;
        const TabMetrics m = tabMetrics(n);
        if (m.contentW <= 0.0f || m.viewW <= 0.0f) return;

        const float stripH = std::min(tabStripHeight(), n.ch);
        const DockPane* active = activePaneOf(n);
        const float maxScroll = std::max(0.0f, m.contentW - m.viewW);
        const float scroll = std::clamp(n.tabScroll, 0.0f, maxScroll);
        float cursor = m.viewX - scroll;

        for (DockPane* p : n.panes) {
            if (!p || p->hidden_) continue;
            const float w = TabNaturalWidth(p->title());
            if (w <= 0.0f) continue;

            TabSlot slot;
            slot.pane = p;
            slot.x = cursor;
            slot.y = n.cy;
            slot.w = w;
            slot.h = stripH;
            slot.active = (p == active);
            slot.closeW = slot.active ? std::min(kTabCloseW, w * 0.4f) : 0.0f;
            slot.closeX = cursor + w - slot.closeW;
            out.push_back(slot);
            cursor += w;
        }
    }

    bool DockPanel::tabAt(float px, float py, DockPane*& pane, bool& onClose) const {
        pane = nullptr;
        onClose = false;
        for (const Node& n : nodes_) {
            if (!n.leaf || n.cw <= 0.0f || n.ch <= 0.0f) continue;
            if (visiblePaneCount(n) <= 1) continue;
            if (px < n.cx || px >= n.cx + n.cw || py < n.cy || py >= n.cy + n.ch) continue;

            const TabMetrics m = tabMetrics(n);
            if (px < m.viewX || px >= m.viewX + m.viewW) continue;
            const float stripH = std::min(tabStripHeight(), n.ch);
            if (py >= n.cy + stripH) continue;

            std::vector<TabSlot> slots;
            buildTabSlots(n, slots);
            for (const TabSlot& slot : slots) {
                if (px >= slot.x && px < slot.x + slot.w &&
                    py >= slot.y && py < slot.y + slot.h) {
                    pane = slot.pane;
                    onClose = slot.active && slot.closeW > 0.0f &&
                        px >= slot.closeX && px < slot.x + slot.w;
                    return pane != nullptr;
                }
            }
        }
        return false;
    }

    bool DockPanel::tabScrollArrowAt(float px, float py, int& leafIdx, bool& left) const {
        leafIdx = -1;
        left = false;
        for (std::size_t i = 0; i < nodes_.size(); ++i) {
            const Node& n = nodes_[i];
            if (!n.leaf || n.cw <= 0.0f || n.ch <= 0.0f) continue;
            if (visiblePaneCount(n) <= 1) continue;
            const TabMetrics m = tabMetrics(n);
            if (!m.arrows) continue;
            const float stripH = std::min(tabStripHeight(), n.ch);
            if (py < n.cy || py >= n.cy + stripH) continue;
            if (px >= n.cx && px < n.cx + m.arrowW) {
                leafIdx = static_cast<int>(i);
                left = true;
                return true;
            }
            if (px >= n.cx + n.cw - m.arrowW && px < n.cx + n.cw) {
                leafIdx = static_cast<int>(i);
                left = false;
                return true;
            }
        }
        return false;
    }

    void DockPanel::scrollTabs(int leafIdx, float delta) {
        if (leafIdx < 0 || leafIdx >= static_cast<int>(nodes_.size())) return;
        Node& n = nodes_[leafIdx];
        if (!n.leaf) return;
        const TabMetrics m = tabMetrics(n);
        if (!m.overflow || m.viewW <= 0.0f) return;
        const float maxScroll = std::max(0.0f, m.contentW - m.viewW);
        const float before = n.tabScroll;
        n.tabScroll = std::clamp(n.tabScroll + delta, 0.0f, maxScroll);
        if (std::fabs(n.tabScroll - before) > 0.01f) {
            Invalidate();
            RequestWindowRedraw();
        }
    }

    void DockPanel::Paint(FrameCollector& fc) const {
        const float px = x(), py = y(), pw = width(), ph = height();
        if (pw <= 0.0f || ph <= 0.0f) return;

        drawutil::PaintBox(fc, px, py, pw, ph, containerRadius_,
            containerBorderW_, containerBorder_, containerBg_);

        // Multi-pane cells: draw the clickable tab strip above the active pane.
        for (const Node& n : nodes_) {
            if (!n.leaf || n.cw <= 0.0f || n.ch <= 0.0f) continue;
            if (visiblePaneCount(n) <= 1) continue;
            std::vector<TabSlot> slots;
            buildTabSlots(n, slots);
            if (slots.empty()) continue;

            const float stripH = std::min(tabStripHeight(), n.ch);
            const TabMetrics tm = tabMetrics(n);
            drawutil::PaintRoundedRect(fc, n.cx, n.cy, n.cw, stripH, 0.0f,
                style_.titleBarColor);

            if (style_.borderColor.a > 0.0f && style_.titleBarDivider > 0.0f) {
                Color4f line = style_.borderColor;
                line.a *= std::clamp(style_.titleBarDivider, 0.0f, 1.0f);
                drawutil::PaintHLine(fc, n.cx, n.cy + stripH - 1.0f, n.cw, 1.0f, line);
            }

            fc.PushClip(n.cx, n.cy, n.cw, stripH);
            for (const TabSlot& slot : slots) {
                if (slot.active) {
                    drawutil::PaintRoundedRect(fc, slot.x, slot.y, slot.w, slot.h,
                        0.0f, style_.paneBackground);
                    if (handleActiveColor_.a > 0.0f) {
                        drawutil::PaintHLine(fc, slot.x, slot.y, slot.w, 2.0f,
                            handleActiveColor_);
                    }
                } else if (hoverTabPane_ == slot.pane) {
                    Color4f hov = style_.paneBackground;
                    hov.a *= 0.5f;
                    drawutil::PaintRoundedRect(fc, slot.x, slot.y, slot.w, slot.h,
                        0.0f, hov);
                }

                const bool closeHot = slot.active && hoverTabPane_ == slot.pane &&
                    hoverTabClose_ && slot.closeW > 0.0f;
                if (closeHot) {
                    Color4f hl = style_.closeHoverColor;
                    hl.a = 0.16f;
                    const float cs = std::min(slot.closeW, slot.h) * 0.72f;
                    drawutil::PaintRoundedRect(fc,
                        slot.closeX + (slot.closeW - cs) * 0.5f,
                        slot.y + (slot.h - cs) * 0.5f, cs, cs, 3.0f, hl);
                }

                const float rightPad = slot.active ? (slot.closeW + 4.0f) : kTabPadX;
                const float avail = std::max(0.0f, slot.w - kTabPadX - rightPad);
                if (avail > 0.0f && !slot.pane->title().empty()) {
                    TextMetrics tm = fc.MeasureText(slot.pane->title(), style_.title.font);
                    std::string shown = slot.pane->title();
                    if (tm.width > avail) {
                        shown = drawutil::Ellipsize(fc, slot.pane->title(),
                            style_.title.font, avail);
                        tm = fc.MeasureText(shown, style_.title.font);
                    }
                    if (tm.width > 0.0f) {
                        Color4f fg = style_.title.colors.get(WidgetState::Normal).text;
                        if (!slot.active) fg.a *= 0.72f;
                        const float ty = slot.y + (slot.h - tm.height) * 0.5f;
                        fc.AddText(shown, style_.title.font,
                            slot.x + kTabPadX, ty + tm.ascent, fg);
                    }
                }

                if (slot.active && slot.closeW > 0.0f) {
                    const float ccx = slot.closeX + slot.closeW * 0.5f;
                    const float ccy = slot.y + slot.h * 0.5f;
                    const float arm = std::min(4.0f, slot.h * 0.17f);
                    Color4f c = closeHot ? style_.closeHoverColor : style_.closeColor;
                    if (c.a <= 0.0f) c = style_.title.colors.get(WidgetState::Normal).text;
                    drawutil::PaintThickSegment(fc, ccx - arm, ccy - arm,
                        ccx + arm, ccy + arm, 1.5f, c);
                    drawutil::PaintThickSegment(fc, ccx + arm, ccy - arm,
                        ccx - arm, ccy + arm, 1.5f, c);
                }
            }
            fc.PopClip();

            if (tm.arrows) {
                const float maxScroll = std::max(0.0f, tm.contentW - tm.viewW);
                const float sc = std::clamp(n.tabScroll, 0.0f, maxScroll);
                Color4f ink = style_.title.colors.get(WidgetState::Normal).text;
                if (ink.a <= 0.0f) ink = handleActiveColor_;
                const float ay = n.cy + stripH * 0.5f;
                auto drawArrowBtn = [&](bool left, bool enabled) {
                    const float bx = left ? n.cx : n.cx + n.cw - tm.arrowW;
                    if (enabled) {
                        Color4f bg = style_.paneBackground;
                        bg.a *= 0.45f;
                        if (bg.a > 0.0f) {
                            drawutil::PaintRoundedRect(fc, bx, n.cy, tm.arrowW, stripH,
                                0.0f, bg);
                        }
                    }
                    Color4f c = ink;
                    if (!enabled) c.a *= 0.28f;
                    const float size = std::min(tm.arrowW, stripH) * 0.42f;
                    PaintArrowGlyph(fc, left ? DockSide::Left : DockSide::Right,
                        bx + tm.arrowW * 0.5f, ay, size, c);
                };
                drawArrowBtn(true, sc > 0.5f);
                drawArrowBtn(false, sc < maxScroll - 0.5f);
            }
        }

        const float autoThick = std::clamp(splitterW_ * 0.45f, 2.0f, 4.0f);
        for (std::size_t i = 0; i < nodes_.size(); ++i) {
            const Node& n = nodes_[i];
            if (n.leaf || n.hw <= 0.0f || n.hh <= 0.0f) continue;

            const bool active = (splitDragging_ && splitNode_ == static_cast<int>(i));
            const bool hover = (!splitDragging_ && hoverSplitNode_ == static_cast<int>(i));
            bool keyboardFocus = false;
            for (SplitterHandle* h : splitterHandles_) {
                if (h && h->showsFocusRing(fc.GetTheme()) && h->nodeIdx_ == static_cast<int>(i)) {
                    keyboardFocus = true;
                    break;
                }
            }
            if (!active && !hover && !keyboardFocus && !handleAlwaysVisible_) continue;

            Color4f c = (active || hover || keyboardFocus) ? handleActiveColor_ : handleColor_;
            if (!active && hover && !keyboardFocus) c.a *= 0.55f;
            if (c.a <= 0.0f) continue;

            const float base = (handleThickness_ > 0.0f) ? handleThickness_ : autoThick;
            const float thick = std::max(1.0f,
                std::min(base * (active ? 1.25f : 1.0f), std::min(n.hw, n.hh)));
            const float rr = std::min(handleRadius_, thick * 0.5f);

            if (n.horizontal) {
                const float inset = std::min(n.hh * 0.5f - thick, 8.0f);
                const float gx = n.hx + (n.hw - thick) * 0.5f;
                const float gh = std::max(thick, n.hh - std::max(0.0f, inset) * 2.0f);
                drawutil::PaintRoundedRect(fc, gx, n.hy + std::max(0.0f, inset),
                    thick, gh, rr, c);
            } else {
                const float inset = std::min(n.hw * 0.5f - thick, 8.0f);
                const float gy = n.hy + (n.hh - thick) * 0.5f;
                const float gw = std::max(thick, n.hw - std::max(0.0f, inset) * 2.0f);
                drawutil::PaintRoundedRect(fc, n.hx + std::max(0.0f, inset),
                    gy, gw, thick, rr, c);
            }
        }

        if (floatRoot_) {
            constexpr float kGrip = 13.0f;
            const float gx = px + pw - 4.5f;
            const float gy = py + ph - 4.5f;
            Color4f gc = handleActiveColor_;
            if (gc.a <= 0.0f) gc = handleColor_;
            gc.a *= 1.5f;
            for (int i = 0; i < 3; ++i) {
                const float o = 4.5f * static_cast<float>(i);
                drawutil::PaintThickSegment(fc,
                    gx - kGrip + o, gy, gx, gy - kGrip + o, 1.6f, gc);
            }
        }
    }

    void DockPanel::ApplyTheme(const Theme& t) {
        style_ = t.dockPanel;
        const DockPanelStyle& s = style_;

        containerBg_ = s.background;
        containerBorder_ = s.borderColor;
        containerBorderW_ = s.borderWidth;
        containerRadius_ = s.radius;
        handleColor_ = s.handleColor;
        handleActiveColor_ = s.handleActiveColor;
        handleRadius_ = s.handleRadius;

        if (!titleBarSet_)
            titleBarHeight_ = (s.titleBarHeight > 0.0f) ? s.titleBarHeight : kFallbackTitleH;
        if (!minPaneSet_) {
            minPaneW_ = (s.minPaneWidth > 0.0f) ? s.minPaneWidth : kFallbackMinW;
            minPaneH_ = (s.minPaneHeight > 0.0f) ? s.minPaneHeight : kFallbackMinH;
        }

        if (!paneRadiusSet_) paneRadius_ = std::max(0.0f, s.paneRadius);
        if (!paneBorderSet_) {
            paneBorderW_ = std::max(0.0f, s.paneBorderWidth);
            paneBorderC_ = s.paneBorderColor;
        }
        if (!handleThicknessSet_) handleThickness_ = std::max(0.0f, s.handleThickness);
        if (!handleVisibleSet_) handleAlwaysVisible_ = s.handleAlwaysVisible;
        if (!dropColorSet_) dropColor_ = s.dropColor;
        if (!dropBorderWidthSet_) dropBorderWidth_ = std::max(0.0f, s.dropBorderWidth);

        const std::vector<Widget*> kids = children();
        for (Widget* c : kids) {
            if (c) c->ApplyTheme(t);
        }

        Invalidate();
    }

    void DockPanel::SetTitleBarHeight(float h) {
        if (rejectIfMovedFrom(__func__)) return;
        titleBarSet_ = true;
        titleBarHeight_ = std::max(0.0f, h);
        for (DockPane* p : panes_) {
            if (p) p->setStyle(style_, titleBarHeight_);
        }
        Invalidate();
        RequestWindowRedraw();
    }

    void DockPanel::SetSplitterWidth(float w) {
        if (rejectIfMovedFrom(__func__)) return;
        splitterWSet_ = true;
        splitterW_ = std::max(0.0f, w);
        Invalidate();
        RequestWindowRedraw();
    }

    void DockPanel::SetPaneMinSize(float minW, float minH) {
        if (rejectIfMovedFrom(__func__)) return;
        minPaneSet_ = true;
        minPaneW_ = std::max(0.0f, minW);
        minPaneH_ = std::max(0.0f, minH);
        Invalidate();
        RequestWindowRedraw();
    }

    void DockPanel::SetDefaultDockSize(float px) {
        if (rejectIfMovedFrom(__func__)) return;
        dockSizeSet_ = true;
        defaultDockSize_ = std::max(0.0f, px);
        RequestWindowRedraw();
    }

    void DockPanel::SetPaneRadius(float r) {
        if (rejectIfMovedFrom(__func__)) return;
        paneRadiusSet_ = true;
        paneRadius_ = std::max(0.0f, r);
        for (DockPane* p : panes_) {
            if (p) p->setStyle(style_, titleBarHeight_);
        }
        RequestWindowRedraw();
    }

    void DockPanel::SetPaneBorder(float width, const Color4f& color) {
        if (rejectIfMovedFrom(__func__)) return;
        paneBorderSet_ = true;
        paneBorderW_ = std::max(0.0f, width);
        paneBorderC_ = color;
        for (DockPane* p : panes_) {
            if (p) p->setStyle(style_, titleBarHeight_);
        }
        RequestWindowRedraw();
    }

    void DockPanel::SetHandleAlwaysVisible(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        handleVisibleSet_ = true;
        handleAlwaysVisible_ = on;
        RequestWindowRedraw();
    }

    void DockPanel::SetHandleThickness(float px) {
        if (rejectIfMovedFrom(__func__)) return;
        handleThicknessSet_ = true;
        handleThickness_ = std::max(0.0f, px);
        RequestWindowRedraw();
    }

    void DockPanel::SetDropIndicatorColor(const Color4f& color) {
        if (rejectIfMovedFrom(__func__)) return;
        dropColorSet_ = true;
        dropColor_ = color;
        RequestWindowRedraw();
    }

    void DockPanel::SetDropIndicatorBorderWidth(float width) {
        if (rejectIfMovedFrom(__func__)) return;
        dropBorderWidthSet_ = true;
        dropBorderWidth_ = std::max(0.0f, width);
        RequestWindowRedraw();
    }

    void DockPanel::SetDropIndicatorRadius(float radius) {
        if (rejectIfMovedFrom(__func__)) return;
        dropRadiusSet_ = true;
        dropRadius_ = radius;   // negative restores the automatic radius
        RequestWindowRedraw();
    }

    void DockPanel::SetOnDrawDropIndicator(DrawDropIndicator cb) {
        if (rejectIfMovedFrom(__func__)) return;
        onDrawDropIndicator_ = std::move(cb);
        RequestWindowRedraw();
    }

    int DockPanel::hitSplitter(float px, float py, float* rx, float* ry,
        float* rw, float* rh) const {
        for (std::size_t i = 0; i < nodes_.size(); ++i) {
            const Node& n = nodes_[i];
            if (n.leaf || n.hw <= 0.0f || n.hh <= 0.0f) continue;
            if (px >= n.hx - kHitSlop && px < n.hx + n.hw + kHitSlop &&
                py >= n.hy - kHitSlop && py < n.hy + n.hh + kHitSlop) {
                if (rx) *rx = n.hx;
                if (ry) *ry = n.hy;
                if (rw) *rw = n.hw;
                if (rh) *rh = n.hh;
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    void DockPanel::applySplitterDrag(float px, float py) {
        if (splitNode_ < 0 || splitNode_ >= static_cast<int>(nodes_.size())) return;
        Node& n = nodes_[splitNode_];
        if (n.leaf) return;

        const float cur = n.horizontal ? px : py;
        const float ownLen = n.horizontal ? n.aw : n.ah;
        const float axisLen = (ownLen > 0.0f) ? ownLen : (n.horizontal ? width() : height());
        const float avail = std::max(1.0f, axisLen - splitterW_);

        float ratio = splitStartRatio_ + (cur - splitStartPos_) / avail;
        n.ratio = std::clamp(ratio, 0.0f, 1.0f);
        Invalidate();
    }

    void DockPanel::beginPaneDrag(DockPane& pane, float px, float py) {
        if (!dragEnabled_) return;

        if (floatRoot_) {
            int visiblePanes = 0;
            for (DockPane* p : panes_) {
                if (p && !p->hidden_) ++visiblePanes;
            }
            if (visiblePanes > 1) {
                // A multi-pane float: dragging a pane tears it out into another float
                // (or docks it inside this float / onto another dock) instead of moving
                // the whole window. A single-pane float keeps the move-window behaviour.
                dragging_ = true;
                floatDrag_ = false;
                floatMoved_ = false;
                dragPane_ = &pane;
                dragStartX_ = px;
                dragStartY_ = py;
                dropNode_ = -1;
                dropSide_ = DockSide::Center;
                dropTargetPane_ = nullptr;
                dropTargetContent_ = nullptr;
                RequestWindowRedraw();
                return;
            }
            dragging_ = false;
            tornFollow_ = false;
            floatDrag_ = true;
            floatMoved_ = false;
            dragPane_ = &pane;
            dragGrabX_ = px;
            dragGrabY_ = py;
            dropNode_ = -1;
            dropSide_ = DockSide::Center;
            dropTargetPane_ = nullptr;
            dropTargetContent_ = nullptr;
            int sx = 0, sy = 0;
            if (floatWin_) floatWin_->GetClientOrigin(sx, sy);
            floatLastScreenX_ = static_cast<float>(sx) + px;
            floatLastScreenY_ = static_cast<float>(sy) + py;
            floatPressScreenX_ = floatLastScreenX_;
            floatPressScreenY_ = floatLastScreenY_;
            return;
        }

        dragging_ = true;
        dragPane_ = &pane;
        dragStartX_ = px;
        dragStartY_ = py;
        dropNode_ = -1;
        dropTargetPane_ = nullptr;
        dropTargetContent_ = nullptr;
        dropSide_ = DockSide::Center;
        RequestWindowRedraw();
    }

    bool DockPanel::computeDropTarget(float px, float py, int& nodeIdx, DockSide& side) const {
        nodeIdx = -1;
        side = DockSide::Center;

        if (px < x() || px >= x() + width() || py < y() || py >= y() + height()) return false;

        int found = -1;
        for (std::size_t i = 0; i < nodes_.size(); ++i) {
            const Node& n = nodes_[i];
            if (!n.leaf || n.cw <= 0.0f || n.ch <= 0.0f) continue;
            if (!activePaneOf(n)) continue;
            if (dragPane_ && leafHasPane(n, dragPane_)) continue;
            if (px >= n.cx && px < n.cx + n.cw && py >= n.cy && py < n.cy + n.ch) {
                found = static_cast<int>(i);
                break;
            }
        }
        if (found < 0) return false;

        const Node& n = nodes_[found];
        const float u = (n.cw > 0.0f) ? ((px - n.cx) / n.cw) : 0.5f;
        const float v = (n.ch > 0.0f) ? ((py - n.cy) / n.ch) : 0.5f;

        if (u > 0.25f && u < 0.75f && v > 0.25f && v < 0.75f) {
            nodeIdx = found;
            side = DockSide::Center;
            return true;
        }

        const float dl = u, dr = 1.0f - u, dt = v, db = 1.0f - v;
        float best = dl;
        DockSide s = DockSide::Left;
        if (dr < best) { best = dr; s = DockSide::Right; }
        if (dt < best) { best = dt; s = DockSide::Top; }
        if (db < best) { best = db; s = DockSide::Bottom; }

        nodeIdx = found;
        side = s;
        return true;
    }

    void DockPanel::dropRectOf(int nodeIdx, DockSide side,
        float& x, float& y, float& w, float& h) const {
        x = y = w = h = 0.0f;
        if (nodeIdx < 0 || nodeIdx >= static_cast<int>(nodes_.size())) return;
        const Node& n = nodes_[nodeIdx];
        if (!n.leaf) return;

        switch (side) {
        case DockSide::Left:   x = n.cx;                y = n.cy;                w = n.cw * 0.5f; h = n.ch; break;
        case DockSide::Right:  x = n.cx + n.cw * 0.5f;  y = n.cy;                w = n.cw * 0.5f; h = n.ch; break;
        case DockSide::Top:    x = n.cx;                y = n.cy;                w = n.cw;        h = n.ch * 0.5f; break;
        case DockSide::Bottom: x = n.cx;                y = n.cy + n.ch * 0.5f;  w = n.cw;        h = n.ch * 0.5f; break;
        case DockSide::Center:
        default:               x = n.cx;                y = n.cy;                w = n.cw;        h = n.ch; break;
        }
    }

    bool DockPanel::dropZoneRectOf(int nodeIdx, DockSide side,
        float& x, float& y, float& w, float& h) const {
        x = y = w = h = 0.0f;
        if (nodeIdx < 0 || nodeIdx >= static_cast<int>(nodes_.size())) return false;
        const Node& n = nodes_[nodeIdx];
        if (!n.leaf || n.cw <= 0.0f || n.ch <= 0.0f) return false;

        const float shortSide = std::min(n.cw, n.ch);
        float centerSize = std::clamp(shortSide * 0.36f, 24.0f, 64.0f);
        float arrowSize = std::clamp(shortSide * 0.24f, 20.0f, 40.0f);
        float margin = std::clamp(shortSide * 0.04f, 2.0f, 6.0f);

        // Shrink the cross layout on tiny cells so the five zones never overlap.
        const float needed = centerSize + 2.0f * arrowSize + 4.0f * margin;
        if (needed > shortSide && needed > 0.0f) {
            const float scale = shortSide / needed;
            centerSize *= scale;
            arrowSize *= scale;
            margin *= scale;
        }
        if (centerSize <= 0.0f || arrowSize <= 0.0f) return false;

        const float cx = n.cx + n.cw * 0.5f;
        const float cy = n.cy + n.ch * 0.5f;

        switch (side) {
        case DockSide::Left:
            w = arrowSize; h = arrowSize;
            x = n.cx + margin; y = cy - h * 0.5f;
            break;
        case DockSide::Right:
            w = arrowSize; h = arrowSize;
            x = n.cx + n.cw - margin - w; y = cy - h * 0.5f;
            break;
        case DockSide::Top:
            w = arrowSize; h = arrowSize;
            x = cx - w * 0.5f; y = n.cy + margin;
            break;
        case DockSide::Bottom:
            w = arrowSize; h = arrowSize;
            x = cx - w * 0.5f; y = n.cy + n.ch - margin - h;
            break;
        case DockSide::Center:
        default:
            w = centerSize; h = centerSize;
            x = cx - w * 0.5f; y = cy - h * 0.5f;
            break;
        }
        return w > 0.0f && h > 0.0f;
    }

    bool DockPanel::dropRect(float& x, float& y, float& w, float& h) const {
        if (extPreviewOn_ && extNode_ >= 0) {
            dropRectOf(extNode_, extSide_, x, y, w, h);
            return w > 0.0f && h > 0.0f;
        }
        if (!dragging_ || dropNode_ < 0) return false;
        dropRectOf(dropNode_, dropSide_, x, y, w, h);
        return w > 0.0f && h > 0.0f;
    }

    void DockPanel::updatePaneDrag(float px, float py) {
        if (floatRoot_ && !dragging_) { floatTitleDragMove(px, py); return; }
        if (!dragging_) return;
        if (tornFollow_) { floatFollowTo(px, py); return; }
        if (!dragPane_) return;

        int idx = -1;
        DockSide side = DockSide::Center;
        const bool ok = computeDropTarget(px, py, idx, side);

        // Leaving the dock's own client rect tears the pane off into a borderless
        // floating child window (requirement: not the host window bounds).
        if (!ok && floatEnabled_ && outsideDockArea(px, py, 8.0f)) {
            tryTearOut(px, py);
            return;
        }

        const int newIdx = ok ? idx : -1;
        DockPane* newTarget = (ok && idx >= 0 && idx < static_cast<int>(nodes_.size()))
            ? activePaneOf(nodes_[idx]) : nullptr;
        if (newIdx == dropNode_ && (!ok ||
            (side == dropSide_ && newTarget == dropTargetPane_))) return;

        dropNode_ = newIdx;
        dropSide_ = ok ? side : DockSide::Center;
        dropTargetPane_ = newTarget;
        dropTargetContent_ = newTarget ? newTarget->content() : nullptr;
        RequestWindowRedraw();
    }

    void DockPanel::finishPaneDrag() {
        if (floatRoot_ && floatDrag_) { finishFloatDrag(); return; }

        if (!dragging_) return;
        dragging_ = false;

        if (tornFollow_) {
            tornFollow_ = false;
            tabDragCapture_ = false;
            clearExternalPreview();
            clearExternalPreviewTarget();
            if (tornPane_) {
                for (std::size_t i = 0; i < panes_.size(); ++i) {
                    if (panes_[i] == tornPane_) {
                        panes_.erase(panes_.begin() + static_cast<std::ptrdiff_t>(i));
                        break;
                    }
                }
                retiredPane_.reset();
                if (std::unique_ptr<Widget> dead = releaseChild(*tornPane_))
                    retiredPane_ = std::move(dead);
                else
                    DestroyWidget(*tornPane_);
                tornPane_ = nullptr;
                Invalidate();
                notifyDockChanged();
            }
            if (floatDock_) {
                DockPanel* fd = floatDock_;
                floatDock_ = nullptr;
                fd->finishFloatDrag();
            }
            RequestWindowRedraw();
            return;
        }

        DockPane* dragged = dragPane_;
        const int targetIdx = dropNode_;
        DockPane* targetPane = dropTargetPane_;
        const DockSide side = dropSide_;
        dragPane_ = nullptr;
        dropNode_ = -1;
        dropTargetPane_ = nullptr;
        dropTargetContent_ = nullptr;
        dropSide_ = DockSide::Center;
        tabDragCapture_ = false;

        if (!dragged) return;
        RequestWindowRedraw();

        if (!targetPane && targetIdx >= 0 && targetIdx < static_cast<int>(nodes_.size())) {
            if (nodes_[targetIdx].leaf) targetPane = activePaneOf(nodes_[targetIdx]);
        }
        if (!targetPane || targetPane == dragged) return;
        if (findLeaf(targetPane) < 0) return;

        restructure(dragged, targetPane, side, floatRoot_);
    }

    bool DockPanel::outsideDockArea(float px, float py, float margin) const {
        return px < x() - margin || py < y() - margin ||
            px >= x() + width() + margin || py >= y() + height() + margin;
    }

    void DockPanel::detachPaneFrame(DockPane* pane) {
        if (removePaneFromNodes(pane)) {
            compact();
            syncAllLeaves();
        }
        for (std::size_t i = 0; i < panes_.size(); ++i) {
            if (panes_[i] == pane) {
                panes_.erase(panes_.begin() + static_cast<std::ptrdiff_t>(i));
                break;
            }
        }
        if (hoverTabPane_ == pane) { hoverTabPane_ = nullptr; hoverTabClose_ = false; }
        if (tabClosePress_ == pane) tabClosePress_ = nullptr;
        Invalidate();
    }

    void DockPanel::tryTearOut(float px, float py) {
        Window* sourceWin = window();
        DockPane* pane = dragPane_;
        if (!sourceWin || !pane || !pane->content_) return;

        // Every float window is a child of the MAIN window (never of another float window):
        // closing float A then cannot destroy float B, and FloatRegistry entries stay valid.
        DockPanel* rootHost = rootHostDock();
        Window* mainWin = rootHost ? rootHost->window() : nullptr;
        if (!mainWin) mainWin = sourceWin;
        if (!mainWin->Supports(Capability::ChildWindow)) return;

        // Size to the pane's natural content size, capped at the cell's current size
        // so a tear never inflates past the original pane; apply the 15%-of-work-area
        // floor so very small panes still open at a usable size.
        int minWinW = 1, minWinH = 1;
        FloatMinSizeFor(*mainWin, minWinW, minWinH);
        const float minFloatW = static_cast<float>(minWinW);
        const float minFloatH = static_cast<float>(minWinH);
        float cellW = 0.0f, cellH = 0.0f;
        const int leaf = findLeaf(pane);
        if (leaf >= 0) {
            cellW = std::max(0.0f, nodes_[leaf].cw);
            cellH = std::max(0.0f, nodes_[leaf].ch);
        }
        float natW = (pane->prefWidth() > 0.0f) ? pane->prefWidth() : pane->hintWidth();
        float natH = (pane->prefHeight() > 0.0f) ? pane->prefHeight() : pane->hintHeight();
        if (natW <= 0.0f) natW = cellW;
        if (natH <= 0.0f) natH = cellH;
        if (cellW > 0.0f) natW = std::min(natW, cellW);
        if (cellH > 0.0f) natH = std::min(natH, cellH);
        const float pw = std::max(minFloatW, natW);
        const float ph = std::max(minFloatH, natH);
        const std::string title = pane->title_;

        std::unique_ptr<Widget> p = pane->releaseChild(*pane->content_);
        if (!p) return;
        pane->content_ = nullptr;

        detachPaneFrame(pane);
        pane->SetVisible(false);
        tornPane_ = pane;
        dragPane_ = nullptr;

        const int fww = static_cast<int>(pw);
        const int fhh = static_cast<int>(ph);
        // Convert the source window's client point to screen, then to main-window client
        // coordinates (CreateChildWindow positions are relative to the host client area).
        int sox = 0, soy = 0, mox = 0, moy = 0;
        sourceWin->GetClientOrigin(sox, soy);
        mainWin->GetClientOrigin(mox, moy);
        const float screenX = static_cast<float>(sox) + px;
        const float screenY = static_cast<float>(soy) + py;
        const int fx = static_cast<int>(screenX - pw * 0.35f - static_cast<float>(mox));
        const int fy = static_cast<int>(screenY - titleBarHeight_ * 0.5f - static_cast<float>(moy));
        // Borderless at birth (requirement 6): no framed flash, no border fallback.
        Window& fw = mainWin->CreateChildWindow(fx, fy, fww, fhh, ChildKind::Owned,
            true);
        if (fw.IsClosed()) {
            DockPane& np = AddChild(DockPane(title));
            Widget& ref = np.adoptChild(std::move(p));
            np.setContent(ref);
            panes_.push_back(&np);
            attachPane(&np, DockSide::Center);
            tornPane_ = nullptr;
            Invalidate();
            notifyDockChanged();
            return;
        }

        fw.SetMinimumSize(minWinW, minWinH);
        fw.SetCenterOnResize(false);
        fw.SetTitle(title);

        // Float window frame: a window-level TitleBar (title + minimize/maximize/close)
        // above the inner DockPanel, which keeps its own panel split/tab layer.
        const Theme& theme = mainWin->theme();
        Panel& frame = fw.AddWidget(Panel());
        frame.SetDirection(FlexDirection::Column);
        frame.SetGap(0.0f, 0.0f);
        frame.SetPadding(0.0f, 0.0f, 0.0f, 0.0f);
        Color4f frameBg = theme.dockPanel.background;
        if (frameBg.a <= 0.0f) frameBg = theme.titleBar.barBackground;
        if (frameBg.a <= 0.0f) frameBg = theme.bg;
        frame.SetBackground(frameBg);

        TitleBar& tb = frame.AddChild(TitleBar());
        tb.SetTitleAtLeading(true);
        tb.SetMinimizeEnabled(true);
        tb.SetMaximizeEnabled(true);
        tb.SetCloseEnabled(true);
        tb.SetTitle(title);

        DockPanel& fd = frame.AddChild(DockPanel());
        fd.SetFlexGrow(1.0f);
        fd.floatRoot_ = true;
        // hostDock_ always points at the main root dock, even for nested tear-off,
        // so closing an intermediate float can never orphan/strand this one.
        fd.hostDock_ = rootHost;
        fd.floatWin_ = &fw;
        fd.floatTitle_ = &tb;
        fd.floatTitleText_ = title;
        fd.tearSource_ = this;

        DockPane& np = fd.AddChild(DockPane(title));
        Widget& ref = np.adoptChild(std::move(p));
        np.setContent(ref);
        fd.panes_.push_back(&np);
        fd.attachPane(&np, DockSide::Center);

        DockPanel* fdPtr = &fd;
        tb.SetOnClose([fdPtr] { fdPtr->requestFloatWindowClose(); });
        // Window bar empty area drags the whole float window; buttons consume their own presses.
        tb.SetOnBarPress([fdPtr](float x, float y) -> bool {
            fdPtr->beginFloatWindowDrag(x, y);
            return true;
        });
        tb.SetOnBarMove([fdPtr](float x, float y) {
            fdPtr->updatePaneDrag(x, y);
        });
        tb.SetOnBarRelease([fdPtr](float x, float y) {
            fdPtr->updatePaneDrag(x, y);
            fdPtr->finishPaneDrag();
        });
        fw.SetOnClosed([fdPtr](Window&) { fdPtr->onFloatWindowClosed(); });

        fw.SetTheme(theme);
        fw.Show();

        registerFloat(&fd);
        floatDock_ = &fd;
        tornFollow_ = true;
        lastHostX_ = px;
        lastHostY_ = py;
        followDx_ = pw * 0.35f;
        followDy_ = titleBarHeight_ * 0.5f;
        // Record screen-space follow coordinates on the new float itself so its
        // finishFloatDrag never depends on a host's single-slot state.
        fd.lastHostX_ = px;
        fd.lastHostY_ = py;
        fd.floatLastScreenX_ = screenX;
        fd.floatLastScreenY_ = screenY;
        RequestWindowRedraw();
    }

    void DockPanel::floatFollowTo(float px, float py) {
        lastHostX_ = px;
        lastHostY_ = py;
        // During tear-off follow this method runs on the SOURCE dock (main dock or a
        // float root); the new floating window lives on floatDock_. Coordinates are
        // source-window client coordinates, so convert through screen space before
        // positioning relative to the main host window.
        DockPanel* fd = floatDock_;
        if (!fd || !fd->floatWin_ || fd->floatWin_->IsClosed()) return;

        Window* sw = window();
        int sox = 0, soy = 0;
        if (sw) sw->GetClientOrigin(sox, soy);
        const float screenX = static_cast<float>(sox) + px;
        const float screenY = static_cast<float>(soy) + py;
        fd->floatLastScreenX_ = screenX;
        fd->floatLastScreenY_ = screenY;

        DockPanel* rootHost = rootHostDock();
        Window* rw = rootHost ? rootHost->window() : nullptr;
        if (rw) {
            int rox = 0, roy = 0;
            rw->GetClientOrigin(rox, roy);
            fd->floatWin_->SetPositionRelativeToHost(
                static_cast<int>(screenX - followDx_) - rox,
                static_cast<int>(screenY - followDy_) - roy);
        }

        // Preview the dock under the pointer: this source while inside its own rect,
        // otherwise peer floats / the main host dock.
        const bool insideSelf = px >= x() && px < x() + width() &&
            py >= y() && py < y() + height();
        if (insideSelf) {
            clearExternalPreviewTarget();
            previewExternalDrop(px, py);
        } else {
            clearExternalPreview();
            updateExternalPreviewAtScreen(screenX, screenY);
        }
    }

    void DockPanel::previewExternalDrop(float px, float py) {
        int idx = -1;
        DockSide side = DockSide::Center;
        const bool ok = computeDropTarget(px, py, idx, side);
        if (!ok && !extPreviewOn_) return;
        if (ok && extPreviewOn_ && idx == extNode_ && side == extSide_) return;
        extPreviewOn_ = ok;
        extNode_ = ok ? idx : -1;
        extSide_ = side;
        RequestWindowRedraw();
    }

    void DockPanel::clearExternalPreview() {
        if (!extPreviewOn_) return;
        extPreviewOn_ = false;
        extNode_ = -1;
        RequestWindowRedraw();
    }

    bool DockPanel::findDropTargetAtScreen(float screenX, float screenY,
        DockPanel*& targetDock, float& clientX, float& clientY,
        int& nodeIdx, DockSide& side) const {
        targetDock = nullptr;
        nodeIdx = -1;
        side = DockSide::Center;
        clientX = clientY = 0.0f;

        auto tryDock = [&](DockPanel* dock) -> bool {
            if (!dock || dock == this) return false;
            Window* w = dock->floatRoot_ ? dock->floatWin_ : dock->window();
            if (!w || w->IsClosed()) return false;
            int ox = 0, oy = 0;
            w->GetClientOrigin(ox, oy);
            const float cx = screenX - static_cast<float>(ox);
            const float cy = screenY - static_cast<float>(oy);
            if (cx < 0.0f || cy < 0.0f ||
                cx >= static_cast<float>(w->width()) ||
                cy >= static_cast<float>(w->height()))
                return false;
            int idx = -1;
            DockSide s = DockSide::Center;
            if (!dock->computeDropTarget(cx, cy, idx, s)) return false;
            targetDock = dock;
            clientX = cx;
            clientY = cy;
            nodeIdx = idx;
            side = s;
            return true;
        };

        // Peer floating windows first (topmost/recent first), then the host.
        auto& reg = FloatRegistry();
        for (auto it = reg.rbegin(); it != reg.rend(); ++it) {
            DockPanel* d = *it;
            if (!d || d == this || d == floatDock_ || !d->floatRoot_) continue;
            if (tryDock(d)) return true;
        }
        if (hostDock_ && tryDock(hostDock_)) return true;
        return false;
    }

    void DockPanel::updateExternalPreviewAtScreen(float screenX, float screenY) {
        DockPanel* target = nullptr;
        float cx = 0.0f, cy = 0.0f;
        int idx = -1;
        DockSide side = DockSide::Center;
        const bool ok = findDropTargetAtScreen(screenX, screenY,
            target, cx, cy, idx, side);
        (void)idx;
        (void)side;

        if (extTargetDock_ && (!ok || extTargetDock_ != target)) {
            if (extTargetDock_ != this) extTargetDock_->clearExternalPreview();
            extTargetDock_ = nullptr;
        }
        if (ok && target) {
            extTargetDock_ = target;
            target->previewExternalDrop(cx, cy);
        }
    }

    void DockPanel::clearExternalPreviewTarget() {
        if (!extTargetDock_) return;
        if (extTargetDock_ != this) extTargetDock_->clearExternalPreview();
        extTargetDock_ = nullptr;
    }

    bool DockPanel::adoptTornPane(const std::string& title, std::unique_ptr<Widget> content,
        float px, float py, bool allowMerge) {
        if (!content) return false;

        int idx = -1;
        DockSide side = DockSide::Center;
        const bool ok = computeDropTarget(px, py, idx, side);

        DockPane& pane = AddChild(DockPane(title));
        Widget& ref = pane.adoptChild(std::move(content));
        pane.setContent(ref);
        panes_.push_back(&pane);
        attachPane(&pane, DockSide::Center);
        if (ok && idx >= 0 && idx < static_cast<int>(nodes_.size()) &&
            nodes_[idx].leaf) {
            DockPane* target = activePaneOf(nodes_[idx]);
            if (target && target != &pane)
                restructure(&pane, target, side, allowMerge);
        }

        Invalidate();
        notifyDockChanged();
        return true;
    }

    void DockPanel::floatTitleDragMove(float px, float py) {
        if (!floatDrag_) return;
        if (!floatWin_) return;

        int ox = 0, oy = 0;
        floatWin_->GetClientOrigin(ox, oy);
        const float screenX = static_cast<float>(ox) + px;
        const float screenY = static_cast<float>(oy) + py;
        floatLastScreenX_ = screenX;
        floatLastScreenY_ = screenY;
        if (std::fabs(screenX - floatPressScreenX_) > 3.0f ||
            std::fabs(screenY - floatPressScreenY_) > 3.0f)
            floatMoved_ = true;

        const int nx = static_cast<int>(screenX - dragGrabX_);
        const int ny = static_cast<int>(screenY - dragGrabY_);
        floatWin_->SetPosition(nx, ny);

        // Preview on whichever dock (host or peer float) is under the pointer.
        updateExternalPreviewAtScreen(screenX, screenY);
    }

    void DockPanel::beginFloatWindowDrag(float px, float py) {
        if (!floatRoot_ || !floatWin_ || floatWin_->IsClosed()) return;
        dragging_ = false;
        tornFollow_ = false;
        floatDrag_ = true;
        floatMoved_ = false;
        dragPane_ = nullptr;
        dragGrabX_ = px;
        dragGrabY_ = py;
        dropNode_ = -1;
        dropSide_ = DockSide::Center;
        dropTargetPane_ = nullptr;
        dropTargetContent_ = nullptr;
        int ox = 0, oy = 0;
        floatWin_->GetClientOrigin(ox, oy);
        floatPressScreenX_ = static_cast<float>(ox) + px;
        floatPressScreenY_ = static_cast<float>(oy) + py;
        floatLastScreenX_ = floatPressScreenX_;
        floatLastScreenY_ = floatPressScreenY_;
    }

    void DockPanel::requestFloatWindowClose() {
        if (!floatRoot_ || !floatWin_) return;
        Window* w = floatWin_;
        onFloatWindowClosed();
        if (w && !w->IsClosed()) w->Close();
    }

    void DockPanel::onFloatWindowClosed() {
        // Idempotent: requestFloatWindowClose() runs this first, then the
        // native close path (OnNativeClosed -> m_onClosed) calls it again.
        // floatWin_ is cleared at the end of the first run, so the re-entry
        // from the callback stack is a no-op.
        if (!floatRoot_ || !floatWin_) return;
        unregisterFloat(this);
        clearExternalPreviewTarget();
        if (DockPanel* h = hostDock_) {
            if (h->floatDock_ == this) h->floatDock_ = nullptr;
            if (h->tearSource_ == this) h->tearSource_ = nullptr;
            hostDock_ = nullptr;
        }
        if (DockPanel* s = tearSource_) {
            if (s->floatDock_ == this) s->floatDock_ = nullptr;
            tearSource_ = nullptr;
        }
        if (DockPanel* f = floatDock_) {
            if (f->hostDock_ == this) f->hostDock_ = nullptr;
            if (f->tearSource_ == this) f->tearSource_ = nullptr;
            floatDock_ = nullptr;
        }
        for (DockPanel* d : FloatRegistry()) {
            if (!d || d == this) continue;
            if (d->hostDock_ == this) d->hostDock_ = nullptr;
            if (d->floatDock_ == this) d->floatDock_ = nullptr;
            if (d->tearSource_ == this) d->tearSource_ = nullptr;
            if (d->extTargetDock_ == this) d->extTargetDock_ = nullptr;
        }
        floatWin_ = nullptr;
        floatTitle_ = nullptr;
        floatDrag_ = false;
        floatMoved_ = false;
        tornFollow_ = false;
        resizing_ = false;
        resizeMask_ = 0;
        dragPane_ = nullptr;
        Invalidate();
    }

    void DockPanel::finishFloatDrag() {
        const bool fromFloatTitle = floatDrag_;
        const bool moved = floatMoved_;
        floatDrag_ = false;
        floatMoved_ = false;

        clearExternalPreviewTarget();
        if (hostDock_) hostDock_->clearExternalPreview();

        if (!floatWin_ || panes_.empty()) {
            dragPane_ = nullptr;
            return;
        }
        if (fromFloatTitle && !moved) {
            // A plain click on the floating window's title bar: no drop.
            dragPane_ = nullptr;
            RequestWindowRedraw();
            return;
        }

        DockPanel* targetDock = nullptr;
        float cx = 0.0f, cy = 0.0f;
        int idx = -1;
        DockSide side = DockSide::Center;
        const bool ok = findDropTargetAtScreen(floatLastScreenX_, floatLastScreenY_,
            targetDock, cx, cy, idx, side);
        (void)idx;
        (void)side;
        if (targetDock) targetDock->clearExternalPreview();
        dragPane_ = nullptr;

        if (!ok || !targetDock) {
            // Dropped outside every dock: stay floating where the window was left.
            RequestWindowRedraw();
            return;
        }

        // Move the complete float dock (all panes, splits and tab groups) into the
        // target dock so its internal layout is preserved; single-pane floats behave
        // exactly like a torn pane (Center merges as a tab, edges split).
        if (!targetDock->adoptFloatDock(*this, cx, cy)) {
            RequestWindowRedraw();
            return;
        }

        Window* w = floatWin_;
        unregisterFloat(this);
        onFloatWindowClosed();
        if (w && !w->IsClosed()) w->Close();
    }

    bool DockPanel::adoptFloatDock(DockPanel& src, float px, float py) {
        if (&src == this) return false;
        if (src.root_ < 0 || src.panes_.empty()) return false;

        int idx = -1;
        DockSide side = DockSide::Center;
        const bool ok = computeDropTarget(px, py, idx, side);
        if (!ok && root_ >= 0) return false;
        if (ok && (idx < 0 || idx >= static_cast<int>(nodes_.size()) || !nodes_[idx].leaf))
            return false;

        const int srcRoot = src.root_;
        if (srcRoot < 0 || srcRoot >= static_cast<int>(src.nodes_.size())) return false;
        const bool srcSingleLeaf = src.nodes_[srcRoot].leaf;
        const std::vector<DockPane*> srcRootPanes = src.nodes_[srcRoot].panes;
        const int srcRootActive = src.nodes_[srcRoot].active;
        const float srcRootScroll = src.nodes_[srcRoot].tabScroll;

        // Move pane widgets from src into this dock; the DockPane objects (and their
        // TitleBar callbacks) keep their heap addresses and only change parents.
        std::vector<DockPane*> movedPanes;
        movedPanes.reserve(src.panes_.size());
        for (DockPane* p : src.panes_) {
            if (!p) continue;
            std::unique_ptr<Widget> pw = src.releaseChild(*p);
            if (!pw) continue;
            adoptChild(std::move(pw));
            panes_.push_back(p);
            movedPanes.push_back(p);
        }
        if (movedPanes.empty()) return false;

        auto cloneSubtree = [&](auto&& self, int si) -> int {
            const Node& sn = src.nodes_[si];
            if (sn.leaf) {
                Node nn;
                nn.leaf = true;
                nn.panes = sn.panes;
                nn.active = sn.active;
                nn.tabScroll = sn.tabScroll;
                nodes_.push_back(std::move(nn));
                return static_cast<int>(nodes_.size()) - 1;
            }
            const int f = self(self, sn.first);
            const int s = self(self, sn.second);
            Node nn;
            nn.leaf = false;
            nn.horizontal = sn.horizontal;
            nn.ratio = sn.ratio;
            nn.first = f;
            nn.second = s;
            nodes_.push_back(nn);
            return static_cast<int>(nodes_.size()) - 1;
        };

        auto finishTransfer = [&]() {
            src.panes_.clear();
            src.nodes_.clear();
            src.root_ = -1;
            src.hoverTabPane_ = nullptr;
            src.hoverTabClose_ = false;
            src.tabClosePress_ = nullptr;
            syncAllLeaves();
            Invalidate();
            RequestWindowRedraw();
            notifyDockChanged();
        };

        if (root_ < 0) {
            const int br = cloneSubtree(cloneSubtree, srcRoot);
            root_ = br;
            finishTransfer();
            return true;
        }

        // Center drop of a single-leaf float (one pane or a tab group) merges its
        // panes into the target cell's tab group, preserving their tab order.
        if (ok && side == DockSide::Center && srcSingleLeaf) {
            Node& tn = nodes_[idx];
            const int base = static_cast<int>(tn.panes.size());
            tn.panes.insert(tn.panes.end(), srcRootPanes.begin(), srcRootPanes.end());
            tn.active = base + std::clamp(srcRootActive, 0,
                std::max(0, static_cast<int>(srcRootPanes.size()) - 1));
            if (tn.tabScroll <= 0.0f) tn.tabScroll = srcRootScroll;
            finishTransfer();
            return true;
        }

        // Split insertion: wrap the target cell and the transferred layout block in a
        // new split so both the target cell and the float's internal structure survive.
        const int blockRoot = cloneSubtree(cloneSubtree, srcRoot);
        DockSide eff = side;
        if (eff == DockSide::Center) eff = DockSide::Right;
        const bool horizontal = (eff == DockSide::Left || eff == DockSide::Right);
        const bool blockFirst = (eff == DockSide::Left || eff == DockSide::Top);

        if (ok) {
            const Node old = nodes_[idx];
            const int oldLeaf = newLeafWith(old.panes, old.active);
            nodes_[oldLeaf].tabScroll = old.tabScroll;
            Node split;
            split.leaf = false;
            split.horizontal = horizontal;
            split.ratio = 0.5f;
            split.first = blockFirst ? blockRoot : oldLeaf;
            split.second = blockFirst ? oldLeaf : blockRoot;
            nodes_[idx] = split;
        } else {
            Node split;
            split.leaf = false;
            split.horizontal = horizontal;
            split.ratio = 0.5f;
            split.first = blockFirst ? blockRoot : root_;
            split.second = blockFirst ? root_ : blockRoot;
            nodes_.push_back(split);
            root_ = static_cast<int>(nodes_.size()) - 1;
        }
        finishTransfer();
        return true;
    }

    bool DockPanel::resizeZoneAt(float px, float py, unsigned& mask) const {
        mask = 0;
        if (!floatRoot_) return false;
        constexpr float kEdge = 6.0f;
        // MouseEvent positions are window-client coordinates; convert to this dock's box.
        const float rx = px - x();
        const float ry = py - y();
        if (rx > width() - kEdge) mask |= 1u << 1;
        else if (rx < kEdge) mask |= 1u << 0;
        if (ry > height() - kEdge) mask |= 1u << 2;
        return mask != 0;
    }

    void DockPanel::applyResizeDrag(float px, float py) {
        if (!resizing_ || !floatWin_) return;

        int ox = 0, oy = 0;
        floatWin_->GetClientOrigin(ox, oy);
        const float dx = (static_cast<float>(ox) + px) - rsGrabScreenX_;
        const float dy = (static_cast<float>(oy) + py) - rsGrabScreenY_;
        // Same 15%-of-work-area floor as the tear-off size and SetMinimumSize.
        int minWinW = 1, minWinH = 1;
        FloatMinSizeFor(*floatWin_, minWinW, minWinH);
        const float kMinW = static_cast<float>(minWinW);
        const float kMinH = static_cast<float>(minWinH);

        float nx = rsWinX_, ny = rsWinY_, nw = rsWinW_, nh = rsWinH_;
        if (resizeMask_ & (1u << 1)) nw = std::max(kMinW, rsWinW_ + dx);
        if (resizeMask_ & (1u << 0)) {
            nw = std::max(kMinW, rsWinW_ - dx);
            nx = rsWinX_ + (rsWinW_ - nw);
        }
        if (resizeMask_ & (1u << 2)) nh = std::max(kMinH, rsWinH_ + dy);
        floatWin_->SetPosition(static_cast<int>(nx), static_cast<int>(ny));
        floatWin_->SetSize(static_cast<int>(nw), static_cast<int>(nh));
    }

    void DockPanel::requestPaneClose(DockPane& pane) {
        Widget* content = pane.content();

        if (floatRoot_ && floatWin_) {
            // A floating window with a tab group closes only the clicked tab.
            if (panes_.size() > 1 && content && onPaneCloseRequest_) {
                onPaneCloseRequest_(*this, content);
                return;
            }
            if (panes_.size() > 1 && content) {
                // Hide (same default as a main dock close): never destroy the pane
                // whose title bar callback is still on the stack.
                HidePane(*content);
                return;
            }
            // The last pane / window: close through the unified float cleanup.
            requestFloatWindowClose();
            return;
        }

        if (onPaneCloseRequest_) {
            onPaneCloseRequest_(*this, content);
            return;
        }
        if (content) HidePane(*content);
    }

    bool DockPanel::OnMousePress(MouseEvent& e) {
        if (e.button != MouseButton::Left) return false;

        if (floatRoot_ && resizeZoneAt(e.x, e.y, resizeMask_)) {
            resizing_ = true;
            if (floatWin_) {
                int sx = 0, sy = 0;
                floatWin_->GetClientOrigin(sx, sy);
                rsWinX_ = static_cast<float>(sx);
                rsWinY_ = static_cast<float>(sy);
                rsWinW_ = static_cast<float>(floatWin_->width());
                rsWinH_ = static_cast<float>(floatWin_->height());
                rsGrabScreenX_ = rsWinX_ + e.x;
                rsGrabScreenY_ = rsWinY_ + e.y;
            }
            e.accept();
            return true;
        }

        // Tab strip scroll arrows (when tabs overflow the cell width).
        int arrowLeaf = -1;
        bool arrowLeft = false;
        if (tabScrollArrowAt(e.x, e.y, arrowLeaf, arrowLeft)) {
            scrollTabs(arrowLeaf, arrowLeft ? -kTabScrollStep : kTabScrollStep);
            e.accept();
            return true;
        }

        // Multi-pane tab strip: click switches tabs, drag moves the pane, close button closes it.
        DockPane* tabPane = nullptr;
        bool onClose = false;
        if (tabAt(e.x, e.y, tabPane, onClose)) {
            const int leaf = findLeaf(tabPane);
            if (leaf >= 0) {
                if (onClose) {
                    tabClosePress_ = tabPane;
                    RequestWindowRedraw();
                    e.accept();
                    return true;
                }
                if (activePaneOf(nodes_[leaf]) != tabPane)
                    setActiveTab(leaf, tabPane);
                beginPaneDrag(*tabPane, e.x, e.y);
                tabDragCapture_ = dragging_ || floatDrag_;
                RequestWindowRedraw();
                e.accept();
                return true;
            }
        }

        const int idx = hitSplitter(e.x, e.y);
        if (idx >= 0) {
            splitDragging_ = true;
            splitNode_ = idx;
            splitStartPos_ = nodes_[idx].horizontal ? e.x : e.y;
            splitStartRatio_ = nodes_[idx].ratio;
            // Mouse users get the same keyboard focus state as Tab users.
            focusSplitterHandle(idx);
            RequestWindowRedraw();
            e.accept();
            return true;
        }
        return false;
    }

    bool DockPanel::OnMouseMove(MouseEvent& e) {
        if (resizing_) {
            applyResizeDrag(e.x, e.y);
            e.accept();
            return true;
        }
        if (splitDragging_) {
            applySplitterDrag(e.x, e.y);
            e.accept();
            return true;
        }
        if (floatRoot_ && floatDrag_) {
            updatePaneDrag(e.x, e.y);
            e.accept();
            return true;
        }
        if (dragging_) {
            updatePaneDrag(e.x, e.y);
            e.accept();
            return true;
        }

        DockPane* tabPane = nullptr;
        bool onClose = false;
        tabAt(e.x, e.y, tabPane, onClose);
        if (tabPane != hoverTabPane_ || onClose != hoverTabClose_) {
            hoverTabPane_ = tabPane;
            hoverTabClose_ = onClose;
            RequestWindowRedraw();
        }

        const int idx = hitSplitter(e.x, e.y);
        if (idx != hoverSplitNode_) {
            hoverSplitNode_ = idx;
            RequestWindowRedraw();
            return idx >= 0;
        }
        return tabPane != nullptr;
    }

    bool DockPanel::OnMouseRelease(MouseEvent& e) {
        if (resizing_) {
            resizing_ = false;
            resizeMask_ = 0;
            e.accept();
            return true;
        }
        if (splitDragging_) {
            splitDragging_ = false;
            splitNode_ = -1;
            hoverSplitNode_ = hitSplitter(e.x, e.y);
            RequestWindowRedraw();
            e.accept();
            return true;
        }
        if (tabClosePress_) {
            DockPane* pane = tabClosePress_;
            tabClosePress_ = nullptr;
            DockPane* hitPane = nullptr;
            bool hitClose = false;
            const bool fire = tabAt(e.x, e.y, hitPane, hitClose) &&
                hitPane == pane && hitClose;
            RequestWindowRedraw();
            if (fire) requestPaneClose(*pane);
            e.accept();
            return true;
        }
        if (tabDragCapture_) {
            tabDragCapture_ = false;
            finishPaneDrag();
            e.accept();
            return true;
        }
        return false;
    }

    bool DockPanel::OnMouseWheel(MouseEvent& e) {
        for (std::size_t i = 0; i < nodes_.size(); ++i) {
            const Node& n = nodes_[i];
            if (!n.leaf || n.cw <= 0.0f || n.ch <= 0.0f) continue;
            if (visiblePaneCount(n) <= 1) continue;
            const float stripH = std::min(tabStripHeight(), n.ch);
            if (e.x < n.cx || e.x >= n.cx + n.cw ||
                e.y < n.cy || e.y >= n.cy + stripH) continue;
            const TabMetrics m = tabMetrics(n);
            if (!m.overflow) continue;
            const float delta = -static_cast<float>(e.wheelDelta) / 120.0f * kTabScrollStep;
            scrollTabs(static_cast<int>(i), delta);
            e.accept();
            return true;
        }
        return false;
    }

    void DockPanel::OnMouseLeave() {
        if (hoverSplitNode_ < 0 && !hoverTabPane_) return;
        hoverSplitNode_ = -1;
        hoverTabPane_ = nullptr;
        hoverTabClose_ = false;
        RequestWindowRedraw();
    }

    Cursor DockPanel::cursorAt(float x, float y) const {
        if (splitDragging_ && splitNode_ >= 0
            && splitNode_ < static_cast<int>(nodes_.size())) {
            const Node& n = nodes_[splitNode_];
            if (!n.leaf) return n.horizontal ? Cursor::SizeWE : Cursor::SizeNS;
        }
        if (resizing_) {
            const bool lr = (resizeMask_ & 0x3u) != 0u;
            return lr ? Cursor::SizeWE : Cursor::SizeNS;
        }
        const int idx = hitSplitter(x, y);
        if (idx >= 0 && !nodes_[idx].leaf)
            return nodes_[idx].horizontal ? Cursor::SizeWE : Cursor::SizeNS;
        return Cursor::Arrow;
    }

}
