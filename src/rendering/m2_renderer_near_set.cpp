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
#include <limits>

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
    // Marked rather than filed: Renderer::update may run M2Renderer::update on
    // frameWorkers() while another caller updates an instance.
    if (!inst.inNearSet) nearSetDirty_.store(true, std::memory_order_relaxed);
    // The shadow list is read on this thread alone, so it can be filed there.
    const auto idx = static_cast<size_t>(&inst - instances.data());
    if (idx < nearSetGrid_.size()) {
        nearSetGrid_.setExtra(static_cast<uint32_t>(idx), true);
    }
    if (idx < shadowNearCount_ &&
        std::ranges::find(shadowNearIndices_, static_cast<uint32_t>(idx)) == shadowNearIndices_.end()) {
        shadowNearIndices_.push_back(static_cast<uint32_t>(idx));
    }
}

void M2Renderer::forgetNearIndex(size_t idx) {
    // removeInstance has the last instance take the hole. Every spell effect
    // that ends comes through here, and starting both sets over walked all of
    // a city's instances twice, 7 ms each time.
    const auto hole = static_cast<uint32_t>(idx);
    const auto last = static_cast<uint32_t>(instances.size() - 1);
    const auto& holeInst = instances[hole];
    const auto& lastInst = instances[last];
    const bool holeInNear = holeInst.inNearSet;
    const bool lastInNear = (hole != last) && lastInst.inNearSet;

    const auto patchIf = [&](auto& list, bool removeHole, bool replaceLast) {
        // The back takes its place, so the slots the GPU's verdicts were
        // written for stay where they are.
        if (removeHole) {
            if (const auto it = std::ranges::find(list, hole); it != list.end()) {
                *it = list.back();
                list.pop_back();
            }
        }
        if (replaceLast) {
            std::ranges::replace(list, last, hole);
        }
    };

    if (holeInNear || lastInNear) {
        const bool holeAnim = holeInst.cachedHasAnimation && !holeInst.cachedDisableAnimation;
        const bool lastAnim = lastInst.cachedHasAnimation && !lastInst.cachedDisableAnimation;
        const bool holePartOnly = !holeAnim && holeInst.cachedHasParticleEmitters;
        const bool lastPartOnly = !lastAnim && lastInst.cachedHasParticleEmitters;

        patchIf(nearIndices_, holeInNear, lastInNear);
        patchIf(smokeInstanceIndices_, holeInNear && holeInst.cachedIsSmoke, lastInNear && lastInst.cachedIsSmoke);
        patchIf(portalInstanceIndices_, holeInNear && holeInst.cachedIsInstancePortal, lastInNear && lastInst.cachedIsInstancePortal);
        patchIf(particleInstanceIndices_, holeInNear && holeInst.cachedHasParticleEmitters, lastInNear && lastInst.cachedHasParticleEmitters);
        patchIf(animatedInstanceIndices_, holeInNear && holeAnim, lastInNear && lastAnim);
        patchIf(particleOnlyInstanceIndices_, holeInNear && holePartOnly, lastInNear && lastPartOnly);
        patchIf(lightInstanceIndices_, holeInNear && holeInst.cachedIsLightSource, lastInNear && lastInst.cachedIsLightSource);
    }

    if (hole < shadowNearCount_) {
        if (last < shadowNearCount_) {
            patchIf(shadowNearIndices_, true, hole != last);
            --shadowNearCount_;
        } else {
            // One not looked at yet lands among those that were. Kept unasked.
            std::erase(shadowNearIndices_, hole);
            shadowNearIndices_.push_back(hole);
        }
    }
}

