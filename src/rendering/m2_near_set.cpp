// The near set: which of the loaded doodads the per-frame passes look at.
//
// See the declarations in m2_renderer.hpp for why. Everything here errs towards
// keeping an instance: one kept for nothing costs a distance test, one dropped
// wrongly is a hole in the scenery.

#include "rendering/m2_renderer.hpp"
#include "rendering/m2_view_distance.hpp"
#include "rendering/render_constants.hpp"

#include <algorithm>
#include <cmath>

namespace wowee {
namespace rendering {

namespace {
/// How far the camera may go before the set is built again, in yards. The set
/// reaches this much further than anything in it is drawn.
constexpr float kNearSetSlack = 40.0f;
/// Below this many instances a set saves less than it costs. It also keeps the
/// sky's own renderer, whose one model is nowhere near the camera, whole.
constexpr size_t kNearSetWorthwhile = 2048;
/// The shadow set's slack, as a share of the light's half-extent.
constexpr float kShadowSlack = 0.15f;
} // namespace

void M2Renderer::noteInstanceMoved(M2Instance& inst) {
    if (inst.moved) return;
    inst.moved = true;
    // Marked rather than filed: the update worker may be walking the lists.
    if (!inst.inNearSet) nearSetDirty_ = true;
    shadowNearGeneration_ = ~0ull;
}

void M2Renderer::refreshNearSet(const glm::vec3& camPos) {
    // The base distance eases towards its target over seconds, so the set is
    // built for more than it needs and again only once that has been used up.
    const float baseDist = std::max(smoothedRenderDist_, std::sqrt(cachedMaxRenderDistSq_));
    const glm::vec3 gone = camPos - nearSetCenter_;
    if (!nearSetDirty_ && glm::dot(gone, gone) <= kNearSetSlack * kNearSetSlack &&
        baseDist <= nearSetBaseDist_ && baseDist > nearSetBaseDist_ * 0.5f &&
        nearSetViewDist_ == cappedViewDistance() &&
        nearSetGroundDist_ == groundDetailMaxDistance_) {
        return;
    }
    nearSetBaseDist_ = baseDist * 1.15f;
    rebuildNearSet(camPos);
}

void M2Renderer::rebuildNearSet(const glm::vec3& camPos) {
    nearSetCenter_ = camPos;
    nearSetViewDist_ = cappedViewDistance();
    nearSetGroundDist_ = groundDetailMaxDistance_;
    nearSetDirty_ = false;

    clearKindIndices();
    const bool keepAll = instances.size() < kNearSetWorthwhile || skyMode_ || forceNoCull_;
    const float baseSq = nearSetBaseDist_ * nearSetBaseDist_;
    for (size_t i = 0; i < instances.size(); ++i) {
        auto& inst = instances[i];
        bool keep = keepAll || inst.moved;
        if (!keep) {
            const float reach = std::sqrt(m2InstanceMaxDistSq(
                                    baseSq, inst.cachedEffectiveMaxDistSqFactor, inst.isGameObject,
                                    M2_GAME_OBJECT_MIN_RENDER_DISTANCE, nearSetViewDist_,
                                    inst.cachedIsGroundDetail, nearSetGroundDist_)) +
                                kNearSetSlack + inst.cachedPaddedRadius;
            const glm::vec3 d = inst.position - camPos;
            keep = glm::dot(d, d) <= reach * reach;
        }
        inst.inNearSet = keep;
        if (keep) fileKindIndices(inst, i);
    }
}

void M2Renderer::refreshShadowNearSet(const glm::mat4& lightSpaceMatrix, float shadowRadius) {
    bool stale = shadowNearGeneration_ != nearSetGeneration_ ||
                 shadowNearCount_ > instances.size() || shadowNearMatrix_[3][3] == 0.0f;
    if (!stale) {
        // How far the light's box has slid or turned since: its corners, put
        // through the new matrix. That covers the camera moving and the sun
        // moving in one test, at the depth where turning shows most.
        const glm::mat4 change = lightSpaceMatrix * glm::inverse(shadowNearMatrix_);
        for (int c = 0; c < 8 && !stale; ++c) {
            const glm::vec4 corner((c & 1) ? 1.0f : -1.0f, (c & 2) ? 1.0f : -1.0f,
                                   (c & 4) ? 1.0f : 0.0f, 1.0f);
            const glm::vec4 now = change * corner;
            stale = std::abs(now.x - corner.x) > kShadowSlack ||
                    std::abs(now.y - corner.y) > kShadowSlack ||
                    std::abs(now.z - corner.z) > kShadowSlack;
        }
    }
    if (stale) {
        shadowNearIndices_.clear();
        shadowNearMatrix_ = lightSpaceMatrix;
        shadowNearGeneration_ = nearSetGeneration_;
        shadowNearCount_ = 0;
    }
    // Everything on a rebuild, and otherwise only what has been added since.
    for (; shadowNearCount_ < instances.size(); ++shadowNearCount_) {
        const auto& inst = instances[shadowNearCount_];
        if (!inst.moved) {
            const glm::vec4 clip = shadowNearMatrix_ * glm::vec4(inst.position, 1.0f);
            const float reach =
                (inst.cachedBoundRadius * inst.scale) / shadowRadius * 1.5f + kShadowSlack;
            if (std::abs(clip.x) > 1.0f + reach || std::abs(clip.y) > 1.0f + reach) continue;
            if (clip.z < -reach || clip.z > 1.0f + reach) continue;
        }
        shadowNearIndices_.push_back(static_cast<uint32_t>(shadowNearCount_));
    }
}

} // namespace rendering
} // namespace wowee
