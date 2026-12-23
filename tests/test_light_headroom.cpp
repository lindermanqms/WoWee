// The light a surface gets, held at one the way the original's vertex light is.

#include <catch_amalgamated.hpp>

#include "rendering/light_headroom.hpp"

using wowee::rendering::applyLightHeadroom;

TEST_CASE("a light already inside the range is untouched", "[light]") {
    const glm::vec3 ambient(0.30f, 0.35f, 0.40f);
    glm::vec3 diffuse(0.40f, 0.42f, 0.45f);
    applyLightHeadroom(ambient, diffuse);
    CHECK(diffuse == glm::vec3(0.40f, 0.42f, 0.45f));
}

TEST_CASE("full sun lands where the row clips to", "[light]") {
    // Azeroth's own light at noon: LightParams 12.
    const glm::vec3 ambient(0.408f, 0.510f, 0.604f);
    glm::vec3 diffuse(1.0f, 0.533f, 0.0f);
    const glm::vec3 clipped = glm::min(ambient + diffuse, glm::vec3(1.0f));
    applyLightHeadroom(ambient, diffuse);
    const glm::vec3 sum = ambient + diffuse;
    for (int c = 0; c < 3; ++c) CHECK(sum[c] == Catch::Approx(clipped[c]).epsilon(1e-5));
}

TEST_CASE("an ambient over one leaves no room and takes none", "[light]") {
    glm::vec3 diffuse(0.5f);
    applyLightHeadroom(glm::vec3(1.2f), diffuse);
    CHECK(diffuse == glm::vec3(0.0f));
}
