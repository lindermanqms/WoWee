#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <unordered_map>
#include <vector>

namespace wowee {
namespace rendering {

/// 2D XY spatial index mirroring M2Renderer::instances slot indices so
/// near-set rebuilds, grass clearing queries, and shadow-frustum refreshes
/// visit only nearby cells instead of scanning every loaded doodad.
///
/// Mutated strictly alongside M2Renderer::instances on the main thread
/// (insert / update / eraseSwapRemove / clear). Read-only queries
/// (forEachInBox) are safe from the animation worker while instances are
/// frozen between joins.
class M2NearSetGrid {
public:
    static constexpr float kCellSize = 64.0f;
    static constexpr float kRadiusSlack = 32.0f;
    // Clamp world coordinates well below int32_t * kCellSize to avoid UB in
    // float-to-int conversion for degenerate matrices or corrupt inputs.
    static constexpr float kMaxCoord = 1.0e6f;
    static constexpr uint32_t kNoPos = std::numeric_limits<uint32_t>::max();

    struct CellKey {
        int32_t x = 0;
        int32_t y = 0;
        bool operator==(const CellKey& other) const {
            return x == other.x && y == other.y;
        }
    };

    struct CellKeyHash {
        size_t operator()(const CellKey& c) const {
            const uint64_t ux = static_cast<uint32_t>(c.x);
            const uint64_t uy = static_cast<uint32_t>(c.y);
            return static_cast<size_t>(ux * 0x9e3779b1u ^ uy * 0x85ebca77u);
        }
    };

    static int32_t toCell(float v) {
        const float clamped = (v < -kMaxCoord) ? -kMaxCoord : ((v > kMaxCoord) ? kMaxCoord : v);
        return static_cast<int32_t>(std::floor(clamped / kCellSize));
    }

    void clear() {
        cells_.clear();
        slots_.clear();
        extraSlots_.clear();
    }

    void insert(uint32_t slot, float x, float y, bool extra) {
        if (slot >= slots_.size()) {
            slots_.resize(static_cast<size_t>(slot) + 1);
        }
        SlotLoc& loc = slots_[slot];
        if (loc.inCell) {
            removeFromCell_(slot);
        }
        if (std::isfinite(x) && std::isfinite(y)) {
            addToCell_(slot, toCell(x), toCell(y));
        }
        setExtra(slot, extra);
    }

    void update(uint32_t slot, float x, float y, bool extra) {
        if (slot >= slots_.size()) {
            insert(slot, x, y, extra);
            return;
        }
        SlotLoc& loc = slots_[slot];
        if (std::isfinite(x) && std::isfinite(y)) {
            const int32_t nx = toCell(x);
            const int32_t ny = toCell(y);
            if (!loc.inCell) {
                addToCell_(slot, nx, ny);
            } else if (loc.cx != nx || loc.cy != ny) {
                removeFromCell_(slot);
                addToCell_(slot, nx, ny);
            }
        }
        setExtra(slot, extra);
    }

    void setExtra(uint32_t slot, bool extra) {
        if (slot >= slots_.size()) return;
        SlotLoc& loc = slots_[slot];
        if (extra) {
            if (loc.extraPos == kNoPos) {
                loc.extraPos = static_cast<uint32_t>(extraSlots_.size());
                extraSlots_.push_back(slot);
            }
        } else {
            removeExtra_(slot);
        }
    }

    /// Mirrors a swap-remove on the backing instances vector: removes holeSlot
    /// and rewrites the moved lastSlot entry in O(1).
    void eraseSwapRemove(uint32_t holeSlot) {
        if (slots_.empty() || holeSlot >= slots_.size()) return;
        const uint32_t lastSlot = static_cast<uint32_t>(slots_.size() - 1);

        if (slots_[holeSlot].inCell) {
            removeFromCell_(holeSlot);
        }
        removeExtra_(holeSlot);

        if (holeSlot != lastSlot) {
            const SlotLoc moved = slots_[lastSlot];
            if (moved.inCell) {
                auto it = cells_.find(CellKey{moved.cx, moved.cy});
                if (it != cells_.end() && moved.cellPos < it->second.size()) {
                    it->second[moved.cellPos] = holeSlot;
                }
            }
            if (moved.extraPos != kNoPos && moved.extraPos < extraSlots_.size()) {
                extraSlots_[moved.extraPos] = holeSlot;
            }
            slots_[holeSlot] = moved;
        }
        slots_.pop_back();
    }

