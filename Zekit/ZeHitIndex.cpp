#include "pch.h"
#include "ZeHitIndex.h"
#include "include/ZeWidget.h"
#include "include/ZeLayoutBase.h"

#include <algorithm>
#include <atomic>
#include <cmath>

namespace Kit {

    namespace {
        std::atomic<uint64_t> g_hitIndexEpoch{ 1 };
    }

    uint64_t HitIndexEpochNow() {
        return g_hitIndexEpoch.load(std::memory_order_relaxed);
    }

    void BumpHitIndexEpoch() {
        g_hitIndexEpoch.fetch_add(1, std::memory_order_relaxed);
    }

    namespace detail {

        int HitIndex::CellIndex(float v) {
            return static_cast<int>(std::floor(v / kCellSize));
        }

        uint64_t HitIndex::HashKey(uint64_t k) {
            // splitmix64 finalizer
            k ^= k >> 30;
            k *= 0xbf58476d1ce4e5b9ULL;
            k ^= k >> 27;
            k *= 0x94d049bb133111ebULL;
            k ^= k >> 31;
            return k;
        }

        void HitIndex::CellInsert(Partition& part, uint64_t key, uint32_t entryIdx) {
            if (part.table.empty()) part.table.assign(1024, CellSlot{});
            else if ((part.nodes.size() + 1) * 4 > part.table.size() * 3) {
                // Rehash: move the existing key -> head chains into a bigger table.
                const std::size_t newSize = part.table.size() * 2;
                std::vector<CellSlot> fresh(newSize);
                const std::size_t mask = newSize - 1;
                for (const CellSlot& s : part.table) {
                    if (s.key1 == 0) continue;
                    std::size_t pos = static_cast<std::size_t>(HashKey(s.key1)) & mask;
                    while (fresh[pos].key1 != 0) pos = (pos + 1) & mask;
                    fresh[pos] = s;
                }
                part.table.swap(fresh);
            }

            const uint64_t key1 = key + 1;
            const std::size_t mask = part.table.size() - 1;
            std::size_t pos = static_cast<std::size_t>(HashKey(key1)) & mask;
            while (part.table[pos].key1 != 0 && part.table[pos].key1 != key1)
                pos = (pos + 1) & mask;

            CellNode node;
            node.entry = entryIdx;
            node.next = part.table[pos].head;
            part.nodes.push_back(node);
            if (part.table[pos].key1 == 0) part.table[pos].key1 = key1;
            part.table[pos].head = static_cast<uint32_t>(part.nodes.size());
        }

        uint32_t HitIndex::CellFind(const Partition& part, uint64_t key) {
            if (part.table.empty()) return 0;
            const uint64_t key1 = key + 1;
            const std::size_t mask = part.table.size() - 1;
            std::size_t pos = static_cast<std::size_t>(HashKey(key1)) & mask;
            while (part.table[pos].key1 != 0) {
                if (part.table[pos].key1 == key1) return part.table[pos].head;
                pos = (pos + 1) & mask;
            }
            return 0;
        }

        HitIndex::Partition& HitIndex::PartitionFor(Pass& pass, Widget* scrollOwner) {
            for (Partition& p : pass.parts)
                if (p.scrollOwner == scrollOwner) return p;
            pass.parts.push_back(Partition{});
            pass.parts.back().scrollOwner = scrollOwner;
            return pass.parts.back();
        }

        void HitIndex::Clear() {
            normal_ = Pass{};
            overlay_ = Pass{};
            built_ = false;
        }

        void HitIndex::AddEntry(Pass& pass, const Entry& e, Widget* scrollOwner,
                                bool forceBig, float minX, float minY,
                                float maxX, float maxY) {
            const float ww = maxX - minX;
            const float wh = maxY - minY;

            Partition& part = PartitionFor(pass, scrollOwner);

            const uint32_t idx = static_cast<uint32_t>(pass.entries.size());
            pass.entries.push_back(e);

            bool big = forceBig || !(ww > 0.0f) || !(wh > 0.0f)
                || !std::isfinite(minX) || !std::isfinite(minY)
                || !std::isfinite(ww) || !std::isfinite(wh)
                || std::fabs(minX) > 1e8f || std::fabs(minY) > 1e8f
                || ww > 1e8f || wh > 1e8f;
            int cx0 = 0, cy0 = 0, cx1 = 0, cy1 = 0;
            if (!big) {
                cx0 = CellIndex(minX);
                cy0 = CellIndex(minY);
                cx1 = CellIndex(maxX);
                cy1 = CellIndex(maxY);
                // Guard against absurd spans (and float overflow in the product).
                const long long nx = static_cast<long long>(cx1) - cx0 + 1;
                const long long ny = static_cast<long long>(cy1) - cy0 + 1;
                if (nx <= 0 || ny <= 0 || nx * ny > kMaxCellsPerWidget) big = true;
            }

            if (big) {
                part.big.push_back(idx);
                return;
            }
            for (int cy = cy0; cy <= cy1; ++cy) {
                for (int cx = cx0; cx <= cx1; ++cx) {
                    CellInsert(part, CellKey(cx, cy), idx);
                }
            }
        }

