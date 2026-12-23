#pragma once

/// Where the sun is, from the direction its light travels.
///
/// The lighting system gives a directional vector - the way the light goes -
/// so the sun is the other way. Below the horizon it stays below: this used to
/// be written inline in SkySystem::getSunPosition, which mirrored a sun under
/// the ground back up into the sky (`sunDir = dir` rather than `-dir`).
///
/// Only the lens flare asked where the sun was then, so all the mirror achieved
/// was to invent one for the flare to draw around, at a position no sun was at.
/// The flare's own height attenuation then read the mirrored height as a sun
/// climbing the sky and let it through unweakened. The sun shafts ask too now,
/// and would have streamed from the same invented sun.

#include <cmath>
#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>

namespace wowee::rendering {

/// The unit direction from the eye toward the sun.
///
/// A zero or degenerate directional means no sun has been given yet; straight
/// down is what the rest of the sky code falls back to, so the sun reads as
/// being straight up and everything that gates on height turns it off.
inline glm::vec3 sunDirectionFromLightDir(const glm::vec3& directionalDir) {
    const float lenSq = glm::dot(directionalDir, directionalDir);
    if (lenSq < 1e-8f) return glm::vec3(0.0f, 0.0f, 1.0f);
    return -directionalDir * glm::inversesqrt(lenSq);
}

/// The way the sun's light travels at a fraction of the day, as the original
/// has it. It is not the way from the disc in the sky: the azimuth never moves
/// and the height only sways between 20 and 37 degrees, day and night, so the
/// ground is never lit from under it. The angles are the client's own, 3.3.5a
/// Wow.exe at file offset 0x5786f4.
inline glm::vec3 sunlightDirection(float dayFraction) {
    constexpr float kTheta = 3.926991f;
    constexpr float kHigh = 2.2165682f;  // midnight and noon
    constexpr float kLow = 1.9198623f;   // six and eighteen
    const float quarter = glm::fract(dayFraction) * 4.0f;
    const float fromHigh = std::abs(glm::mod(quarter + 1.0f, 2.0f) - 1.0f);
    const float phi = glm::mix(kHigh, kLow, fromHigh);
    return {std::sin(phi) * std::cos(kTheta), std::sin(phi) * std::sin(kTheta), std::cos(phi)};
}

/// The way from the disc drawn in the sky, which does cross it.
inline glm::vec3 sunDiscDirection(float dayFraction) {
    const float angle = dayFraction * glm::two_pi<float>();
    return glm::normalize(glm::vec3(std::sin(angle) * 0.6f,
                                    -0.6f + std::cos(angle) * 0.4f,
                                    std::cos(angle) * 0.6f));
}

/// Where the sun falls on the screen.
struct SunOnScreen {
    /// False when the sun is behind the eye, where it has no place on screen.
    bool inFront = false;
    /// Framebuffer uv, (0,0) at the top left - the way every full-screen pass
    /// samples. Not clamped: a sun just past the edge still streams rays in.
    glm::vec2 uv{0.0f};
};

/// The sun's place on screen, for the view and projection the frame was drawn
/// with. A direction, so it is projected with w = 0: the sun is infinitely far,
/// and moving the camera does not move it.
inline SunOnScreen sunScreenPosition(const glm::mat4& view, const glm::mat4& projection,
                                     const glm::vec3& sunDir) {
    const glm::vec4 clip = projection * view * glm::vec4(sunDir, 0.0f);
    if (clip.w <= 1e-4f) return {};
    return {.inFront = true, .uv = glm::vec2(clip) / clip.w * 0.5f + 0.5f};
}

}  // namespace wowee::rendering
