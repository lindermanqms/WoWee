#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

#include <glm/glm.hpp>

namespace wowee {
namespace rendering {

/// One doodad that may cast into the shadow map, with what the cull asks of it.
struct M2ShadowCaster {
    uint32_t modelId = 0;
    uint32_t index = 0;       ///< its place in M2Renderer::instances
    glm::vec3 position{0.0f};
    float radius = 0.0f;      ///< the model's bound, scaled
    bool foliage = false;
    /// Its owner moves it, so the position here is stale: ask the instance.
    bool moved = false;
};

/// The doodads near the light's box, kept side by side by model.
///
/// The shadow pass draws model by model. It used to collect its casters in the
/// order they were loaded and sort them every frame, and to read each instance
/// for the cull, scattered through an array of a hundred thousand. The set only
/// changes when something is loaded, removed or first moved, so the order is
/// kept here and the cull reads one array from end to end.
///
/// A caster is named by its model and its index, which finds it by halves.
class M2ShadowSet {
public:
    void clear() {
        casters_.clear();
        settled_ = 0;
    }

    /// Put in at the end. settle() is what files it by model.
    void add(const M2ShadowCaster& caster) { casters_.push_back(caster); }

    /// File what has been added since the last time.
    void settle() {
        if (settled_ == casters_.size()) return;
        const auto added = casters_.begin() + static_cast<std::ptrdiff_t>(settled_);
        std::sort(added, casters_.end(), byModel);
        std::inplace_merge(casters_.begin(), added, casters_.end(), byModel);
        settled_ = casters_.size();
    }

    /// False when it is not in the set.
    bool markMoved(uint32_t modelId, uint32_t index) {
        const size_t at = find(modelId, index);
        if (at == casters_.size()) return false;
        casters_[at].moved = true;
        return true;
    }

    void erase(uint32_t modelId, uint32_t index) {
        const size_t at = find(modelId, index);
        if (at == casters_.size()) return;
        casters_.erase(casters_.begin() + static_cast<std::ptrdiff_t>(at));
        if (at < settled_) --settled_;
    }

    /// The instance at `from` now lives at `to`.
    void reindex(uint32_t modelId, uint32_t from, uint32_t to) {
        const size_t at = find(modelId, from);
        if (at != casters_.size()) casters_[at].index = to;
    }

    [[nodiscard]] const std::vector<M2ShadowCaster>& casters() const { return casters_; }

private:
    static bool byModel(const M2ShadowCaster& a, const M2ShadowCaster& b) {
        return a.modelId < b.modelId;
    }

    /// Where it is, or the size of the set.
    [[nodiscard]] size_t find(uint32_t modelId, uint32_t index) const {
        const auto unsettled = casters_.begin() + static_cast<std::ptrdiff_t>(settled_);
        const auto isIt = [&](const M2ShadowCaster& c) {
            return c.modelId == modelId && c.index == index;
        };
        const auto run = std::equal_range(casters_.begin(), unsettled,
                                          M2ShadowCaster{.modelId = modelId}, byModel);
        auto it = std::find_if(run.first, run.second, isIt);
        if (it == run.second) it = std::find_if(unsettled, casters_.end(), isIt);
        return static_cast<size_t>(it - casters_.begin());
    }

    std::vector<M2ShadowCaster> casters_;
    size_t settled_ = 0;  ///< how many, from the front, are in order
};

} // namespace rendering
} // namespace wowee
