// ZeHitIndex.h
// Window-level spatial index for hit testing (internal header, not part of the public include tree).
//
// Two complementary structures:
//
// 1. A uniform hash grid over widget layout coordinates. Widgets keep their layout coordinates
//    stable; ScrollView applies its scroll offset as a translation at paint/hit time instead of
//    baking it into child positions, so scrolling never invalidates the index. Entries are
//    partitioned by their nearest scrolling ancestor: a query walks the (usually very small) set
//    of partitions and looks up one grid cell per partition with the partition's current offset
//    applied to the query point.
//
// 2. Linear-layout blocks: a LayoutBase that lays out its children linearly and whose children
//    are all leaves (the common "long list" shape) is indexed as a single block. Its children are
//    located at query time by a binary search over the main-axis spans the layout already
//    computed (LayoutBase::linearSpans), so building the index costs O(1) per list regardless
//    of the row count and a query costs O(log rows).
//
// The index is only a candidate filter. Every candidate is verified against the exact
// semantics of Kit::HitTest (visibility, ancestor clipChildrenRect chain, widget HitTest),
// so the result matches the brute-force traversal.

#pragma once

#include <cstdint>
#include <vector>

namespace Kit {
    class Widget;

    /// @brief Global geometry/structure epoch for the hit index. Bumped whenever widget geometry,
    ///        visibility, tree structure or layout results change (never on scroll offset changes).
    uint64_t HitIndexEpochNow();

    /// @brief Advances the hit index epoch; the next query rebuilds the index.
    void BumpHitIndexEpoch();

    namespace detail {

        /// @brief Spatial hash index + exact candidate verification for one window.
        class HitIndex {
        public:
            HitIndex() = default;

            /// @brief Whether the cached index matches the given global epoch.
            bool ValidFor(uint64_t epoch) const { return built_ && epoch_ == epoch; }

            /// @brief Rebuilds the index from the window's top-level widget list.
            void Build(const std::vector<Widget*>& roots, uint64_t epoch);

            /// @brief Drops the index (the next query rebuilds it).
            void Clear();

            /// @brief Topmost widget at client point (x, y); same result as Kit::HitTest::Topmost.
            Widget* Topmost(float x, float y) const;

        private:
            struct Entry {
                Widget* w = nullptr;
                const Widget* clipStop = nullptr; // overlay root: stop ancestor clip checks at it
                uint32_t seq = 0;                 // hit priority: higher = checked first
                bool linear = false;              // w is a linear-layout block (children via spans)
            };

            // Flat open-addressing hash table (cell key -> linked list of cell nodes).
            // Avoids per-cell heap allocations, which dominate index build time at
            // million-widget scale.
            struct CellSlot {
                uint64_t key1 = 0;   // cell key + 1 (0 = empty slot)
                uint32_t head = 0;   // node index + 1 (0 = empty)
            };
            struct CellNode {
                uint32_t entry = 0;
                uint32_t next = 0;   // node index + 1 (0 = end)
            };

            struct Partition {
                Widget* scrollOwner = nullptr; // nearest scrolling ancestor (nullptr = no scrolling ancestor)
                std::vector<CellSlot> table;
                std::vector<CellNode> nodes;
                std::vector<uint32_t> big;     // widgets spanning too many cells, or with extended HitTest
            };

            struct Pass {
                std::vector<Entry> entries;
                std::vector<Partition> parts;
            };

            static constexpr float kCellSize = 256.0f;
            static constexpr int   kMaxCellsPerWidget = 128;

            Pass normal_;
            Pass overlay_;

            bool     built_ = false;
            uint64_t epoch_ = 0;

            static uint64_t CellKey(int cx, int cy) {
                return (static_cast<uint64_t>(static_cast<uint32_t>(cx)) << 32)
                    | static_cast<uint32_t>(cy);
            }
            static int CellIndex(float v);
            static uint64_t HashKey(uint64_t k);
            static void CellInsert(Partition& part, uint64_t key, uint32_t entryIdx);
            static uint32_t CellFind(const Partition& part, uint64_t key);

            Partition& PartitionFor(Pass& pass, Widget* scrollOwner);
            void AddEntry(Pass& pass, const Entry& e, Widget* scrollOwner,
                          bool forceBig, float minX, float minY, float maxX, float maxY);
            void Walk(Widget* w, Widget* scrollOwner, uint32_t& seq,
                      bool inOverlay, const Widget* clipStop);
            Widget* QueryPass(const Pass& pass, float x, float y) const;
        };

    } // namespace detail
} // namespace Kit