void M2Renderer::refreshNearSet(const glm::vec3& camPos) {
    // The base distance eases towards its target over seconds, so the set is
    // built for more than it needs and again only once that has been used up.
    const float baseDist = std::max(smoothedRenderDist_, std::sqrt(cachedMaxRenderDistSq_));
    const glm::vec3 gone = camPos - nearSetCenter_;
    if (!nearSetDirty_.load(std::memory_order_relaxed) &&
        glm::dot(gone, gone) <= kNearSetSlack * kNearSetSlack &&
        baseDist <= nearSetBaseDist_ && baseDist > nearSetBaseDist_ * 0.5f &&
        nearSetViewDist_ == cappedViewDistance() &&
        nearSetGroundDist_ == groundDetailMaxDistance_) {
        return;
    }
    nearSetBaseDist_ = baseDist * 1.15f;
    rebuildNearSet(camPos);
}

bool M2Renderer::instanceWithinNearSet(const M2Instance& inst, const glm::vec3& center,
                                       float baseSq, float viewDist, float groundDist) const {
    if (inst.moved) return true;
    const float maxDistSq = m2InstanceMaxDistSq(
        baseSq, inst.cachedEffectiveMaxDistSqFactor, inst.isGameObject,
        M2_GAME_OBJECT_MIN_RENDER_DISTANCE, viewDist,
        inst.cachedIsGroundDetail, groundDist);
    const float pad = kNearSetSlack + inst.cachedPaddedRadius;
    const float padSq = pad * pad;
    const glm::vec3 d = inst.position - center;
    const float distSq = glm::dot(d, d);
    // Avoid sqrt for clearly-inside and clearly-outside instances:
    // (a + b)^2 <= 2(a^2 + b^2).
    if (distSq <= padSq || distSq <= maxDistSq) return true;
    if (distSq > 2.0f * (maxDistSq + padSq)) return false;
    const float reach = std::sqrt(maxDistSq) + pad;
    return distSq <= reach * reach;
}

void M2Renderer::placeNewInstanceInNearSet(M2Instance& inst, size_t idx) {
    nearSetGrid_.insert(static_cast<uint32_t>(idx),
                        inst.position.x, inst.position.y, isNearSetExtra(inst));
    const bool keepAll = instances.size() < kNearSetWorthwhile || skyMode_ || forceNoCull_;
    if (keepAll || nearSetBaseDist_ <= 0.0f) {
        inst.inNearSet = true;
        fileKindIndices(inst, idx);
        return;
    }
    const bool keep = instanceWithinNearSet(
        inst, nearSetCenter_, nearSetBaseDist_ * nearSetBaseDist_,
        nearSetViewDist_, nearSetGroundDist_);
    inst.inNearSet = keep;
    if (keep) {
        inst.lastCullVisible = 1;
        inst.hizPrevCulledFrames = 2;
        fileKindIndices(inst, idx);
    }
}