        void HitIndex::Walk(Widget* w, Widget* scrollOwner, uint32_t& seq,
                            bool inOverlay, const Widget* clipStop) {
            if (!w || !w->isVisible()) return;

            const uint32_t mySeq = seq++;
            bool overlay = inOverlay;
            const Widget* myStop = clipStop;
            bool overlayRootHere = false;
            if (!overlay && w->paintsOnTop()) {
                overlay = true;
                myStop = w;
                overlayRootHere = true;
            }
            Pass& pass = overlay ? overlay_ : normal_;

            float dx = 0.0f, dy = 0.0f;
            const bool scrolls = w->childContentOffset(dx, dy);
            Widget* childOwner = scrolls ? w : scrollOwner;

            // Linear-layout block: a layout whose children are all leaves is indexed as one
            // entry. Its children are resolved at query time by binary-searching the layout's
            // main-axis spans, so a long list never enters the grid entry-per-row.
            if (!w->children().empty() && w->childrenLeafOnly()) {
                if (auto* lb = dynamic_cast<LayoutBase*>(w)) {
                    const int axis = lb->linearSpanAxis();
                    const std::vector<LayoutBase::LinearSpan>& spans = lb->linearSpans();
                    const std::vector<Widget*>& kids = w->children();
                    if ((axis == 1 || axis == 2) && spans.size() == kids.size()) {
                        bool usable = true;
                        float minX = w->x();
                        float minY = w->y();
                        float maxX = minX + w->width();
                        float maxY = minY + w->height();
                        for (Widget* c : kids) {
                            if (!c) continue;
                            // Overlay children belong to the overlay pass; keep the generic walk.
                            if (c->paintsOnTop()) { usable = false; break; }
                            const float cx = c->x(), cy = c->y();
                            if (cx < minX) minX = cx;
                            if (cy < minY) minY = cy;
                            if (cx + c->width() > maxX) maxX = cx + c->width();
                            if (cy + c->height() > maxY) maxY = cy + c->height();
                        }
                        if (usable) {
                            for (const LayoutBase::LinearSpan& s : spans) {
                                if (axis == 1) {
                                    if (s.start < minY) minY = s.start;
                                    if (s.end > maxY) maxY = s.end;
                                } else {
                                    if (s.start < minX) minX = s.start;
                                    if (s.end > maxX) maxX = s.end;
                                }
                            }
                            AddEntry(pass, Entry{ w, myStop, mySeq, true }, childOwner,
                                     overlayRootHere, minX, minY, maxX, maxY);
                            return;
                        }
                    }
                }
            }

            AddEntry(pass, Entry{ w, myStop, mySeq, false }, scrollOwner, overlayRootHere,
                     w->x(), w->y(), w->x() + w->width(), w->y() + w->height());

            const std::vector<Widget*>& kids = w->children();
            for (Widget* c : kids)
                Walk(c, childOwner, seq, overlay, myStop);
        }

        void HitIndex::Build(const std::vector<Widget*>& roots, uint64_t epoch) {
            Clear();
            epoch_ = epoch;

            uint32_t seq = 1;
            for (Widget* r : roots)
                Walk(r, nullptr, seq, false, nullptr);

            built_ = true;
        }

