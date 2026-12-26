#include "pch.h"

#include "include/ZeInspector.h"
#include "include/Zekit.h"
#include "include/ZeLog.h"
#include "include/ZeBoxWidget.h"
#include "include/ZeLayoutBase.h"
#include "include/ZeTextWidget.h"
#include "include/ZeCanvasView.h"
#include "include/ZeTheme.h"
#include "ZeFrameCollector.h"
#include "ZeDefenseInternal.h"
#include "ZeInspectorInternal.h"
#include "ZeFreeTypeWrapper.h"
#include "ZeImageStore.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <typeinfo>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Kit {
    namespace {

        constexpr int   kMaxFrameSamples = 120;
        constexpr int   kMaxDamageRects = 256;
        constexpr float kTreeRowMinHeight = 15.0f;

        struct DamageRect {
            float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
        };

        struct NodeInfo {
            Widget* w = nullptr;
            int     depth = 0;
            int     index = 0;
            int     count = 0;
            bool    hasChildren = false;
            bool    expanded = true;
        };

        // Single-texture ASCII glyph atlas for the inspector overlay. Every glyph
        // quad references the same atlas page, so all panel text draws in one batch.
        struct AtlasCell {
            int     x = 0, y = 0, w = 0, h = 0;
            int     bearingX = 0, bearingY = 0, advanceX = 0;
            bool    valid = false;
        };

        struct InspectorAtlas {
            bool     ok = false;
            unsigned pixelSize = 0;
            uint32_t fontEpoch = 0;
            int      width = 256;
            int      height = 128;
            std::vector<unsigned char> rgba;
            AtlasCell cells[95];
        };

        struct WindowState {
            Window* win = nullptr;
            int     width = 0;
            int     height = 0;
            double  lastFrameMs = 0.0;
            double  selectedPaintMs = -1.0;
            int     widgetCount = 0;
            int     drawCommands = 0;
            int     damageCount = 0;
            int     treeScroll = 0;
            float   mouseX = -1.0f;
            float   mouseY = -1.0f;
            bool    mouseInside = false;
            unsigned atlasHandle = 0;
            unsigned atlasPixelSize = 0;
            bool     atlasFailed = false;
            std::vector<DamageRect> damageRects;
            double  frameSamples[kMaxFrameSamples] = {};
            int     frameHead = 0;
            int     frameCount = 0;
        };

        struct HiddenEntry {
            Window* win = nullptr;
            Widget* w = nullptr;
            bool    previousVisible = true;
        };

        struct InspectorState {
            InspectorTheme theme = InspectorTheme{};
            bool           themeSet = false;
            InspectorAtlas atlas;
            std::unordered_map<Window*, WindowState> windows;
            std::unordered_set<const Widget*> collapsed;
            std::vector<HiddenEntry> hidden;
            Widget* hovered = nullptr;
            Window* hoveredWin = nullptr;
            Widget* selected = nullptr;
            Window* selectedWin = nullptr;
            bool    locked = false;
            bool    showDamage = false;
        };

        // Module globals. Nothing here allocates before SetEnabled(true): the enabled flag
        // is an atomic bool and g_state stays null while the inspector is off.
        std::atomic<bool>     g_enabled{ false };
        InspectorTheme        g_theme{};
        bool                  g_themeSet = false;
        std::unique_ptr<InspectorState> g_state;

        // ------------------------------------------------------------------
        // Theme helpers
        // ------------------------------------------------------------------

        void ResolveThemeForWindow(const Window& win, InspectorState& st, InspectorTheme& out) {
            out = st.themeSet ? st.theme : g_theme;
            if (!out.followTheme) return;

            const Theme& t = win.theme();
            out.panelBg = t.surface.withAlpha(0.95f);
            out.panelText = t.text;
            out.muted = t.muted;
            out.border = t.border;
            out.accent = t.primary;
            out.hoverBorder = t.warning;
            out.lockedBorder = t.success;
            out.damageBorder = t.danger;
            out.damageFill = t.danger.withAlpha(0.18f);
            out.rowHover = t.primary.withAlpha(0.12f);
            out.rowSelected = t.primary.withAlpha(0.30f);
            out.graphLine = t.primary;
            out.graphBg = t.text.withAlpha(0.10f);
            out.fontSize = std::clamp<unsigned>(t.fontS, 10u, 16u);
        }

        // ------------------------------------------------------------------
        // Widget-tree helpers (all skip moved-from shells)
        // ------------------------------------------------------------------

        std::string WidgetClass(const Widget& w) {
            return Defense::Demangle(typeid(w));
        }

        std::string ShortWidgetClass(const Widget& w) {
            std::string s = WidgetClass(w);
            const std::size_t pos = s.rfind("::");
            if (pos != std::string::npos) s = s.substr(pos + 2);
            return s;
        }

        std::string WidgetLabel(const Widget& w) {
            const std::string& name = w.ObjectName();
            if (!name.empty()) return name;
            return std::string("<") + ShortWidgetClass(w) + ">";
        }

        std::string ParentChain(const Widget& w) {
            std::vector<const Widget*> chain;
            for (const Widget* p = w.parent(); p && !p->isMovedFrom(); p = p->parent()) {
                chain.push_back(p);
                if (chain.size() >= 24) break;
            }
            std::string out;
            for (std::size_t i = chain.size(); i > 0; --i) {
                if (!out.empty()) out += " > ";
                const Widget* p = chain[i - 1];
                out += WidgetLabel(*p);
            }
            if (out.empty()) out = "<window>";
            return out;
        }

        bool WidgetAliveInWindow(Window& win, const Widget* target) {
            if (!target) return false;
            bool found = false;
            win.VisitTree([&](Widget& w, int) {
                if (&w == target) found = true;
            });
            return found;
        }

        int CountTreeNodes(const Window& window) {
            int n = 0;
            Window& win = const_cast<Window&>(window);
            win.VisitTree([&](Widget& w, int) {
                if (!w.isMovedFrom()) ++n;
            });
            return n;
        }

        void AppendRows(Widget* w, int depth, int index, int count,
                        const InspectorState& st, std::vector<NodeInfo>& rows) {
            if (!w || w->isMovedFrom()) return;
            const std::vector<Widget*>& kids = w->children();
            int kidCount = 0;
            for (Widget* c : kids)
                if (c && !c->isMovedFrom()) ++kidCount;
            const bool expanded = st.collapsed.find(w) == st.collapsed.end();
            rows.push_back(NodeInfo{ w, depth, index, count, kidCount > 0, expanded });
            if (kidCount == 0 || !expanded) return;
            int childIndex = 0;
            for (Widget* c : kids) {
                if (!c || c->isMovedFrom()) continue;
                AppendRows(c, depth + 1, childIndex++, kidCount, st, rows);
            }
        }

        void BuildRows(const Window& window, const InspectorState& st,
                       std::vector<NodeInfo>& rows) {
            rows.clear();
            std::vector<Widget*> roots;
            Window& win = const_cast<Window&>(window);
            win.VisitTree([&](Widget& w, int depth) {
                if (depth == 0 && !w.isMovedFrom()) roots.push_back(&w);
            });
            const int rootCount = static_cast<int>(roots.size());
            for (int i = 0; i < rootCount; ++i)
                AppendRows(roots[i], 0, i, rootCount, st, rows);
        }

        WindowState& EnsureWindowState(InspectorState& st, Window& win) {
            auto it = st.windows.find(&win);
            if (it == st.windows.end()) {
                WindowState ws;
                ws.win = &win;
                ws.width = win.width();
                ws.height = win.height();
                it = st.windows.emplace(&win, std::move(ws)).first;
            }
            return it->second;
        }

        WindowState* FindWindowState(InspectorState& st, const Window& win) {
            auto it = st.windows.find(const_cast<Window*>(&win));
            return it == st.windows.end() ? nullptr : &it->second;
        }

        // ------------------------------------------------------------------
        // Panel geometry
        // ------------------------------------------------------------------

        struct RectF {
            float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
            float right() const { return x + w; }
            float bottom() const { return y + h; }
            bool contains(float px, float py) const {
                return px >= x && px < x + w && py >= y && py < y + h;
            }
        };

        struct PanelLayout {
            float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f, pad = 8.0f;
            float titleY = 0.0f;
            float treeY = 0.0f, treeH = 0.0f;
            float propsTitleY = 0.0f, propsY = 0.0f, propsH = 0.0f;
            float perfTitleY = 0.0f, graphY = 0.0f, graphH = 0.0f, perfTextY = 0.0f;
            float btnY = 0.0f, btnH = 22.0f;
            RectF damageBtn, hideBtn, restoreBtn;
        };

        PanelLayout MakePanelLayout(int W, int H, const InspectorTheme& th) {
            PanelLayout L;
            const float wf = static_cast<float>(std::max(0, W));
            const float hf = static_cast<float>(std::max(0, H));
            float pw = th.panelWidth;
            if (pw > wf) pw = wf;
            if (pw < 160.0f) pw = std::min(wf, 160.0f);
            L.x = wf - pw;
            L.y = 0.0f;
            L.w = pw;
            L.h = std::min(hf, 480.0f);
            L.pad = 8.0f;

            float y = 6.0f;
            L.titleY = y;
            y += 22.0f;
            L.btnH = 22.0f;
            L.btnY = std::max(y, L.h - 8.0f - L.btnH);
            const float usable = std::max(0.0f, L.btnY - y - 8.0f);

            float treeBlock = std::clamp(usable * 0.30f, 50.0f, 170.0f);
            if (treeBlock > usable * 0.45f) treeBlock = usable * 0.45f;
            L.treeY = y + 16.0f;
            L.treeH = std::max(0.0f, treeBlock - 16.0f);
            y += treeBlock;

            const float perfBlock = 16.0f + 48.0f + 28.0f;
            L.perfTitleY = y;
            L.graphY = y + 16.0f;
            L.graphH = 48.0f;
            L.perfTextY = L.graphY + L.graphH + 3.0f;
            y += perfBlock;

            L.propsTitleY = y;
            L.propsY = y + 16.0f;
            L.propsH = std::max(0.0f, L.btnY - 6.0f - L.propsY);

            const float gap = 4.0f;
            const float btnW = std::max(0.0f, (pw - 2.0f * L.pad - 2.0f * gap) / 3.0f);
            const float bx = L.x + L.pad;
            L.damageBtn = { bx, L.btnY, btnW, L.btnH };
            L.hideBtn = { bx + btnW + gap, L.btnY, btnW, L.btnH };
            L.restoreBtn = { bx + 2.0f * (btnW + gap), L.btnY, btnW, L.btnH };
            return L;
        }

        float RowHeight(const InspectorTheme& th) {
            return std::max(kTreeRowMinHeight, static_cast<float>(th.fontSize) + 5.0f);
        }

        int VisibleTreeRows(const PanelLayout& L, const InspectorTheme& th) {
            return std::max(1, static_cast<int>(L.treeH / RowHeight(th)));
        }

        // ------------------------------------------------------------------
        // Paint helpers
        // ------------------------------------------------------------------

        // Overlay text is queued and flushed at the end of the overlay pass. The primary
        // path draws from a per-window single-page atlas (one texture => one draw batch,
        // four vertices per glyph). If no updatable texture store is available it falls
        // back to FrameCollector::AddTextBatch (sorted glyphs, still far cheaper than
        // per-glyph draw calls).
        bool BuildInspectorAtlas(InspectorState& st, unsigned pixelSize) {
            InspectorAtlas& a = st.atlas;
            const uint32_t fontEpoch = ftw::DefaultFontEpoch();
            if (a.ok && a.pixelSize == pixelSize && a.fontEpoch == fontEpoch) return true;
            a = InspectorAtlas{};
            a.pixelSize = pixelSize;
            a.fontEpoch = fontEpoch;

            auto faces = ftw::createDefaultFontFaces(pixelSize);
            if (faces.empty()) return false;

            const int W = a.width;
            const int H = a.height;
            a.rgba.assign(static_cast<std::size_t>(W) * H * 4u, 0);
            int penX = 1, penY = 1, rowH = 0;

            for (int code = 32; code <= 126; ++code) {
                AtlasCell cell;
                const char32_t cp = static_cast<char32_t>(code);
                ftw::FontFace* face = nullptr;
                for (auto& f : faces) {
                    if (f && f->hasGlyph(cp)) { face = f.get(); break; }
                }
                if (!face) {
                    a.cells[code - 32] = cell;
                    continue;
                }
                try {
                    const ftw::GlyphBitmap& bmp = face->loadGlyph(cp, true);
                    cell.advanceX = bmp.advanceX > 0 ? bmp.advanceX : face->advanceOf(cp);
                    if (bmp.width > 0 && bmp.height > 0) {
                        if (penX + bmp.width + 1 > W) {
                            penX = 1;
                            penY += rowH + 1;
                            rowH = 0;
                        }
                        if (penY + bmp.height + 1 <= H) {
                            for (int y = 0; y < bmp.height; ++y) {
                                const unsigned char* src =
                                    bmp.buffer.data() + static_cast<std::size_t>(y) * bmp.pitch;
                                unsigned char* dst = a.rgba.data() +
                                    (static_cast<std::size_t>(penY + y) * W + penX) * 4u;
                                for (int x = 0; x < bmp.width; ++x) {
                                    const unsigned char v = src[x];
                                    dst[x * 4 + 0] = v;
                                    dst[x * 4 + 1] = v;
                                    dst[x * 4 + 2] = v;
                                    dst[x * 4 + 3] = 255;
                                }
                            }
                            cell.x = penX;
                            cell.y = penY;
                            cell.w = bmp.width;
                            cell.h = bmp.height;
                            cell.bearingX = bmp.bearingX;
                            cell.bearingY = bmp.bearingY;
                            cell.valid = true;
                            penX += bmp.width + 2;
                            if (bmp.height > rowH) rowH = bmp.height;
                        }
                    }
                } catch (const std::exception&) {
                    // leave cell invalid; unknown glyphs render as '?'
                }
                a.cells[code - 32] = cell;
            }
            a.ok = true;
            return true;
        }

        bool EnsureWindowAtlas(InspectorState& st, WindowState& ws, FrameCollector& fc,
                               unsigned pixelSize) {
            if (ws.atlasFailed) return false;
            ImageStore* store = fc.GetImageStore();
            if (!store || !store->SupportsTextureUpdate()) {
                ws.atlasFailed = true;
                return false;
            }
            if (!BuildInspectorAtlas(st, pixelSize)) {
                ws.atlasFailed = true;
                return false;
            }
            ImageHandle h = static_cast<ImageHandle>(ws.atlasHandle);
            if (h == 0 || !store->Get(h)) {
                h = store->CreateMutableRgba(st.atlas.width, st.atlas.height);
                if (!h) {
                    ws.atlasFailed = true;
                    return false;
                }
                ws.atlasHandle = static_cast<unsigned>(h);
                ws.atlasPixelSize = 0;
            }
            if (ws.atlasPixelSize != pixelSize) {
                if (!store->UpdateTextureRgba(h, 0, 0, st.atlas.width, st.atlas.height,
                        st.atlas.rgba.data(), st.atlas.width * 4)) {
                    ws.atlasFailed = true;
                    return false;
                }
                ws.atlasPixelSize = pixelSize;
            }
            return true;
        }

        // Decodes one UTF-8 code point; advances p. Invalid bytes yield '?'.
        uint32_t NextCodePoint(const char*& p, const char* end) {
            const unsigned char c = static_cast<unsigned char>(*p);
            if (c < 0x80) {
                ++p;
                return c;
            }
            if ((c & 0xE0) == 0xC0 && p + 1 < end) {
                const uint32_t cp = ((c & 0x1Fu) << 6) |
                    (static_cast<unsigned char>(p[1]) & 0x3Fu);
                p += 2;
                return cp;
            }
            if ((c & 0xF0) == 0xE0 && p + 2 < end) {
                const uint32_t cp = ((c & 0x0Fu) << 12) |
                    ((static_cast<unsigned char>(p[1]) & 0x3Fu) << 6) |
                    (static_cast<unsigned char>(p[2]) & 0x3Fu);
                p += 3;
                return cp;
            }
            if ((c & 0xF8) == 0xF0 && p + 3 < end) {
                const uint32_t cp = ((c & 0x07u) << 18) |
                    ((static_cast<unsigned char>(p[1]) & 0x3Fu) << 12) |
                    ((static_cast<unsigned char>(p[2]) & 0x3Fu) << 6) |
                    (static_cast<unsigned char>(p[3]) & 0x3Fu);
                p += 4;
                return cp;
            }
            ++p;
            return '?';
        }

        struct QueuedText {
            std::string text;
            FontDesc    font;
            float       x = 0.0f;
            float       y = 0.0f;   // baseline
            Color4f     color;
        };

        struct TextQueue {
            std::vector<QueuedText> items;

            void Add(const std::string& text, const FontDesc& font, float x, float baseline,
                     const Color4f& color) {
                if (text.empty()) return;
                QueuedText d;
                d.text = text;
                d.font = font;
                d.x = x;
                d.y = baseline;
                d.color = color;
                items.push_back(std::move(d));
            }

            void Flush(FrameCollector& fc, InspectorState& st, WindowState& ws) {
                if (items.empty()) return;
                const unsigned pixelSize =
                    items.front().font.pixelSize ? items.front().font.pixelSize : 12u;
                if (EnsureWindowAtlas(st, ws, fc, pixelSize)) {
                    const InspectorAtlas& a = st.atlas;
                    const ImageHandle h = static_cast<ImageHandle>(ws.atlasHandle);
                    for (const QueuedText& item : items) {
                        const char* p = item.text.c_str();
                        const char* end = p + item.text.size();
                        float penX = std::round(item.x);
                        const float baseline = std::round(item.y);
                        while (p < end) {
                            uint32_t cp = NextCodePoint(p, end);
                            if (cp < 32u || cp > 126u) cp = '?';
                            const AtlasCell& cell = a.cells[cp - 32u];
                            if (cell.valid) {
                                const float gx = penX + static_cast<float>(cell.bearingX);
                                const float gy = baseline - static_cast<float>(cell.bearingY);
                                const float u0 = static_cast<float>(cell.x) / static_cast<float>(a.width);
                                const float v0 = static_cast<float>(cell.y) / static_cast<float>(a.height);
                                const float u1 = static_cast<float>(cell.x + cell.w) / static_cast<float>(a.width);
                                const float v1 = static_cast<float>(cell.y + cell.h) / static_cast<float>(a.height);
                                fc.AddCoverageQuad(h, gx, gy,
                                    static_cast<float>(cell.w), static_cast<float>(cell.h),
                                    u0, v0, u1, v1, item.color);
                            }
                            penX += static_cast<float>(cell.advanceX > 0 ? cell.advanceX : 6);
                        }
                    }
                    items.clear();
                    return;
                }

                std::vector<FrameCollector::DeferredText> runs;
                runs.reserve(items.size());
                for (const QueuedText& item : items) {
                    FrameCollector::DeferredText d;
                    d.text = item.text;
                    d.font = item.font;
                    d.x = item.x;
                    d.y = item.y;
                    d.color = item.color;
                    runs.push_back(std::move(d));
                }
                fc.AddTextBatch(runs);
                items.clear();
            }
        };

        std::string TruncateToWidth(FrameCollector& fc, const std::string& s,
                                    const FontDesc& font, float maxW) {
            if (s.empty() || maxW <= 0.0f) return std::string();
            if (fc.MeasureText(s, font).width <= maxW) return s;
            std::size_t len = s.size();
            while (len > 0) {
                --len;
                while (len > 0 && (static_cast<unsigned char>(s[len]) & 0xC0) == 0x80)
                    --len;
                std::string candidate = s.substr(0, len);
                candidate += "...";
                if (fc.MeasureText(candidate, font).width <= maxW) return candidate;
            }
            return std::string("...");
        }

        void DrawBorder(FrameCollector& fc, float x, float y, float w, float h,
                        float t, const Color4f& c) {
            if (w <= 0.0f || h <= 0.0f || t <= 0.0f) return;
            fc.AddFlatRect(x, y, w, t, c);
            fc.AddFlatRect(x, y + h - t, w, t, c);
            fc.AddFlatRect(x, y, t, h, c);
            fc.AddFlatRect(x + w - t, y, t, h, c);
        }

        float DrawTextLine(FrameCollector& fc, TextQueue& tq, const std::string& text,
                           float x, float yTop, const FontDesc& font, const Color4f& color,
                           float maxW = 0.0f) {
            const std::string shown = (maxW > 0.0f)
                ? TruncateToWidth(fc, text, font, maxW) : text;
            const TextMetrics tm = fc.MeasureText(shown, font);
            const float h = (tm.height > 0.0f) ? tm.height : static_cast<float>(font.pixelSize) + 2.0f;
            if (!shown.empty())
                tq.Add(shown, font, x, yTop + tm.ascent, color);
            return h;
        }

        void DrawButton(FrameCollector& fc, TextQueue& tq, const RectF& r,
                        const std::string& label, bool active, const InspectorTheme& th,
                        const FontDesc& font) {
            if (r.w <= 0.0f || r.h <= 0.0f) return;
            const Color4f bg = active ? th.accent.withAlpha(0.75f) : th.rowHover;
            fc.AddFlatRect(r.x, r.y, r.w, r.h, bg);
            DrawBorder(fc, r.x, r.y, r.w, r.h, 1.0f, th.border);
            const std::string shown = TruncateToWidth(fc, label, font, std::max(4.0f, r.w - 4.0f));
            const TextMetrics tm = fc.MeasureText(shown, font);
            const float tx = r.x + std::max(2.0f, (r.w - tm.width) * 0.5f);
            const float thLine = (tm.height > 0.0f) ? tm.height : static_cast<float>(font.pixelSize) + 2.0f;
            const float ty = r.y + std::max(1.0f, (r.h - thLine) * 0.5f);
            tq.Add(shown, font, tx, ty + tm.ascent, active ? Color4f::White() : th.panelText);
        }

        std::string ColorHex(const Color4f& c) {
            auto ch = [](float v) {
                if (v < 0.0f) v = 0.0f;
                if (v > 1.0f) v = 1.0f;
                return static_cast<unsigned>(v * 255.0f + 0.5f);
            };
            char buf[16];
            std::snprintf(buf, sizeof(buf), "#%02X%02X%02X", ch(c.r), ch(c.g), ch(c.b));
            return buf;
        }

        std::string SanitizeOneLine(std::string s, std::size_t maxLen = 96) {
            for (char& c : s) {
                if (c == '\n' || c == '\r' || c == '\t') c = ' ';
            }
            if (s.size() > maxLen) {
                // Byte truncation is acceptable for a debug label; strip a trailing partial
                // UTF-8 sequence so the font layout never sees invalid bytes.
                s.resize(maxLen);
                while (!s.empty() &&
                       (static_cast<unsigned char>(s.back()) & 0xC0) == 0x80)
                    s.pop_back();
                if (!s.empty() && (static_cast<unsigned char>(s.back()) & 0x80))
                    s.pop_back();
                s += "...";
            }
            return s;
        }

        bool WidgetHitsAtCenter(Window& win, const Widget& w) {
            if (!w.isVisible() || !w.isEnabled() || w.isMovedFrom()) return false;
            const float cx = w.x() + w.width() * 0.5f;
            const float cy = w.y() + w.height() * 0.5f;
            Widget* hit = WindowAccess::HitTest(win, cx, cy);
            for (Widget* p = hit; p; p = p->parent()) {
                if (p == &w) return true;
            }
            return false;
        }

        void DrawWidgetLabel(FrameCollector& fc, TextQueue& tq, const Window& win,
                             const Widget& w, const InspectorTheme& th, const FontDesc& font,
                             int W, int H, float panelX, bool lockedTag) {
            (void)win;
            if (w.isMovedFrom()) return;
            const std::string name = WidgetLabel(w);
            const std::string cls = ShortWidgetClass(w);
            char geom[128];
            std::snprintf(geom, sizeof(geom), "x=%.0f y=%.0f w=%.0f h=%.0f",
                          static_cast<double>(w.x()), static_cast<double>(w.y()),
                          static_cast<double>(w.width()), static_cast<double>(w.height()));
            const std::string line1 = name + " " + cls + (lockedTag ? " *" : "");
            const std::string line2 = geom;
            const std::string line3 = ParentChain(w);

            const TextMetrics m1 = fc.MeasureText(line1, font);
            const TextMetrics m2 = fc.MeasureText(line2, font);
            const TextMetrics m3 = fc.MeasureText(line3, font);
            const float boxW = std::min(std::max({ m1.width, m2.width, m3.width }) + 12.0f,
                                        std::max(60.0f, panelX - 12.0f));
            const float lineH = std::max(static_cast<float>(font.pixelSize) + 3.0f,
                                         std::max(m1.height, std::max(m2.height, m3.height)));
            const float boxH = lineH * 3.0f + 8.0f;
            const float maxX = std::max(4.0f, panelX - boxW - 4.0f);
            float bx = std::clamp(w.x(), 4.0f, maxX);
            float by = w.y() - boxH - 4.0f;
            if (by < 4.0f) by = w.y() + w.height() + 4.0f;
            const float maxY = std::max(4.0f, static_cast<float>(H) - boxH - 4.0f);
            by = std::clamp(by, 4.0f, maxY);
            bx = std::clamp(bx, 4.0f, std::max(4.0f, static_cast<float>(W) - boxW - 4.0f));
            if (bx + boxW > panelX) bx = std::max(4.0f, panelX - boxW - 4.0f);

            fc.AddFlatRect(bx, by, boxW, boxH, th.panelBg);
            DrawBorder(fc, bx, by, boxW, boxH, 1.0f,
                       lockedTag ? th.lockedBorder : th.hoverBorder);
            const float textW = std::max(4.0f, boxW - 12.0f);
            const std::string s1 = TruncateToWidth(fc, line1, font, textW);
            const std::string s2 = TruncateToWidth(fc, line2, font, textW);
            const std::string s3 = TruncateToWidth(fc, line3, font, textW);
            float ty = by + 4.0f;
            tq.Add(s1, font, bx + 6.0f, ty + fc.MeasureText(s1, font).ascent,
                   lockedTag ? th.lockedBorder : th.panelText);
            ty += lineH;
            tq.Add(s2, font, bx + 6.0f, ty + fc.MeasureText(s2, font).ascent, th.panelText);
            ty += lineH;
            tq.Add(s3, font, bx + 6.0f, ty + fc.MeasureText(s3, font).ascent, th.muted);
        }

        std::string DescribeStyle(const Widget& w) {
            std::string out;
            if (const auto* box = dynamic_cast<const BoxWidget*>(&w)) {
                const BoxStyle& b = box->box();
                const ColorSet& n = b.colors.get(WidgetState::Normal);
                char buf[128];
                std::snprintf(buf, sizeof(buf), "bg=%s bd=%s bw=%.0f r=%.0f",
                              ColorHex(n.background).c_str(), ColorHex(n.border).c_str(),
                              static_cast<double>(b.border.width[0]),
                              static_cast<double>(b.customRadius));
                out = buf;
            }
            if (const auto* tw = dynamic_cast<const TextWidget*>(&w)) {
                const TextStyle& ts = tw->textStyle();
                char buf[80];
                std::snprintf(buf, sizeof(buf), " f=%upx/%u%s",
                              ts.font.pixelSize, static_cast<unsigned>(ts.font.weight),
                              ts.font.italic ? "i" : "");
                out += buf;
            }
            if (out.empty()) out = "style=none";
            return out;
        }

        std::string DescribePadding(const Widget& w) {
            char buf[128];
            if (const auto* box = dynamic_cast<const BoxWidget*>(&w)) {
                const Padding& p = box->box().padding;
                std::snprintf(buf, sizeof(buf), "pad=%.0f,%.0f,%.0f,%.0f",
                              static_cast<double>(p.left), static_cast<double>(p.top),
                              static_cast<double>(p.right), static_cast<double>(p.bottom));
            } else if (const auto* lb = dynamic_cast<const LayoutBase*>(&w)) {
                const LayoutPadding& p = lb->padding();
                std::snprintf(buf, sizeof(buf), "pad=%.0f,%.0f,%.0f,%.0f",
                              static_cast<double>(p.left), static_cast<double>(p.top),
                              static_cast<double>(p.right), static_cast<double>(p.bottom));
            } else {
                std::snprintf(buf, sizeof(buf), "pad=0,0,0,0");
            }
            const Margin& m = w.margin();
            char more[96];
            std::snprintf(more, sizeof(more), " mar=%.0f,%.0f,%.0f,%.0f",
                          static_cast<double>(m.left), static_cast<double>(m.top),
                          static_cast<double>(m.right), static_cast<double>(m.bottom));
            return std::string(buf) + more;
        }

        std::string DescribeText(const Widget& w) {
            if (const auto* tw = dynamic_cast<const TextWidget*>(&w)) {
                const std::string& t = tw->Text();
                if (t.empty()) return "text=\"\"";
                return "text=\"" + SanitizeOneLine(t, 48) + "\"";
            }
            return std::string("text=-");
        }

        std::string DescribeEvents(const Widget& w, Window& win, int zIndex, int zCount, int depth) {
            char buf[128];
            const bool hits = WidgetHitsAtCenter(win, w);
            std::snprintf(buf, sizeof(buf),
                          "z=%d/%d d=%d hit=%d drag=%d drop=%d fd=%d",
                          zIndex, zCount, depth,
                          hits ? 1 : 0, w.isDragEnabled() ? 1 : 0,
                          w.isDropTarget() ? 1 : 0, w.acceptsFileDrop() ? 1 : 0);
            return buf;
        }

        // ------------------------------------------------------------------
        // Panel drawing
        // ------------------------------------------------------------------

        void DrawPanel(FrameCollector& fc, TextQueue& tq, Window& win, InspectorState& st,
                       WindowState& ws, PanelLayout& L, const InspectorTheme& th,
                       const FontDesc& font, const FontDesc& fontBold, int W, int H) {
            const float innerMaxW = std::max(8.0f, L.w - 2.0f * L.pad);
            fc.PushClip(L.x, L.y, L.w, L.h);
            fc.AddFlatRect(L.x, L.y, L.w, L.h, th.panelBg);
            fc.AddFlatRect(L.x, L.y, 1.0f, L.h, th.border);

            DrawTextLine(fc, tq, "Inspector", L.x + L.pad, L.titleY, fontBold,
                         th.panelText, innerMaxW - 40.0f);
            {
                const std::string hint = "F12";
                const TextMetrics tm = fc.MeasureText(hint, font);
                tq.Add(hint, font, L.x + L.w - L.pad - tm.width,
                       L.titleY + tm.ascent, th.muted);
            }

            // ---- Tree view ----
            {
                std::vector<NodeInfo> rows;
                BuildRows(win, st, rows);
                const float rowH = RowHeight(th);
                const int visibleRows = VisibleTreeRows(L, th);
                const int maxScroll = std::max(0, static_cast<int>(rows.size()) - visibleRows);
                ws.treeScroll = std::clamp(ws.treeScroll, 0, maxScroll);
                char title[64];
                std::snprintf(title, sizeof(title), "Tree %d", static_cast<int>(rows.size()));
                DrawTextLine(fc, tq, title, L.x + L.pad, L.treeY - 16.0f, font, th.muted,
                             innerMaxW);

                if (L.treeH > 4.0f) {
                    const float innerX = L.x + 6.0f;
                    const float innerW = std::max(0.0f, L.w - 12.0f);
                    for (int i = ws.treeScroll;
                         i < static_cast<int>(rows.size()) && i < ws.treeScroll + visibleRows; ++i) {
                        const NodeInfo& row = rows[i];
                        if (!row.w || row.w->isMovedFrom()) continue;
                        const float y = L.treeY + static_cast<float>(i - ws.treeScroll) * rowH;
                        const bool selectedRow =
                            (st.selected == row.w && st.selectedWin == &win);
                        const bool hoverRow = ws.mouseInside &&
                            ws.mouseX >= innerX && ws.mouseX < innerX + innerW &&
                            ws.mouseY >= y && ws.mouseY < y + rowH;
                        if (selectedRow)
                            fc.AddFlatRect(innerX, y, innerW, rowH, th.rowSelected);
                        else if (hoverRow)
                            fc.AddFlatRect(innerX, y, innerW, rowH, th.rowHover);
                        const float indent = innerX + 4.0f + static_cast<float>(row.depth) * 12.0f;
                        if (row.hasChildren) {
                            const char* arrow = row.expanded ? "-" : "+";
                            const TextMetrics am = fc.MeasureText(arrow, font);
                            tq.Add(arrow, font, indent + 3.0f,
                                   y + (rowH + am.ascent) * 0.5f - 1.0f, th.muted);
                        }
                        std::string label;
                        if (!row.w->ObjectName().empty())
                            label = row.w->ObjectName();
                        else
                            label = ShortWidgetClass(*row.w);
                        if (!row.w->isVisible()) label += "*";
                        const float tx = indent + (row.hasChildren ? 12.0f : 0.0f);
                        const float availW = std::max(4.0f, innerX + innerW - tx - 2.0f);
                        const std::string shown = TruncateToWidth(fc, label, font, availW);
                        const TextMetrics tm = fc.MeasureText(shown, font);
                        const float ty = y + (rowH - std::max(tm.height, static_cast<float>(font.pixelSize))) * 0.5f;
                        tq.Add(shown, font, tx, ty + tm.ascent,
                               row.w->isVisible() ? th.panelText : th.muted);
                    }
                    if (rows.empty())
                        DrawTextLine(fc, tq, "(no widgets)", innerX + 4.0f, L.treeY + 2.0f,
                                     font, th.muted, innerW - 8.0f);
                }
            }

            // ---- Properties of selected widget ----
            {
                DrawTextLine(fc, tq, "Properties", L.x + L.pad, L.propsTitleY, font, th.muted,
                             innerMaxW);
                std::vector<std::string> lines;
                Widget* sel = st.selected;
                if (sel && st.selectedWin == &win && !sel->isMovedFrom()) {
                    const Widget& w = *sel;
                    lines.push_back(std::string("name=") + WidgetLabel(w) +
                                    " " + ShortWidgetClass(w));
                    {
                        char b[96];
                        std::snprintf(b, sizeof(b), "vis=%d en=%d foc=%d",
                                      w.isVisible() ? 1 : 0, w.isEnabled() ? 1 : 0,
                                      w.hasFocus() ? 1 : 0);
                        lines.push_back(b);
                    }
                    {
                        char b[128];
                        std::snprintf(b, sizeof(b), "geom %.0f,%.0f %.0fx%.0f",
                                      static_cast<double>(w.x()), static_cast<double>(w.y()),
                                      static_cast<double>(w.width()), static_cast<double>(w.height()));
                        lines.push_back(b);
                    }
                    lines.push_back(DescribePadding(w));
                    int zIndex = 0, zCount = 0, depth = 0;
                    if (const Widget* parent = w.parent()) {
                        const auto& sibs = parent->children();
                        zCount = static_cast<int>(sibs.size());
                        for (std::size_t i = 0; i < sibs.size(); ++i)
                            if (sibs[i] == &w) { zIndex = static_cast<int>(i); break; }
                        for (const Widget* p = parent; p; p = p->parent()) ++depth;
                    } else {
                        std::vector<Widget*> roots;
                        const_cast<Window&>(win).VisitTree([&](Widget& r, int d) {
                            if (d == 0) roots.push_back(&r);
                        });
                        zCount = static_cast<int>(roots.size());
                        for (std::size_t i = 0; i < roots.size(); ++i)
                            if (roots[i] == &w) { zIndex = static_cast<int>(i); break; }
                    }
                    lines.push_back(DescribeEvents(w, win, zIndex, zCount, depth));
                    {
                        char b[200];
                        double canvasMs = -1.0;
                        if (const auto* cv = dynamic_cast<const CanvasView*>(&w))
                            canvasMs = cv->lastFrameMs();
                        if (canvasMs >= 0.0)
                            std::snprintf(b, sizeof(b),
                                          "frameMs=%.2f node=%.3f cv=%.2f",
                                          ws.lastFrameMs, ws.selectedPaintMs, canvasMs);
                        else
                            std::snprintf(b, sizeof(b), "frameMs=%.2f node=%.3f",
                                          ws.lastFrameMs, ws.selectedPaintMs);
                        lines.push_back(b);
                    }
                    lines.push_back(SanitizeOneLine(DescribeText(w), 72));
                    lines.push_back(SanitizeOneLine(DescribeStyle(w), 72));
                    lines.push_back(SanitizeOneLine(ParentChain(w), 72));
                } else {
                    lines.push_back("click a widget or a tree row to inspect");
                }
                if (L.propsH > 4.0f) {
                    const float lineH = std::max(static_cast<float>(font.pixelSize) + 2.0f,
                                                 static_cast<float>(th.fontSize) + 4.0f);
                    float ty = L.propsY;
                    for (const std::string& s : lines) {
                        if (ty + lineH > L.propsY + L.propsH) break;
                        DrawTextLine(fc, tq, s, L.x + L.pad, ty, font, th.panelText, innerMaxW);
                        ty += lineH;
                    }
                }
            }

            // ---- Performance section ----
            {
                DrawTextLine(fc, tq, "Perf", L.x + L.pad, L.perfTitleY, font, th.muted,
                             innerMaxW);
                const float gx = L.x + L.pad;
                const float gw = std::max(0.0f, L.w - 2.0f * L.pad);
                if (L.graphH > 4.0f && gw > 4.0f) {
                    fc.AddFlatRect(gx, L.graphY, gw, L.graphH, th.graphBg);
                    DrawBorder(fc, gx, L.graphY, gw, L.graphH, 1.0f, th.border);
                    const int samples = ws.frameCount;
                    const float slot = gw / static_cast<float>(kMaxFrameSamples);
                    const float barW = std::max(1.0f, slot - 0.5f);
                    for (int i = 0; i < samples; ++i) {
                        const int idx = (ws.frameHead - samples + i + kMaxFrameSamples * 2) % kMaxFrameSamples;
                        const double ms = ws.frameSamples[idx];
                        const float frac = static_cast<float>(std::clamp(ms / 33.3, 0.0, 1.0));
                        const float bh = std::max(1.0f, frac * (L.graphH - 2.0f));
                        const float bx = gx + 1.0f + static_cast<float>(kMaxFrameSamples - samples + i) * slot;
                        fc.AddFlatRect(bx, L.graphY + L.graphH - 1.0f - bh, barW, bh,
                                       ms > 16.7 ? th.damageBorder : th.graphLine);
                    }
                }
                char b[160];
                std::snprintf(b, sizeof(b),
                              "frame=%.2f w=%d d=%d dmg=%d",
                              ws.lastFrameMs, ws.widgetCount, ws.drawCommands, ws.damageCount);
                DrawTextLine(fc, tq, b, L.x + L.pad, L.perfTextY, font, th.panelText, innerMaxW);
                char b2[128];
                std::snprintf(b2, sizeof(b2), "node=%.3f n=%d h=%d",
                              ws.selectedPaintMs,
                              ws.frameCount, static_cast<int>(st.hidden.size()));
                DrawTextLine(fc, tq, b2, L.x + L.pad, L.perfTextY + 14.0f, font, th.muted,
                             innerMaxW);
            }

            // ---- Buttons ----
            DrawButton(fc, tq, L.damageBtn, st.showDamage ? "dmg on" : "dmg off",
                       st.showDamage, th, font);
            DrawButton(fc, tq, L.hideBtn, "hide", false, th, font);
            DrawButton(fc, tq, L.restoreBtn, "restore", false, th, font);

            fc.PopClip();
        }

        // ------------------------------------------------------------------
        // Input handling internals
        // ------------------------------------------------------------------

        void ClearSelectionState(InspectorState& st) {
            st.selected = nullptr;
            st.selectedWin = nullptr;
            st.locked = false;
        }

        bool PanelPress(InspectorState& st, Window& win, PanelLayout& L, float x, float y) {
            if (L.damageBtn.contains(x, y)) {
                st.showDamage = !st.showDamage;
                return true;
            }
            if (L.hideBtn.contains(x, y)) {
                Inspector::HideSelected();
                return true;
            }
            if (L.restoreBtn.contains(x, y)) {
                Inspector::RestoreHidden();
                return true;
            }
            if (y >= L.treeY && y < L.treeY + L.treeH &&
                x >= L.x + 6.0f && x < L.x + L.w - 6.0f) {
                InspectorTheme th;
                ResolveThemeForWindow(win, st, th);
                std::vector<NodeInfo> rows;
                BuildRows(win, st, rows);
                const float rowH = RowHeight(th);
                const int visibleRows = VisibleTreeRows(L, th);
                const int maxScroll = std::max(0, static_cast<int>(rows.size()) - visibleRows);
                WindowState& ws = EnsureWindowState(st, win);
                ws.treeScroll = std::clamp(ws.treeScroll, 0, maxScroll);
                const int rowIndex = static_cast<int>((y - L.treeY) / rowH) + ws.treeScroll;
                if (rowIndex >= 0 && rowIndex < static_cast<int>(rows.size())) {
                    const NodeInfo& row = rows[rowIndex];
                    Widget* w = row.w;
                    if (w && !w->isMovedFrom()) {
                        const float innerX = L.x + 6.0f;
                        const float indent = innerX + 4.0f + static_cast<float>(row.depth) * 12.0f;
                        if (row.hasChildren && x >= indent - 4.0f && x <= indent + 12.0f) {
                            if (st.collapsed.find(w) == st.collapsed.end())
                                st.collapsed.insert(w);
                            else
                                st.collapsed.erase(w);
                        } else {
                            st.selected = w;
                            st.selectedWin = &win;
                            st.locked = true;
                        }
                    }
                }
            }
            return true;
        }

        bool EnsureAliveSelection(InspectorState& st) {
            if (!st.selected) return false;
            if (st.selected->isMovedFrom() || !st.selectedWin ||
                !WidgetAliveInWindow(*st.selectedWin, st.selected)) {
                ClearSelectionState(st);
                return false;
            }
            return true;
        }

        void RestoreHiddenInternal(InspectorState& st) {
            for (HiddenEntry& e : st.hidden) {
                if (!e.w || e.w->isMovedFrom() || !e.win) continue;
                if (!WidgetAliveInWindow(*e.win, e.w)) continue;
                e.w->SetVisible(e.previousVisible);
            }
            st.hidden.clear();
        }

    } // namespace

    // ==================================================================
    // InspectorTheme
    // ==================================================================

    InspectorTheme InspectorTheme::FromTheme(const Theme& theme) {
        InspectorTheme t;
        t.followTheme = false;
        t.panelBg = theme.surface.withAlpha(0.95f);
        t.panelText = theme.text;
        t.muted = theme.muted;
        t.border = theme.border;
        t.accent = theme.primary;
        t.hoverBorder = theme.warning;
        t.lockedBorder = theme.success;
        t.damageBorder = theme.danger;
        t.damageFill = theme.danger.withAlpha(0.18f);
        t.rowHover = theme.primary.withAlpha(0.12f);
        t.rowSelected = theme.primary.withAlpha(0.30f);
        t.graphLine = theme.primary;
        t.graphBg = theme.text.withAlpha(0.10f);
        t.fontSize = std::clamp<unsigned>(theme.fontS, 10u, 16u);
        return t;
    }

    // ==================================================================
    // Inspector public API
    // ==================================================================

    bool Inspector::IsEnabled() {
        return g_enabled.load(std::memory_order_relaxed);
    }

    void Inspector::SetEnabled(bool enabled) {
        const bool was = g_enabled.load(std::memory_order_relaxed);
        if (was == enabled) return;

        if (enabled) {
            if (!g_state) g_state = std::make_unique<InspectorState>();
            g_enabled.store(true, std::memory_order_release);
            InspectorDetail::RequestRedrawAllWindows();
        } else {
            if (g_state) {
                RestoreHiddenInternal(*g_state);
                g_state.reset();
            }
            g_enabled.store(false, std::memory_order_release);
            InspectorDetail::RequestRedrawAllWindows();
        }
    }

    void Inspector::Toggle() {
        SetEnabled(!IsEnabled());
    }

    void Inspector::SetTheme(const InspectorTheme& theme) {
        g_theme = theme;
        g_themeSet = true;
        if (g_state) {
            g_state->theme = theme;
            g_state->themeSet = true;
        }
        if (IsEnabled()) InspectorDetail::RequestRedrawAllWindows();
    }

    const InspectorTheme& Inspector::CurrentTheme() {
        return g_theme;
    }

    Widget* Inspector::HoveredWidget() {
        return g_state ? g_state->hovered : nullptr;
    }

    Widget* Inspector::SelectedWidget() {
        if (!g_state) return nullptr;
        if (!EnsureAliveSelection(*g_state)) return nullptr;
        return g_state->selected;
    }

    Window* Inspector::SelectedWindow() {
        if (!g_state) return nullptr;
        if (!EnsureAliveSelection(*g_state)) return nullptr;
        return g_state->selectedWin;
    }

    bool Inspector::IsLocked() {
        return g_state && g_state->locked;
    }

    void Inspector::SelectWidget(Widget* widget) {
        if (!g_state) return;
        if (!widget || widget->isMovedFrom()) return;
        Window* win = widget->window();
        if (!win) return;
        g_state->selected = widget;
        g_state->selectedWin = win;
        g_state->locked = true;
        if (IsEnabled()) InspectorDetail::RequestRedrawAllWindows();
    }

    void Inspector::ClearSelection() {
        if (!g_state) return;
        ClearSelectionState(*g_state);
        if (IsEnabled()) InspectorDetail::RequestRedrawAllWindows();
    }

    void Inspector::ExpandAll(Window& window) {
        if (!g_state) return;
        int n = 0;
        window.VisitTree([&](Widget& w, int) {
            if (!w.isMovedFrom()) { g_state->collapsed.erase(&w); ++n; }
        });
        (void)n;
        if (IsEnabled()) InspectorDetail::RequestRedrawAllWindows();
    }

    void Inspector::CollapseAll(Window& window) {
        if (!g_state) return;
        window.VisitTree([&](Widget& w, int depth) {
            if (w.isMovedFrom()) return;
            if (depth == 0 && !w.children().empty()) g_state->collapsed.insert(&w);
        });
        if (IsEnabled()) InspectorDetail::RequestRedrawAllWindows();
    }

    bool Inspector::IsExpanded(const Widget* widget) {
        if (!g_state || !widget) return true;
        if (widget->isMovedFrom()) return true;
        return g_state->collapsed.find(widget) == g_state->collapsed.end();
    }

    void Inspector::SetExpanded(const Widget* widget, bool expanded) {
        if (!g_state || !widget || widget->isMovedFrom()) return;
        if (expanded) g_state->collapsed.erase(widget);
        else g_state->collapsed.insert(widget);
        if (IsEnabled()) InspectorDetail::RequestRedrawAllWindows();
    }

    void Inspector::ToggleExpanded(const Widget* widget) {
        if (!g_state || !widget) return;
        SetExpanded(widget, !IsExpanded(widget));
    }

    int Inspector::NodeCount(const Window& window) {
        return CountTreeNodes(window);
    }

    int Inspector::VisibleRowCount(const Window& window) {
        if (!g_state) {
            // Even with the inspector off, report the expanded-row count.
            static InspectorState dummy;
            std::vector<NodeInfo> rows;
            BuildRows(window, dummy, rows);
            return static_cast<int>(rows.size());
        }
        std::vector<NodeInfo> rows;
        BuildRows(window, *g_state, rows);
        return static_cast<int>(rows.size());
    }

    bool Inspector::SetSelectedVisible(bool visible) {
        if (!g_state) return false;
        if (!EnsureAliveSelection(*g_state)) return false;
        Widget* w = g_state->selected;
        Window* win = g_state->selectedWin;
        if (!w || !win) return false;

        if (!visible) {
            bool had = false;
            for (HiddenEntry& e : g_state->hidden) {
                if (e.win == win && e.w == w) { had = true; break; }
            }
            if (!had) g_state->hidden.push_back(HiddenEntry{ win, w, w->isVisible() });
            w->SetVisible(false);
        } else {
            for (HiddenEntry& e : g_state->hidden) {
                if (e.win == win && e.w == w) {
                    e.previousVisible = true;
                    break;
                }
            }
            w->SetVisible(true);
            g_state->hidden.erase(
                std::remove_if(g_state->hidden.begin(), g_state->hidden.end(),
                    [&](const HiddenEntry& e) { return e.win == win && e.w == w; }),
                g_state->hidden.end());
        }
        if (IsEnabled()) InspectorDetail::RequestRedrawAllWindows();
        return true;
    }

    bool Inspector::HideSelected() {
        return SetSelectedVisible(false);
    }

    bool Inspector::RestoreHidden() {
        if (!g_state) return false;
        const bool any = !g_state->hidden.empty();
        RestoreHiddenInternal(*g_state);
        if (IsEnabled()) InspectorDetail::RequestRedrawAllWindows();
        return any;
    }

    int Inspector::HiddenCount() {
        return g_state ? static_cast<int>(g_state->hidden.size()) : 0;
    }

    bool Inspector::SetShowDamage(bool on) {
        if (!g_state) return false;
        g_state->showDamage = on;
        if (IsEnabled()) InspectorDetail::RequestRedrawAllWindows();
        return g_state->showDamage;
    }

    bool Inspector::ShowDamage() {
        return g_state && g_state->showDamage;
    }

    int Inspector::DamageRectCount(const Window& window) {
        if (!g_state) return 0;
        WindowState* ws = FindWindowState(*g_state, window);
        return ws ? ws->damageCount : 0;
    }

    double Inspector::LastFrameMs(const Window& window) {
        if (!g_state) return 0.0;
        WindowState* ws = FindWindowState(*g_state, window);
        return ws ? ws->lastFrameMs : 0.0;
    }

    double Inspector::SelectedPaintMs() {
        if (!g_state || !g_state->selectedWin) return -1.0;
        WindowState* ws = FindWindowState(*g_state, *g_state->selectedWin);
        return ws ? ws->selectedPaintMs : -1.0;
    }

    int Inspector::DrawCommandCount(const Window& window) {
        if (!g_state) return 0;
        WindowState* ws = FindWindowState(*g_state, window);
        return ws ? ws->drawCommands : 0;
    }

    int Inspector::FrameSampleCount() {
        if (!g_state || !g_state->selectedWin) {
            if (!g_state) return 0;
            // Return samples from the most recently updated window, if any.
            int best = -1;
            for (const auto& kv : g_state->windows)
                best = std::max(best, kv.second.frameCount);
            return best < 0 ? 0 : best;
        }
        WindowState* ws = FindWindowState(*g_state, *g_state->selectedWin);
        if (ws) return ws->frameCount;
        int best = 0;
        for (const auto& kv : g_state->windows)
            best = std::max(best, kv.second.frameCount);
        return best;
    }

    double Inspector::FrameSampleMs(int index) {
        if (!g_state) return 0.0;
        WindowState* ws = g_state->selectedWin
            ? FindWindowState(*g_state, *g_state->selectedWin) : nullptr;
        if (!ws) {
            for (auto& kv : g_state->windows)
                if (kv.second.frameCount > 0) { ws = &kv.second; break; }
        }
        if (!ws || index < 0 || index >= ws->frameCount) return 0.0;
        const int idx = (ws->frameHead - ws->frameCount + index + kMaxFrameSamples * 2) % kMaxFrameSamples;
        return ws->frameSamples[idx];
    }

    // ==================================================================
    // Internal hooks (ZeInspectorInternal.h)
    // ==================================================================

    namespace InspectorDetail {

        void BeginFrame(Window& win, int width, int height) {
            if (!g_enabled || !g_state) return;
            WindowState& ws = EnsureWindowState(*g_state, win);
            ws.width = width;
            ws.height = height;
            ws.damageRects.clear();
            ws.damageCount = 0;
            ws.selectedPaintMs = -1.0;
            ws.widgetCount = CountTreeNodes(win);
        }

        void RecordDamage(Window& win, const Widget& widget) {
            if (!g_enabled || !g_state) return;
            auto it = g_state->windows.find(&win);
            if (it == g_state->windows.end()) return;
            WindowState& ws = it->second;
            ++ws.damageCount;
            if (ws.damageRects.size() < static_cast<std::size_t>(kMaxDamageRects)) {
                const float w = widget.width();
                const float h = widget.height();
                if (w > 0.0f && h > 0.0f)
                    ws.damageRects.push_back(DamageRect{ widget.x(), widget.y(), w, h });
            }
        }

        void PaintOverlay(Window& win, FrameCollector& fc, int width, int height) {
            if (!g_enabled || !g_state) return;
            InspectorState& st = *g_state;
            WindowState& ws = EnsureWindowState(st, win);
            ws.width = width;
            ws.height = height;

            EnsureAliveSelection(st);
            if (st.hovered && (st.hovered->isMovedFrom() ||
                               !st.hoveredWin ||
                               !WidgetAliveInWindow(*st.hoveredWin, st.hovered))) {
                st.hovered = nullptr;
                st.hoveredWin = nullptr;
            }

            InspectorTheme th;
            ResolveThemeForWindow(win, st, th);
            const FontDesc font{ "", std::max(10u, th.fontSize), FontWeight::Normal, false };
            // Same weight as the body text so every panel glyph reuses the same glyph
            // textures (a second weight would double the distinct-glyph draw batches).
            const FontDesc fontBold = font;
            PanelLayout L = MakePanelLayout(width, height, th);

            fc.ResetClip();

            // ---- Damage rect visualization ----
            if (st.showDamage) {
                for (const DamageRect& r : ws.damageRects) {
                    fc.AddFlatRect(r.x, r.y, r.w, r.h, th.damageFill);
                    DrawBorder(fc, r.x, r.y, r.w, r.h, 1.0f, th.damageBorder);
                }
            }

            // ---- Locked selection highlight ----
            if (st.selected && st.selectedWin == &win && !st.selected->isMovedFrom()) {
                const Widget& w = *st.selected;
                const float wx = w.x(), wy = w.y(), ww = w.width(), wh = w.height();
                if (ww > 0.0f && wh > 0.0f) {
                    if (fc.AddDashedRect(wx - 1.0f, wy - 1.0f, ww + 2.0f, wh + 2.0f, 0.0f,
                                         2.0f, 6.0f, 4.0f, th.lockedBorder)) {
                        // dashed selection border emitted
                    } else {
                        DrawBorder(fc, wx - 1.0f, wy - 1.0f, ww + 2.0f, wh + 2.0f,
                                   2.0f, th.lockedBorder);
                    }
                }
            }

            // ---- Hover picker highlight ----
            if (st.hovered && st.hoveredWin == &win && !st.hovered->isMovedFrom() &&
                st.hovered != st.selected) {
                const Widget& w = *st.hovered;
                const float wx = w.x(), wy = w.y(), ww = w.width(), wh = w.height();
                if (ww > 0.0f && wh > 0.0f) {
                    fc.AddFlatRect(wx, wy, ww, wh, th.hoverBorder.withAlpha(0.08f));
                    DrawBorder(fc, wx - 1.0f, wy - 1.0f, ww + 2.0f, wh + 2.0f,
                               2.0f, th.hoverBorder);
                }
            }

            // ---- Panel ----
            TextQueue textQueue;
            DrawPanel(fc, textQueue, win, st, ws, L, th, font, fontBold, width, height);

            // ---- Picker labels ----
            if (st.hovered && st.hoveredWin == &win && !st.hovered->isMovedFrom()) {
                DrawWidgetLabel(fc, textQueue, win, *st.hovered, th, font, width, height, L.x, false);
            } else if (st.selected && st.selectedWin == &win && !st.selected->isMovedFrom()) {
                DrawWidgetLabel(fc, textQueue, win, *st.selected, th, font, width, height, L.x, true);
            }
            textQueue.Flush(fc, st, ws);
        }

        void EndFrame(Window& win, double frameMs, int widgetCount, int drawCommands) {
            if (!g_enabled || !g_state) return;
            WindowState& ws = EnsureWindowState(*g_state, win);
            ws.lastFrameMs = frameMs;
            ws.widgetCount = widgetCount;
            ws.drawCommands = drawCommands;
            ws.frameSamples[ws.frameHead] = frameMs;
            ws.frameHead = (ws.frameHead + 1) % kMaxFrameSamples;
            if (ws.frameCount < kMaxFrameSamples) ++ws.frameCount;
        }

        const Widget* SelectedForWindow(const Window& win) {
            if (!g_enabled || !g_state) return nullptr;
            if (!g_state->selected || g_state->selectedWin != &win) return nullptr;
            return g_state->selected;
        }

        void SetSelectedPaintMs(const Window& win, double ms) {
            if (!g_enabled || !g_state) return;
            WindowState* ws = FindWindowState(*g_state, win);
            if (ws) ws->selectedPaintMs = ms;
        }

        bool OnMouseMove(Window& win, float x, float y, KeyboardModifiers modifiers) {
            (void)modifiers;
            if (!g_enabled || !g_state) return false;
            InspectorState& st = *g_state;
            WindowState& ws = EnsureWindowState(st, win);
            ws.mouseX = x;
            ws.mouseY = y;
            ws.mouseInside = true;
            ws.width = win.width();
            ws.height = win.height();

            InspectorTheme th;
            ResolveThemeForWindow(win, st, th);
            const PanelLayout L = MakePanelLayout(ws.width, ws.height, th);
            if (x >= L.x && x < L.x + L.w && y >= L.y && y < L.y + L.h) {
                st.hovered = nullptr;
                st.hoveredWin = nullptr;
            } else {
                Widget* hit = WindowAccess::HitTest(win, x, y);
                if (hit && hit->isMovedFrom()) hit = nullptr;
                st.hovered = hit;
                st.hoveredWin = hit ? &win : nullptr;
            }
            return true;
        }

        bool OnMousePress(Window& win, float x, float y, MouseButton button,
                          KeyboardModifiers modifiers) {
            (void)button;
            (void)modifiers;
            if (!g_enabled || !g_state) return false;
            if (button != MouseButton::Left) return true;
            InspectorState& st = *g_state;
            WindowState& ws = EnsureWindowState(st, win);
            ws.mouseX = x;
            ws.mouseY = y;
            ws.width = win.width();
            ws.height = win.height();

            InspectorTheme th;
            ResolveThemeForWindow(win, st, th);
            PanelLayout L = MakePanelLayout(ws.width, ws.height, th);
            if (x >= L.x && x < L.x + L.w && y >= L.y && y < L.y + L.h) {
                PanelPress(st, win, L, x, y);
                return true;
            }
            Widget* hit = WindowAccess::HitTest(win, x, y);
            if (hit && hit->isMovedFrom()) hit = nullptr;
            st.hovered = hit;
            st.hoveredWin = hit ? &win : nullptr;
            if (hit) {
                st.selected = hit;
                st.selectedWin = &win;
                st.locked = true;
            } else {
                ClearSelectionState(st);
            }
            return true;
        }

        bool OnMouseRelease(Window& win, float x, float y, MouseButton button,
                            KeyboardModifiers modifiers) {
            (void)win; (void)x; (void)y; (void)button; (void)modifiers;
            return g_enabled && g_state != nullptr;
        }

        bool OnMouseWheel(Window& win, float x, float y, int wheelDelta,
                          KeyboardModifiers modifiers) {
            (void)modifiers;
            if (!g_enabled || !g_state) return false;
            InspectorState& st = *g_state;
            WindowState& ws = EnsureWindowState(st, win);
            ws.width = win.width();
            ws.height = win.height();
            InspectorTheme th;
            ResolveThemeForWindow(win, st, th);
            const PanelLayout L = MakePanelLayout(ws.width, ws.height, th);
            if (x >= L.x && x < L.x + L.w && y >= L.treeY && y < L.treeY + L.treeH) {
                std::vector<NodeInfo> rows;
                BuildRows(win, st, rows);
                const int visibleRows = VisibleTreeRows(L, th);
                const int maxScroll = std::max(0, static_cast<int>(rows.size()) - visibleRows);
                const int step = 3;
                ws.treeScroll += (wheelDelta > 0 ? -step : step);
                ws.treeScroll = std::clamp(ws.treeScroll, 0, maxScroll);
            }
            return true;
        }

        void OnWindowDestroyed(Window& win) {
            if (!g_state) return;
            InspectorState& st = *g_state;
            std::vector<const Widget*> addresses;
            win.VisitTree([&](Widget& w, int) {
                if (!w.isMovedFrom()) addresses.push_back(&w);
            });
            for (const Widget* p : addresses) {
                st.collapsed.erase(p);
                st.hidden.erase(
                    std::remove_if(st.hidden.begin(), st.hidden.end(),
                        [&](const HiddenEntry& e) { return e.win == &win && e.w == p; }),
                    st.hidden.end());
            }
            if (st.selectedWin == &win) ClearSelectionState(st);
            if (st.hoveredWin == &win) {
                st.hovered = nullptr;
                st.hoveredWin = nullptr;
            }
            st.windows.erase(&win);
        }

        void OnWidgetDetached(Window& win, const Widget* widget) {
            if (!g_state || !widget) return;
            InspectorState& st = *g_state;
            if (st.selected == widget && st.selectedWin == &win) ClearSelectionState(st);
            if (st.hovered == widget && st.hoveredWin == &win) {
                st.hovered = nullptr;
                st.hoveredWin = nullptr;
            }
            st.collapsed.erase(widget);
            st.hidden.erase(
                std::remove_if(st.hidden.begin(), st.hidden.end(),
                    [&](const HiddenEntry& e) { return e.win == &win && e.w == widget; }),
                st.hidden.end());
        }

        void OnSubtreeDetaching(Window& win, const Widget& root) {
            if (!g_state) return;
            InspectorState& st = *g_state;
            std::vector<const Widget*> addresses;
            std::vector<const Widget*> stack;
            stack.push_back(&root);
            while (!stack.empty()) {
                const Widget* w = stack.back();
                stack.pop_back();
                if (!w || w->isMovedFrom()) continue;
                addresses.push_back(w);
                for (Widget* c : w->children()) {
                    if (c && !c->isMovedFrom()) stack.push_back(c);
                }
            }
            for (const Widget* p : addresses) {
                if (st.selected == p && st.selectedWin == &win) ClearSelectionState(st);
                if (st.hovered == p && st.hoveredWin == &win) {
                    st.hovered = nullptr;
                    st.hoveredWin = nullptr;
                }
                st.collapsed.erase(p);
                st.hidden.erase(
                    std::remove_if(st.hidden.begin(), st.hidden.end(),
                        [&](const HiddenEntry& e) { return e.win == &win && e.w == p; }),
                    st.hidden.end());
            }
        }

    } // namespace InspectorDetail
} // namespace Kit