void M2Renderer::rebuildNearSet(const glm::vec3& camPos) {
    nearSetCenter_ = camPos;
    nearSetViewDist_ = cappedViewDistance();
    nearSetGroundDist_ = groundDetailMaxDistance_;
    nearSetDirty_.store(false, std::memory_order_relaxed);

    const bool keepAll = instances.size() < kNearSetWorthwhile || skyMode_ || forceNoCull_;
    const float baseSq = nearSetBaseDist_ * nearSetBaseDist_;

    if (keepAll || nearSetGrid_.size() != instances.size()) {
        clearKindIndices();
        for (size_t i = 0; i < instances.size(); ++i) {
            auto& inst = instances[i];
            const bool keep = keepAll ||
                instanceWithinNearSet(inst, camPos, baseSq, nearSetViewDist_, nearSetGroundDist_);
            if (keep && !inst.inNearSet) {
                // Re-entering after being outside the cull dispatch: default to
                // visible and skip HiZ until the next cull result lands (~2 frames).
                inst.lastCullVisible = 1;
                inst.hizPrevCulledFrames = 2;
            }
            inst.inNearSet = keep;
            if (keep) fileKindIndices(inst, i);
        }
        return;
    }

    // Only walk XY cells that can contain an instance within the clamped view
    // distance (plus near-set slack and the grid's radius slack). Oversized and
    // moved instances are always yielded from extraSlots_.
    nearSetPrev_.swap(nearIndices_);
    clearKindIndices();
    if (nearSetStamp_.size() < instances.size()) {
        nearSetStamp_.resize(instances.size(), 0);
    }
    if (++nearSetStampValue_ == 0) {
        std::fill(nearSetStamp_.begin(), nearSetStamp_.end(), 0);
        nearSetStampValue_ = 1;
    }
    const uint32_t stamp = nearSetStampValue_;

    const float boxHalf = nearSetViewDist_ + kNearSetSlack + M2NearSetGrid::kRadiusSlack;
    nearSetGrid_.forEachInBox(
        camPos.x - boxHalf, camPos.y - boxHalf,
        camPos.x + boxHalf, camPos.y + boxHalf,
        [&](uint32_t idx) {
            if (idx >= instances.size() || nearSetStamp_[idx] == stamp) return;
            auto& inst = instances[idx];
            if (!instanceWithinNearSet(inst, camPos, baseSq, nearSetViewDist_, nearSetGroundDist_)) {
                return;
            }
            nearSetStamp_[idx] = stamp;
            if (!inst.inNearSet) {
                inst.lastCullVisible = 1;
                inst.hizPrevCulledFrames = 2;
            }
            inst.inNearSet = true;
            fileKindIndices(inst, idx);
        });

    for (uint32_t oldIdx : nearSetPrev_) {
        if (oldIdx < instances.size() && nearSetStamp_[oldIdx] != stamp) {
            instances[oldIdx].inNearSet = false;
        }
    }
    nearSetPrev_.clear();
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

        if (shadowRadius > 0.0f && nearSetGrid_.size() == instances.size()) {
            const glm::mat4 invLight = glm::inverse(shadowNearMatrix_);
            float minX = std::numeric_limits<float>::max();
            float minY = std::numeric_limits<float>::max();
            float maxX = std::numeric_limits<float>::lowest();
            float maxY = std::numeric_limits<float>::lowest();
            bool boundsOk = true;
            constexpr float kXY = 1.0f + kShadowSlack;
            for (int c = 0; c < 8; ++c) {
                const glm::vec4 corner((c & 1) ? kXY : -kXY,
                                       (c & 2) ? kXY : -kXY,
                                       (c & 4) ? (1.0f + kShadowSlack) : -kShadowSlack,
                                       1.0f);
                const glm::vec4 world = invLight * corner;
                if (std::abs(world.w) <= 1e-6f || !std::isfinite(world.x) ||
                    !std::isfinite(world.y) || !std::isfinite(world.w)) {
                    boundsOk = false;
                    break;
                }
                const float wx = world.x / world.w;
                const float wy = world.y / world.w;
                minX = std::min(minX, wx);
                maxX = std::max(maxX, wx);
                minY = std::min(minY, wy);
                maxY = std::max(maxY, wy);
            }
            if (boundsOk && minX <= maxX && minY <= maxY) {
                const float pad = M2NearSetGrid::kRadiusSlack * 1.5f;
                nearSetGrid_.forEachInBox(
                    minX - pad, minY - pad, maxX + pad, maxY + pad,
                    [&](uint32_t idx) {
                        if (idx >= instances.size()) return;
                        const auto& inst = instances[idx];
                        if (!inst.moved) {
                            const glm::vec4 clip = shadowNearMatrix_ * glm::vec4(inst.position, 1.0f);
                            const float reach =
                                (inst.cachedBoundRadius * inst.scale) / shadowRadius * 1.5f + kShadowSlack;
                            if (std::abs(clip.x) > 1.0f + reach || std::abs(clip.y) > 1.0f + reach) return;
                            if (clip.z < -reach || clip.z > 1.0f + reach) return;
                        }
                        shadowNearIndices_.push_back(idx);
                    });
                shadowNearCount_ = instances.size();
                return;
            }
        }
    }
    // Everything on a fallback rebuild, and otherwise only what has been added since.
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