        Widget* HitIndex::QueryPass(const Pass& pass, float x, float y) const {
            Widget* bestW = nullptr;
            uint32_t bestSeq = 0;

            for (const Partition& part : pass.parts) {
                float shiftX = 0.0f, shiftY = 0.0f;
                if (part.scrollOwner) {
                    // Shift of the entries in this partition = all scroll offsets on the chain
                    // from the root through the nearest scrolling ancestor (inclusive).
                    part.scrollOwner->contentShift(shiftX, shiftY);
                    float dx = 0.0f, dy = 0.0f;
                    if (part.scrollOwner->childContentOffset(dx, dy)) {
                        shiftX += dx;
                        shiftY += dy;
                    }
                }

                const float qx = x + shiftX;
                const float qy = y + shiftY;

                // Verifies the ancestor clip chain with the same half-open semantics as
                // Kit::HitTest::FindInSubtree. node == clipStop skips the chain (an overlay
                // root escapes ancestor clips).
                auto verifyChain = [&](const Entry& e, const Widget* node) -> bool {
                    if (e.clipStop && node == e.clipStop) return true;
                    float curShiftX = shiftX;
                    float curShiftY = shiftY;
                    for (const Widget* p = node->parent(); p; p = p->parent()) {
                        float ox = 0.0f, oy = 0.0f;
                        p->childContentOffset(ox, oy);
                        const float pShiftX = curShiftX - ox;
                        const float pShiftY = curShiftY - oy;

                        if (!p->isVisible()) return false;

                        float cx = 0.0f, cy = 0.0f, cw = 0.0f, ch = 0.0f;
                        if (p->clipChildrenRect(cx, cy, cw, ch)) {
                            const float rxp = x + pShiftX;
                            const float ryp = y + pShiftY;
                            if (!(rxp >= cx && rxp < cx + cw && ryp >= cy && ryp < cy + ch))
                                return false;
                        }

                        curShiftX = pShiftX;
                        curShiftY = pShiftY;
                        if (p == e.clipStop) break;
                    }
                    return true;
                };

                auto consider = [&](uint32_t idx) {
                    if (idx >= pass.entries.size()) return;
                    const Entry& e = pass.entries[idx];
                    if (!e.w || e.seq <= bestSeq) return;

                    Widget* w = e.w;
                    if (!w->isVisible()) return;

                    if (e.linear) {
                        auto* lb = dynamic_cast<LayoutBase*>(w);
                        if (lb) {
                            const int axis = lb->linearSpanAxis();
                            const std::vector<LayoutBase::LinearSpan>& spans = lb->linearSpans();
                            const std::vector<Widget*>& kids = w->children();
                            if ((axis == 1 || axis == 2) && spans.size() == kids.size()
                                && !spans.empty()) {
                                const float pos = (axis == 1) ? qy : qx;
                                // First span whose end is after pos.
                                std::size_t lo = 0, hi = spans.size();
                                while (lo < hi) {
                                    const std::size_t mid = lo + (hi - lo) / 2;
                                    if (spans[mid].end <= pos) lo = mid + 1;
                                    else hi = mid;
                                }
                                if (lo < spans.size() && spans[lo].start <= pos) {
                                    Widget* c = kids[lo];
                                    if (c && c->isVisible()
                                        && verifyChain(e, c) && c->HitTest(qx, qy)) {
                                        bestW = c;
                                        bestSeq = e.seq;
                                        return;
                                    }
                                }
                            }
                        }
                        // No child hit: the container itself may still claim the point.
                        if (verifyChain(e, w) && w->HitTest(qx, qy)) {
                            bestW = w;
                            bestSeq = e.seq;
                        }
                        return;
                    }

                    if (!verifyChain(e, w)) return;
                    if (w->HitTest(qx, qy)) {
                        bestW = w;
                        bestSeq = e.seq;
                    }
                };

                uint32_t head = 0;
                if (std::isfinite(qx) && std::isfinite(qy)
                    && std::fabs(qx) < 1e8f && std::fabs(qy) < 1e8f) {
                    const uint64_t key = CellKey(CellIndex(qx), CellIndex(qy));
                    head = CellFind(part, key);
                }
                while (head != 0) {
                    const CellNode& node = part.nodes[head - 1];
                    consider(node.entry);
                    head = node.next;
                }
                for (uint32_t idx : part.big) consider(idx);
            }

            return bestW;
        }

        Widget* HitIndex::Topmost(float x, float y) const {
            if (!built_) return nullptr;
            if (Widget* w = QueryPass(overlay_, x, y)) return w;
            return QueryPass(normal_, x, y);
        }

    } // namespace detail
} // namespace Kit
