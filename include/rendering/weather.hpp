#pragma once

#include "rendering/vk_utils.hpp"
#include <algorithm>

#include <vulkan/vulkan.h>
#include <vk_mem_alloc.h>
#include <glm/glm.hpp>
#include <functional>
#include <memory>
#include <optional>
#include <vector>
#include <unordered_map>

namespace wowee {
namespace pipeline { class AssetManager; }
namespace rendering {

class Camera;
class VkContext;
class VkTexture;

/**
 * @brief Rain, splashes and snow, as the 3.3.5a client drew them
 *
 * The shader places every drop from its number and the clock; the only thing
 * kept up here is how high the ground is around the camera, so splashes land
 * on it and a roof keeps the rain off.
 */
class Weather {
public:
    enum class Type {
        NONE,
        RAIN,
        SNOW,
        STORM
    };

    Weather();
    ~Weather();

    [[nodiscard]] bool initialize(VkContext* ctx, VkDescriptorSetLayout perFrameLayout);
    void recreatePipelines();
    /// The highest surface at or under z, for splashes and for what a roof covers.
    using GroundQuery = std::function<std::optional<float>(float x, float y, float z)>;
    void update(const Camera& camera, float deltaTime, pipeline::AssetManager* assets,
                const GroundQuery& groundAt);

    /**
     * @brief Render weather particles
     * @param cmd Command buffer to record into
     * @param perFrameSet Per-frame descriptor set (set 0, contains camera UBO)
     */
    void render(VkCommandBuffer cmd, VkDescriptorSet perFrameSet);

    /**
     * @brief Set weather type
     */
    void setWeatherType(Type type) { weatherType = type; }
    [[nodiscard]] Type getWeatherType() const { return weatherType; }

    /**
     * @brief Set weather intensity (0.0 = none, 1.0 = heavy)
     */
    void setIntensity(float intensity);
    [[nodiscard]] float getIntensity() const { return intensity; }

    /// How much of the weather to draw, as a fraction of what the current
    /// weather would use. The game's Weather Detail setting, which is a
    /// quality knob rather than a forecast: it says how heavily to draw the
    /// rain, not how hard it is raining.
    ///
    /// Intensity is the weather itself and comes from the server; this
    /// multiplies it, so turning the setting down thins every storm without
    /// making any of them a different storm.
    void setDensityScale(float scale) {
        densityScale_ = std::clamp(scale, 0.0f, 1.0f);
    }
    [[nodiscard]] float densityScale() const { return densityScale_; }

    /**
     * @brief Enable or disable weather
     */
    void setEnabled(bool enabled) { this->enabled = enabled; }
    [[nodiscard]] bool isEnabled() const { return enabled; }

    /**
     * @brief Get active particle count
     */
    [[nodiscard]] int getParticleCount() const;

    /**
     * @brief Zone weather configuration
     * Provides default weather per zone for single-player mode.
     * When connected to a server, SMSG_WEATHER overrides these.
     */
    struct ZoneWeather {
        Type type = Type::NONE;
        float minIntensity = 0.0f;     // Min intensity (varies over time)
        float maxIntensity = 0.0f;     // Max intensity
        float probability = 0.0f;      // Chance of weather being active (0-1)
    };

    /**
     * @brief Set weather for a zone (used for zone-based weather configuration)
     */
    void setZoneWeather(uint32_t zoneId, Type type, float minIntensity, float maxIntensity, float probability);

    /**
     * @brief Update weather based on current zone (single-player mode)
     * @param zoneId Current zone ID
     * @param deltaTime Time since last frame
     */
    void updateZoneWeather(uint32_t zoneId, float deltaTime);

    /**
     * @brief Initialize default zone weather table
     */
    void initializeZoneWeatherDefaults();

    /**
     * @brief Clean up Vulkan resources
     */
    void shutdown();

private:
    void buildPipelines();
    bool loadTextures(pipeline::AssetManager& assets);
    void updateGround(const glm::vec3& cameraPos, const GroundQuery& groundAt);

    // These three are the shader's as well; see weather.vert.glsl.
    static constexpr int GRID = 64;
    static constexpr float CELL = 1.5f;
    static constexpr uint32_t FRAMES = 2;

    VkContext* vkCtx = nullptr;
    VkPipeline waterPipeline_ = VK_NULL_HANDLE;
    VkPipeline snowPipeline_ = VK_NULL_HANDLE;
    VkPipelineLayout pipelineLayout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout setLayout_ = VK_NULL_HANDLE;
    VkDescriptorPool descriptorPool_ = VK_NULL_HANDLE;
    VkDescriptorSet sets_[FRAMES] = {};
    AllocatedBuffer groundBuffer_[FRAMES];
    std::unique_ptr<VkTexture> textures_[3];
    float textureRetryIn_ = 0.0f;
    bool ready_ = false;

    float time_ = 0.0f;
    std::vector<glm::ivec2> cellOrder_;
    std::vector<float> ground_;
    std::vector<glm::ivec2> groundOwner_;

    // Weather parameters
    bool enabled = false;
    Type weatherType = Type::NONE;
    float intensity = 0.5f;
    float densityScale_ = 1.0f;


    // Zone-based weather
    std::unordered_map<uint32_t, ZoneWeather> zoneWeatherTable_;
    uint32_t currentWeatherZone_ = 0;
    float zoneWeatherTimer_ = 0.0f;         // Time accumulator for weather cycling
    float zoneWeatherCycleDuration_ = 0.0f;  // Current cycle length
    bool zoneWeatherActive_ = false;         // Is zone weather currently active?
    float targetIntensity_ = 0.0f;           // Target intensity for smooth transitions
    bool zoneWeatherInitialized_ = false;
};

} // namespace rendering
} // namespace wowee
