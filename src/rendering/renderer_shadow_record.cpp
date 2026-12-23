// Recording of the shadow pass, spread over the frame workers.
//
// Each kind of caster is walked by its own renderer and touches nothing of the
// others, so the four are recorded side by side instead of one after another.
#include "rendering/renderer.hpp"

#include <future>

#include "core/logger.hpp"
#include "core/thread_pool.hpp"
#include "rendering/character_renderer.hpp"
#include "rendering/m2_renderer.hpp"
#include "rendering/terrain_renderer.hpp"
#include "rendering/vk_context.hpp"
#include "rendering/wmo_renderer.hpp"

namespace wowee {
namespace rendering {

bool Renderer::createShadowRecorders() {
    VkDevice device = vkCtx->getDevice();
    for (uint32_t r = 0; r < SHADOW_RECORDERS; ++r) {
        VkCommandPoolCreateInfo poolCI{};
        poolCI.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        poolCI.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        poolCI.queueFamilyIndex = vkCtx->getGraphicsQueueFamily();
        if (vkCreateCommandPool(device, &poolCI, nullptr, &shadowCmdPools_[r]) != VK_SUCCESS) return false;

        VkCommandBufferAllocateInfo allocInfo{};
        allocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        allocInfo.commandPool = shadowCmdPools_[r];
        allocInfo.level = VK_COMMAND_BUFFER_LEVEL_SECONDARY;
        allocInfo.commandBufferCount = MAX_FRAMES;
        if (vkAllocateCommandBuffers(device, &allocInfo, shadowCmds_[r]) != VK_SUCCESS) return false;
    }
    return true;
}

void Renderer::destroyShadowRecorders() {
    for (uint32_t r = 0; r < SHADOW_RECORDERS; ++r) {
        if (shadowCmdPools_[r]) vkDestroyCommandPool(vkCtx->getDevice(), shadowCmdPools_[r], nullptr);
        shadowCmdPools_[r] = VK_NULL_HANDLE;
        for (auto& cmd : shadowCmds_[r]) cmd = VK_NULL_HANDLE;
    }
}

void Renderer::recordShadowCasters(bool dynamicRendering, const VkViewport& vp, const VkRect2D& sc) {
    const float radius = shadowDistance_ * 1.35f;
    constexpr uint32_t DOODADS = 3, FOLIAGE = 4;
    const auto casters = [&](uint32_t which, VkCommandBuffer cmd, VkCommandBuffer foliageCmd) {
        vkCmdSetViewport(cmd, 0, 1, &vp);
        vkCmdSetScissor(cmd, 0, 1, &sc);
        switch (which) {
            case 0: if (terrainRenderer) terrainRenderer->renderShadow(cmd, lightSpaceMatrix, shadowCenter, radius); break;
            case 1: if (wmoRenderer) wmoRenderer->renderShadow(cmd, lightSpaceMatrix, shadowCenter, radius); break;
            case 2: if (characterRenderer) characterRenderer->renderShadow(cmd, lightSpaceMatrix, shadowCenter, radius); break;
            default: if (m2Renderer) m2Renderer->renderShadow(cmd, lightSpaceMatrix, globalTime, shadowCenter, radius, foliageCmd); break;
        }
    };

    if (!shadowCmdPools_[0]) {
        for (uint32_t r = 0; r <= DOODADS; ++r) casters(r, currentCmd, VK_NULL_HANDLE);
        return;
    }

    const uint32_t frame = vkCtx->getCurrentFrame();
    const auto open = [&](uint32_t which) {
        VkCommandBufferInheritanceRenderingInfo rendering{};
        rendering.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_INHERITANCE_RENDERING_INFO;
        rendering.depthAttachmentFormat = VK_FORMAT_D32_SFLOAT;
        rendering.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

        VkCommandBufferInheritanceInfo inherit{};
        inherit.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_INHERITANCE_INFO;
        if (dynamicRendering) {
            inherit.pNext = &rendering;
        } else {
            inherit.renderPass = shadowRenderPass;
            inherit.framebuffer = shadowFramebuffer[frame];
        }

        VkCommandBufferBeginInfo begin{};
        begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT |
                      VK_COMMAND_BUFFER_USAGE_RENDER_PASS_CONTINUE_BIT;
        begin.pInheritanceInfo = &inherit;

        VkCommandBuffer cmd = shadowCmds_[which][frame];
        vkBeginCommandBuffer(cmd, &begin);
        return cmd;
    };
    const auto record = [&](uint32_t which) {
        VkCommandBuffer cmd = open(which);
        VkCommandBuffer foliageCmd = VK_NULL_HANDLE;
        if (which == DOODADS) {
            foliageCmd = open(FOLIAGE);
            vkCmdSetViewport(foliageCmd, 0, 1, &vp);
            vkCmdSetScissor(foliageCmd, 0, 1, &sc);
        }
        casters(which, cmd, foliageCmd);
        vkEndCommandBuffer(cmd);
        if (foliageCmd) vkEndCommandBuffer(foliageCmd);
    };

    // Doodads are the longest of the four and stay on this thread.
    std::future<void> others[DOODADS];
    for (uint32_t r = 0; r < DOODADS; ++r) {
        others[r] = core::ThreadPool::frameWorkers().submit([&record, r]() { record(r); });
    }
    std::exception_ptr failed;
    try { record(DOODADS); } catch (...) { failed = std::current_exception(); }
    for (auto& f : others) {
        try { f.get(); } catch (...) { failed = std::current_exception(); }
    }
    if (failed) std::rethrow_exception(failed);

    VkCommandBuffer cmds[SHADOW_RECORDERS];
    for (uint32_t r = 0; r < SHADOW_RECORDERS; ++r) cmds[r] = shadowCmds_[r][frame];
    vkCmdExecuteCommands(currentCmd, SHADOW_RECORDERS, cmds);
}

} // namespace rendering
} // namespace wowee
