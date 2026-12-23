#include "rendering/wmo_renderer.hpp"
#include "rendering/vk_frame_data.hpp"

#include <algorithm>
#include <cstddef>

#include <glm/glm.hpp>

// Recording the buildings, in two halves.
//
// The solid half goes ahead of the ground and the sky, nearest group first: in
// a city the walls cover most of both, and the ground's shader is the dearest
// in the frame to run on a pixel a wall then takes. What blends has to wait
// until the ground and the sky are behind it, furthest group first.

namespace wowee {
namespace rendering {

void WMORenderer::orderVisibleGroups(const glm::vec3& camPos) {
    drawOrder_.clear();
    for (uint32_t list = 0; list < drawLists_.size(); ++list) {
        const auto& dl = drawLists_[list];
        if (dl.instanceIndex >= instances.size() || dl.model == nullptr) continue;
        const auto& instance = instances[dl.instanceIndex];
        lastPortalCulledGroups += dl.portalCulled;
        lastDistanceCulledGroups += dl.distanceCulled;

        // LOD shell groups render only beyond this distance squared
        static constexpr float LOD_SHELL_DIST_SQ = 196.0f * 196.0f;

        for (const uint32_t gi : dl.visibleGroups) {
            const auto& group = dl.model->groups[gi];
            // Only skip antiportal geometry
            if (group.groupFlags & 0x4000000) continue;
            if (group.vertexBuffer == VK_NULL_HANDLE || group.indexBuffer == VK_NULL_HANDLE) continue;
            if (group.isLOD) {
                const glm::vec3 center = instance.modelMatrix * glm::vec4(
                    (group.boundingBoxMin + group.boundingBoxMax) * 0.5f, 1.0f);
                if (glm::dot(camPos - center, camPos - center) < LOD_SHELL_DIST_SQ) continue;
            }
            float distSq = 0.0f;
            if (gi < instance.worldGroupBounds.size()) {
                const auto& [lo, hi] = instance.worldGroupBounds[gi];
                const glm::vec3 d = glm::clamp(camPos, lo, hi) - camPos;
                distSq = glm::dot(d, d);
            }
            drawOrder_.push_back({distSq, list, gi});
        }
    }
    std::stable_sort(drawOrder_.begin(), drawOrder_.end(),
                     [](const GroupDraw& a, const GroupDraw& b) { return a.distSq < b.distSq; });
}

void WMORenderer::recordGroups(VkCommandBuffer cmd, VkDescriptorSet perFrameSet, bool blended) {
    const VkPipeline solid =
        (wireframeMode && wireframePipeline_) ? wireframePipeline_ : opaquePipeline_;
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout_,
                            0, 1, &perFrameSet, 0, nullptr);

    VkPipeline boundPipeline = VK_NULL_HANDLE;
    VkDescriptorSet boundMaterial = VK_NULL_HANDLE;
    uint32_t pushedList = UINT32_MAX;
    glm::vec4 pushedCloth(0.0f);

    for (size_t n = 0; n < drawOrder_.size(); ++n) {
        const GroupDraw& entry = drawOrder_[blended ? drawOrder_.size() - 1 - n : n];
        const auto& dl = drawLists_[entry.list];
        const auto& group = dl.model->groups[entry.group];
        bool groupBound = false;

        for (const auto& mb : group.mergedBatches) {
            if (!mb.materialSet) continue;

            // Glass blends and writes depth; the other blended batches do not.
            VkPipeline pipeline = solid;
            if (mb.isWindow && glassPipeline_) pipeline = glassPipeline_;
            else if (mb.isTransparent && transparentPipeline_) pipeline = transparentPipeline_;
            if ((pipeline != solid) != blended) continue;

            if (pipeline != boundPipeline) {
                vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
                boundPipeline = pipeline;
            }
            if (entry.list != pushedList) {
                // The instance's matrix, and no cloth until a batch says so.
                WMOPushConstants push{};
                push.model = instances[dl.instanceIndex].modelMatrix;
                push.cloth = glm::vec4(0.0f);
                vkCmdPushConstants(cmd, pipelineLayout_, VK_SHADER_STAGE_VERTEX_BIT,
                                   0, sizeof(WMOPushConstants), &push);
                pushedList = entry.list;
                pushedCloth = push.cloth;
            }
            if (!groupBound) {
                const VkDeviceSize offset = 0;
                vkCmdBindVertexBuffers(cmd, 0, 1, &group.vertexBuffer, &offset);
                vkCmdBindIndexBuffer(cmd, group.indexBuffer, 0, VK_INDEX_TYPE_UINT16);
                groupBound = true;
            }
            if (mb.materialSet != boundMaterial) {
                vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout_,
                                        1, 1, &mb.materialSet, 0, nullptr);
                boundMaterial = mb.materialSet;
            }
            // Where this batch's cloth hangs, when it is cloth. Most batches
            // are walls and share the zero that says "not cloth".
            const glm::vec4 wantCloth(mb.clothTop, mb.clothDrop, mb.clothCentreX, mb.clothCentreY);
            if (wantCloth != pushedCloth) {
                pushedCloth = wantCloth;
                vkCmdPushConstants(cmd, pipelineLayout_, VK_SHADER_STAGE_VERTEX_BIT,
                                   offsetof(WMOPushConstants, cloth), sizeof(glm::vec4), &pushedCloth);
            }
            for (const auto& dr : mb.draws) {
                if (dr.indexCount == 0) continue;
                vkCmdDrawIndexed(cmd, dr.indexCount, 1, dr.firstIndex, 0, 0);
                lastDrawCalls++;
            }
        }
    }
}

void WMORenderer::renderBlended(VkCommandBuffer cmd, VkDescriptorSet perFrameSet) {
    if (opaquePipeline_ && !drawOrder_.empty()) recordGroups(cmd, perFrameSet, true);
}

} // namespace rendering
} // namespace wowee
