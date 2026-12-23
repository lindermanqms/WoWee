#pragma once

/// Room for the sun in a light that must not exceed one.
///
/// Lit shaders add `ambient + diffuse * N-dot-L`, and most LightParams rows
/// pass 1.0 in some channel at noon. The original's vertex light saturates
/// there, channel by channel, so ground facing the sun reaches what the row
/// clips to and ground in the shade keeps the row's ambient whole. Scaling the
/// two together kept the hue of the sum, but took a third of the light out of
/// every shaded place in the world, which in a forest is all of it.

#include <glm/glm.hpp>

namespace wowee::rendering {

inline void applyLightHeadroom(const glm::vec3& ambient, glm::vec3& diffuse) {
    diffuse = glm::min(diffuse, glm::max(glm::vec3(1.0f) - ambient, glm::vec3(0.0f)));
}

}  // namespace wowee::rendering
