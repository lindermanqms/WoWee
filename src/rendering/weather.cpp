#include "rendering/weather.hpp"
#include "rendering/camera.hpp"
#include "rendering/vk_context.hpp"
#include "rendering/vk_shader.hpp"
#include "rendering/vk_pipeline.hpp"
#include "rendering/vk_frame_data.hpp"
#include "rendering/vk_texture.hpp"
#include "rendering/vk_utils.hpp"
#include "pipeline/asset_manager.hpp"
#include "core/logger.hpp"
#include <algorithm>
#include <chrono>
#include <random>
#include <cmath>
#include <cstring>

namespace wowee {
namespace rendering {

namespace {
// Seeded RNG for cycle durations.
std::mt19937& weatherRng() {
    static std::mt19937 gen(std::random_device{}());
    return gen;
}
float weatherRandFloat() {
    return std::uniform_real_distribution<float>(0.0f, 1.0f)(weatherRng());
}

// How many fall in a second at full intensity, from the 3.3.5a client, times
// how long one takes to cross the shader's box.
constexpr float RAIN_PER_SECOND = 35000.0f;
constexpr float SNOW_PER_SECOND = 14000.0f;
constexpr float BOX_HEIGHT = 40.0f;
constexpr float SPLASH_SECONDS = 0.25f;
constexpr float GROUND_UNKNOWN = -1.0e6f;

struct WeatherPush {
    float time;
    float intensity;
    int kind;
};
constexpr VkShaderStageFlags kPushStages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

VkPipelineColorBlendAttachmentState blendModulate2x() {
    VkPipelineColorBlendAttachmentState state = PipelineBuilder::blendAlpha();
    state.srcColorBlendFactor = VK_BLEND_FACTOR_DST_COLOR;
    state.dstColorBlendFactor = VK_BLEND_FACTOR_SRC_COLOR;
    state.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
    state.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    return state;
}
} // namespace

Weather::Weather() = default;

Weather::~Weather() {
    shutdown();
}

void Weather::buildPipelines() {
    VkDevice device = vkCtx->getDevice();
    auto shaders = loadShaderPair(device, "assets/shaders/weather.vert.spv", "assets/shaders/weather.frag.spv", "weather");
    if (!shaders) return;
    const auto build = [&](const VkPipelineColorBlendAttachmentState& blend) {
        return PipelineBuilder()
            .setShaders(shaders.vertStage, shaders.fragStage)
            .setVertexInput({}, {})
            .setTopology(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST)
            .setRasterization(VK_POLYGON_MODE_FILL, VK_CULL_MODE_NONE)
            .setDepthTest(true, false, VK_COMPARE_OP_LESS)
            .setColorBlendAttachment(blend)
            .setMultisample(vkCtx->getMsaaSamples())
            .setLayout(pipelineLayout_)
            .setRenderPass(vkCtx->getImGuiRenderPass())
            .setDynamicStates(viewportAndScissorDynamic())
            .build(device, vkCtx->getPipelineCache());
    };
    waterPipeline_ = build(blendModulate2x());
    snowPipeline_ = build(PipelineBuilder::blendAlpha());
    if (!waterPipeline_ || !snowPipeline_) LOG_ERROR("Failed to create weather pipelines");
}

bool Weather::initialize(VkContext* ctx, VkDescriptorSetLayout perFrameLayout) {
    vkCtx = ctx;
    VkDevice device = vkCtx->getDevice();

    VkDescriptorSetLayoutBinding bindings[4]{};
    for (uint32_t b = 0; b < 4; ++b) {
        bindings[b].binding = b;
        bindings[b].descriptorCount = 1;
        bindings[b].descriptorType = b == 0 ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER
                                            : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        bindings[b].stageFlags = b == 0 ? VK_SHADER_STAGE_VERTEX_BIT : VK_SHADER_STAGE_FRAGMENT_BIT;
    }
    VkDescriptorSetLayoutCreateInfo layoutCI{};
    layoutCI.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layoutCI.bindingCount = 4;
    layoutCI.pBindings = bindings;
    if (vkCreateDescriptorSetLayout(device, &layoutCI, nullptr, &setLayout_) != VK_SUCCESS) return false;

    pipelineLayout_ = createPipelineLayout(device, {perFrameLayout, setLayout_},
                                           {{kPushStages, 0, sizeof(WeatherPush)}});
    if (pipelineLayout_ == VK_NULL_HANDLE) {
        LOG_ERROR("Failed to create weather pipeline layout");
        return false;
    }
    buildPipelines();
    if (!waterPipeline_ || !snowPipeline_) return false;

    for (auto& buffer : groundBuffer_) {
        buffer = createBuffer(vkCtx->getAllocator(), sizeof(float) * GRID * GRID,
                              VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, VMA_MEMORY_USAGE_CPU_TO_GPU);
        if (!buffer.buffer) return false;
    }

    // Nearest cells first, so the ground underfoot is known before the edge.
    cellOrder_.clear();
    for (int y = -GRID / 2; y < GRID / 2; ++y)
        for (int x = -GRID / 2; x < GRID / 2; ++x) cellOrder_.emplace_back(x, y);
    std::sort(cellOrder_.begin(), cellOrder_.end(), [](const glm::ivec2& a, const glm::ivec2& b) {
        return a.x * a.x + a.y * a.y < b.x * b.x + b.y * b.y;
    });
    ground_.assign(GRID * GRID, GROUND_UNKNOWN);
    groundOwner_.assign(GRID * GRID, glm::ivec2(INT32_MIN));
    return true;
}

bool Weather::loadTextures(pipeline::AssetManager& assets) {
    static constexpr const char* kPaths[3] = {
        "textures\\Weather\\RainDrop01.blp",
        "textures\\Weather\\RainDropSplash01.blp",
        "textures\\Weather\\SnowFlake01.blp"};
    VkDevice device = vkCtx->getDevice();
    for (int t = 0; t < 3; ++t) {
        if (textures_[t] && textures_[t]->isValid()) continue;
        auto image = assets.loadTexture(kPaths[t]);
        auto tex = std::make_unique<VkTexture>();
        if (!image.isValid() || !tex->uploadBLP(*vkCtx, image)) {
            tex->destroy(device, vkCtx->getAllocator());
            LOG_WARNING("Weather: could not load ", kPaths[t]);
            return false;
        }
        tex->createSampler(device, VK_FILTER_LINEAR, VK_FILTER_LINEAR,
                           VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
        textures_[t] = std::move(tex);
    }

    if (descriptorPool_) {
        vkDestroyDescriptorPool(device, descriptorPool_, nullptr);
        descriptorPool_ = VK_NULL_HANDLE;
    }
    VkDescriptorPoolSize sizes[2] = {{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, FRAMES},
                                     {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, FRAMES * 3}};
    VkDescriptorPoolCreateInfo poolCI{};
    poolCI.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolCI.maxSets = FRAMES;
    poolCI.poolSizeCount = 2;
    poolCI.pPoolSizes = sizes;
    if (vkCreateDescriptorPool(device, &poolCI, nullptr, &descriptorPool_) != VK_SUCCESS) return false;

    for (uint32_t f = 0; f < FRAMES; ++f) {
        VkDescriptorSetAllocateInfo alloc{};
        alloc.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        alloc.descriptorPool = descriptorPool_;
        alloc.descriptorSetCount = 1;
        alloc.pSetLayouts = &setLayout_;
        if (vkAllocateDescriptorSets(device, &alloc, &sets_[f]) != VK_SUCCESS) {
            vkDestroyDescriptorPool(device, descriptorPool_, nullptr);
            descriptorPool_ = VK_NULL_HANDLE;
            return false;
        }

        VkDescriptorBufferInfo ground{groundBuffer_[f].buffer, 0, VK_WHOLE_SIZE};
        VkDescriptorImageInfo images[3];
        VkWriteDescriptorSet writes[4]{};
        for (uint32_t b = 0; b < 4; ++b) {
            writes[b].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[b].dstSet = sets_[f];
            writes[b].dstBinding = b;
            writes[b].descriptorCount = 1;
            if (b == 0) {
                writes[b].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
                writes[b].pBufferInfo = &ground;
            } else {
                images[b - 1] = textures_[b - 1]->descriptorInfo();
                writes[b].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                writes[b].pImageInfo = &images[b - 1];
            }
        }
        vkUpdateDescriptorSets(device, 4, writes, 0, nullptr);
    }
    return true;
}

void Weather::recreatePipelines() {
    if (!vkCtx) return;
    destroy(vkCtx->getDevice(), waterPipeline_);
    destroy(vkCtx->getDevice(), snowPipeline_);
    buildPipelines();
}

void Weather::update(const Camera& camera, float deltaTime, pipeline::AssetManager* assets,
                     const GroundQuery& groundAt) {
    if (!enabled || weatherType == Type::NONE || !vkCtx) return;
    if (!ready_ && assets) {
        if (textureRetryIn_ > 0.0f) {
            textureRetryIn_ -= deltaTime;
        }
        if (textureRetryIn_ <= 0.0f) {
            ready_ = loadTextures(*assets);
            if (!ready_) textureRetryIn_ = 5.0f;
        }
    }
    // Wrapped where a float still resolves a drop's fall to a hundredth of a
    // yard. Every drop jumps once each ten minutes, between two frames.
    time_ = std::fmod(time_ + deltaTime, 600.0f);
    updateGround(camera.getPosition(), groundAt);
}

/// Keeps the height of whatever is under the sky in each cell round the camera.
/// Only a cell that has just come into range is asked for, and only a fraction
/// of a millisecond's worth of them a frame.
void Weather::updateGround(const glm::vec3& cameraPos, const GroundQuery& groundAt) {
    if (!groundAt) return;
    const glm::ivec2 centre(static_cast<int>(std::floor(cameraPos.x / CELL)),
                            static_cast<int>(std::floor(cameraPos.y / CELL)));
    const auto started = std::chrono::steady_clock::now();
    bool spent = false;
    for (const glm::ivec2& offset : cellOrder_) {
        const glm::ivec2 cell = centre + offset;
        const std::size_t slot = static_cast<std::size_t>((cell.y & (GRID - 1)) * GRID + (cell.x & (GRID - 1)));
        if (groundOwner_[slot] == cell) continue;
        ground_[slot] = GROUND_UNKNOWN;
        if (spent) continue;
        const auto height = groundAt((static_cast<float>(cell.x) + 0.5f) * CELL,
                                     (static_cast<float>(cell.y) + 0.5f) * CELL, cameraPos.z + BOX_HEIGHT);
        ground_[slot] = height.value_or(GROUND_UNKNOWN);
        groundOwner_[slot] = cell;
        spent = std::chrono::steady_clock::now() - started > std::chrono::microseconds(300);
    }
}

void Weather::render(VkCommandBuffer cmd, VkDescriptorSet perFrameSet) {
    if (!enabled || weatherType == Type::NONE || !ready_ || !waterPipeline_ || !snowPipeline_) return;
    const uint32_t frame = vkCtx->getCurrentFrame() % FRAMES;
    if (void* mapped = groundBuffer_[frame].info.pMappedData) {
        std::memcpy(mapped, ground_.data(), ground_.size() * sizeof(float));
    }

    const VkDescriptorSet sets[2] = {perFrameSet, sets_[frame]};
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout_, 0, 2, sets, 0, nullptr);
    const auto draw = [&](VkPipeline pipeline, int kind, uint32_t vertices, int count) {
        if (count <= 0) return;
        const WeatherPush push{time_, intensity, kind};
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        vkCmdPushConstants(cmd, pipelineLayout_, kPushStages, 0, sizeof(push), &push);
        vkCmdDraw(cmd, vertices, static_cast<uint32_t>(count), 0, 0);
    };
    if (weatherType == Type::SNOW) {
        draw(snowPipeline_, 2, 6, getParticleCount());
    } else {
        draw(waterPipeline_, 1, 6, static_cast<int>(RAIN_PER_SECOND * SPLASH_SECONDS * intensity * densityScale_));
        draw(waterPipeline_, 0, 3, getParticleCount());
    }
}

void Weather::setIntensity(float intensity) {
    this->intensity = glm::clamp(intensity, 0.0f, 1.0f);
}

int Weather::getParticleCount() const {
    if (weatherType == Type::NONE) return 0;
    const bool snow = weatherType == Type::SNOW;
    const float perSecond = snow ? SNOW_PER_SECOND : RAIN_PER_SECOND;
    const float fallSpeed = snow ? 2.0f + 3.5f * intensity : 28.0f + 4.0f * intensity;
    return static_cast<int>(perSecond * intensity * densityScale_ * BOX_HEIGHT / fallSpeed);
}

void Weather::shutdown() {
    if (!vkCtx) return;
    VkDevice device = vkCtx->getDevice();
    for (auto& texture : textures_) {
        if (texture) texture->destroy(device, vkCtx->getAllocator());
        texture.reset();
    }
    if (descriptorPool_) vkDestroyDescriptorPool(device, descriptorPool_, nullptr);
    descriptorPool_ = VK_NULL_HANDLE;
    for (auto& buffer : groundBuffer_) destroyBuffer(vkCtx->getAllocator(), buffer);
    destroy(device, waterPipeline_);
    destroy(device, snowPipeline_);
    if (pipelineLayout_) vkDestroyPipelineLayout(device, pipelineLayout_, nullptr);
    pipelineLayout_ = VK_NULL_HANDLE;
    if (setLayout_) vkDestroyDescriptorSetLayout(device, setLayout_, nullptr);
    setLayout_ = VK_NULL_HANDLE;
    ready_ = false;
    textureRetryIn_ = 0.0f;
    vkCtx = nullptr;
}

// ---------------------------------------------------------------------------
// Zone-based weather configuration
// ---------------------------------------------------------------------------

void Weather::setZoneWeather(uint32_t zoneId, Type type, float minIntensity, float maxIntensity, float probability) {
    zoneWeatherTable_[zoneId] = {.type = type, .minIntensity = minIntensity, .maxIntensity = maxIntensity, .probability = probability};
}

void Weather::initializeZoneWeatherDefaults() {
    if (zoneWeatherInitialized_) return;
    zoneWeatherInitialized_ = true;

    // Eastern Kingdoms zones
    // Duskwood's persistent atmosphere is supplied by its lighting fog profile.
    // Do not synthesize rain here: the streak particles read as wind-blown fog.
    // Renderer also suppresses server rain in Duskwood so its fog stays legible.
    setZoneWeather(11,   Type::RAIN, 0.1f, 0.4f, 0.15f);  // Wetlands - moderate rain
    setZoneWeather(8,    Type::RAIN, 0.1f, 0.5f, 0.2f);   // Swamp of Sorrows
    setZoneWeather(33,   Type::RAIN, 0.2f, 0.7f, 0.25f);  // Stranglethorn Vale
    setZoneWeather(44,   Type::RAIN, 0.1f, 0.3f, 0.1f);   // Redridge Mountains - light rain
    setZoneWeather(36,   Type::RAIN, 0.1f, 0.4f, 0.15f);  // Alterac Mountains
    setZoneWeather(45,   Type::RAIN, 0.1f, 0.3f, 0.1f);   // Arathi Highlands
    setZoneWeather(267,  Type::RAIN, 0.2f, 0.5f, 0.2f);   // Hillsbrad Foothills
    setZoneWeather(28,   Type::RAIN, 0.1f, 0.3f, 0.1f);   // Western Plaguelands - occasional rain
    setZoneWeather(139,  Type::RAIN, 0.1f, 0.3f, 0.1f);   // Eastern Plaguelands

    // Snowy zones
    setZoneWeather(1,    Type::SNOW, 0.2f, 0.6f, 0.3f);   // Dun Morogh
    setZoneWeather(51,   Type::SNOW, 0.1f, 0.5f, 0.2f);   // Searing Gorge (occasional)
    setZoneWeather(41,   Type::SNOW, 0.1f, 0.4f, 0.15f);  // Deadwind Pass
    setZoneWeather(2817, Type::SNOW, 0.3f, 0.7f, 0.4f);   // Crystalsong Forest
    setZoneWeather(67,   Type::SNOW, 0.2f, 0.6f, 0.35f);  // Storm Peaks
    setZoneWeather(65,   Type::SNOW, 0.2f, 0.5f, 0.3f);   // Dragonblight
    setZoneWeather(394,  Type::SNOW, 0.1f, 0.4f, 0.2f);   // Grizzly Hills
    setZoneWeather(495,  Type::SNOW, 0.3f, 0.8f, 0.5f);   // Howling Fjord
    setZoneWeather(210,  Type::SNOW, 0.2f, 0.5f, 0.25f);  // Icecrown
    setZoneWeather(3537, Type::SNOW, 0.2f, 0.6f, 0.3f);   // Borean Tundra
    setZoneWeather(4742, Type::SNOW, 0.2f, 0.5f, 0.3f);   // Hrothgar's Landing

    // Kalimdor zones
    setZoneWeather(15,   Type::RAIN, 0.1f, 0.4f, 0.15f);  // Dustwallow Marsh
    setZoneWeather(16,   Type::RAIN, 0.1f, 0.3f, 0.1f);   // Azshara
    setZoneWeather(148,  Type::RAIN, 0.1f, 0.4f, 0.15f);  // Darkshore
    setZoneWeather(331,  Type::RAIN, 0.1f, 0.3f, 0.1f);   // Ashenvale
    setZoneWeather(405,  Type::RAIN, 0.1f, 0.3f, 0.1f);   // Desolace
    setZoneWeather(490,  Type::RAIN, 0.1f, 0.4f, 0.15f);  // Un'Goro Crater
    setZoneWeather(493,  Type::RAIN, 0.1f, 0.3f, 0.1f);   // Moonglade

    // Winterspring is snowy
    setZoneWeather(618,  Type::SNOW, 0.2f, 0.6f, 0.3f);   // Winterspring

    // Outland
    setZoneWeather(3483, Type::RAIN, 0.1f, 0.3f, 0.1f);   // Hellfire Peninsula (occasional)
    setZoneWeather(3521, Type::RAIN, 0.1f, 0.4f, 0.15f);  // Zangarmarsh
    setZoneWeather(3519, Type::RAIN, 0.1f, 0.3f, 0.1f);   // Terokkar Forest
}

void Weather::updateZoneWeather(uint32_t zoneId, float deltaTime) {
    if (!zoneWeatherInitialized_) {
        initializeZoneWeatherDefaults();
    }

    // Zone changed - reset weather cycle
    if (zoneId != currentWeatherZone_) {
        currentWeatherZone_ = zoneId;
        zoneWeatherTimer_ = 0.0f;

        auto it = zoneWeatherTable_.find(zoneId);
        if (it == zoneWeatherTable_.end()) {
            // Zone has no configured weather - clear gradually
            targetIntensity_ = 0.0f;
        } else {
            // Roll whether weather is active based on probability
            float roll = weatherRandFloat();
            zoneWeatherActive_ = (roll < it->second.probability);

            if (zoneWeatherActive_) {
                weatherType = it->second.type;
                // Random intensity within configured range
                float t = weatherRandFloat();
                targetIntensity_ = glm::mix(it->second.minIntensity, it->second.maxIntensity, t);
                // Random cycle duration: 3-8 minutes
                zoneWeatherCycleDuration_ = 180.0f + weatherRandFloat() * 300.0f;
            } else {
                targetIntensity_ = 0.0f;
                zoneWeatherCycleDuration_ = 120.0f + weatherRandFloat() * 180.0f;
            }
        }
    }

    // Smooth intensity transitions
    float transitionSpeed = 0.15f * deltaTime; // ~7 seconds to full transition
    if (intensity < targetIntensity_) {
        intensity = std::min(intensity + transitionSpeed, targetIntensity_);
    } else if (intensity > targetIntensity_) {
        intensity = std::max(intensity - transitionSpeed, targetIntensity_);
    }

    // If intensity reached zero and target is zero, clear weather type
    if (intensity <= 0.01f && targetIntensity_ <= 0.01f) {
        if (weatherType != Type::NONE) {
            weatherType = Type::NONE;
        }
    }

    // Weather cycling - periodically re-roll weather
    zoneWeatherTimer_ += deltaTime;
    if (zoneWeatherTimer_ >= zoneWeatherCycleDuration_ && zoneWeatherCycleDuration_ > 0.0f) {
        zoneWeatherTimer_ = 0.0f;

        auto it = zoneWeatherTable_.find(zoneId);
        if (it != zoneWeatherTable_.end()) {
            float roll = weatherRandFloat();
            zoneWeatherActive_ = (roll < it->second.probability);

            if (zoneWeatherActive_) {
                weatherType = it->second.type;
                float t = weatherRandFloat();
                targetIntensity_ = glm::mix(it->second.minIntensity, it->second.maxIntensity, t);
            } else {
                targetIntensity_ = 0.0f;
            }

            // New cycle duration
            zoneWeatherCycleDuration_ = 180.0f + weatherRandFloat() * 300.0f;
        }
    }
}

} // namespace rendering
} // namespace wowee