    /// Invokes fn(slot) once for every slot whose cell touches [minX..maxX] x
    /// [minY..maxY], plus every extra slot (oversized or moved) outside it.
    template <typename Func>
    void forEachInBox(float minX, float minY, float maxX, float maxY, Func&& fn) const {
        if (!std::isfinite(minX) || !std::isfinite(minY) ||
            !std::isfinite(maxX) || !std::isfinite(maxY) ||
            minX > maxX || minY > maxY ||
            minX < -kMaxCoord || maxX > kMaxCoord ||
            minY < -kMaxCoord || maxY > kMaxCoord) {
            return;
        }
        const int32_t x0 = toCell(minX);
        const int32_t x1 = toCell(maxX);
        const int32_t y0 = toCell(minY);
        const int32_t y1 = toCell(maxY);
        for (int32_t y = y0; y <= y1; ++y) {
            for (int32_t x = x0; x <= x1; ++x) {
                const auto it = cells_.find(CellKey{x, y});
                if (it == cells_.end()) continue;
                for (uint32_t slot : it->second) {
                    fn(slot);
                }
            }
        }
        for (uint32_t slot : extraSlots_) {
            if (slot >= slots_.size()) continue;
            const SlotLoc& loc = slots_[slot];
            if (!loc.inCell || loc.cx < x0 || loc.cx > x1 || loc.cy < y0 || loc.cy > y1) {
                fn(slot);
            }
        }
    }

    [[nodiscard]] size_t size() const { return slots_.size(); }
    [[nodiscard]] size_t extraCount() const { return extraSlots_.size(); }

private:
    struct SlotLoc {
        int32_t cx = 0;
        int32_t cy = 0;
        uint32_t cellPos = kNoPos;
        uint32_t extraPos = kNoPos;
        bool inCell = false;
    };

    void addToCell_(uint32_t slot, int32_t cx, int32_t cy) {
        auto& vec = cells_[CellKey{cx, cy}];
        SlotLoc& loc = slots_[slot];
        loc.cx = cx;
        loc.cy = cy;
        loc.cellPos = static_cast<uint32_t>(vec.size());
        loc.inCell = true;
        vec.push_back(slot);
    }

    void removeFromCell_(uint32_t slot) {
        SlotLoc& loc = slots_[slot];
        if (!loc.inCell) return;
        const auto it = cells_.find(CellKey{loc.cx, loc.cy});
        if (it != cells_.end() && loc.cellPos < it->second.size()) {
            auto& vec = it->second;
            const uint32_t lastPos = static_cast<uint32_t>(vec.size() - 1);
            if (loc.cellPos != lastPos) {
                const uint32_t movedSlot = vec[lastPos];
                vec[loc.cellPos] = movedSlot;
                if (movedSlot < slots_.size()) {
                    slots_[movedSlot].cellPos = loc.cellPos;
                }
            }
            vec.pop_back();
        }
        loc.inCell = false;
        loc.cellPos = kNoPos;
    }

    void removeExtra_(uint32_t slot) {
        SlotLoc& loc = slots_[slot];
        if (loc.extraPos == kNoPos) return;
        const uint32_t lastPos = static_cast<uint32_t>(extraSlots_.size() - 1);
        if (loc.extraPos != lastPos) {
            const uint32_t movedSlot = extraSlots_[lastPos];
            extraSlots_[loc.extraPos] = movedSlot;
            if (movedSlot < slots_.size()) {
                slots_[movedSlot].extraPos = loc.extraPos;
            }
        }
        extraSlots_.pop_back();
        loc.extraPos = kNoPos;
    }

    std::unordered_map<CellKey, std::vector<uint32_t>, CellKeyHash> cells_;
    std::vector<SlotLoc> slots_;
    std::vector<uint32_t> extraSlots_;
};

} // namespace rendering
} // namespace wowee
