// The shadow casters kept by model, against instances that come, go and take
// each other's places.
//
// M2Renderer removes an instance by moving the last one into its slot, so an
// index held here can come to mean another doodad. One left stale is a shadow
// cast by the wrong model, or a read past the end of the instances.
#include <catch_amalgamated.hpp>
#include "rendering/m2_shadow_set.hpp"

#include <algorithm>
#include <random>
#include <utility>
#include <vector>

using wowee::rendering::M2ShadowCaster;
using wowee::rendering::M2ShadowSet;

namespace {
/// Model and index of every caster, in an order that can be compared.
std::vector<std::pair<uint32_t, uint32_t>> held(const M2ShadowSet& set) {
    std::vector<std::pair<uint32_t, uint32_t>> out;
    for (const auto& c : set.casters()) out.emplace_back(c.modelId, c.index);
    std::sort(out.begin(), out.end());
    return out;
}

bool sideBySide(const M2ShadowSet& set) {
    const auto& c = set.casters();
    return std::is_sorted(c.begin(), c.end(), [](const auto& a, const auto& b) {
        return a.modelId < b.modelId;
    });
}
} // namespace

TEST_CASE("Casters added in any order end up by model", "[m2][shadow]") {
    M2ShadowSet set;
    set.add({.modelId = 7, .index = 0});
    set.add({.modelId = 3, .index = 1});
    set.add({.modelId = 7, .index = 2});
    set.settle();
    CHECK(sideBySide(set));
    set.add({.modelId = 5, .index = 3});
    set.add({.modelId = 3, .index = 4});
    set.settle();
    CHECK(sideBySide(set));
    CHECK(held(set) == std::vector<std::pair<uint32_t, uint32_t>>{
                           {3, 1}, {3, 4}, {5, 3}, {7, 0}, {7, 2}});
}

TEST_CASE("A caster is found before it is filed as well as after", "[m2][shadow]") {
    M2ShadowSet set;
    set.add({.modelId = 9, .index = 0});
    set.settle();
    set.add({.modelId = 2, .index = 1});
    CHECK(set.markMoved(2, 1));
    CHECK(set.markMoved(9, 0));
    CHECK_FALSE(set.markMoved(9, 1));
    CHECK_FALSE(set.markMoved(4, 0));
    set.settle();
    REQUIRE(set.casters().size() == 2);
    CHECK(set.casters()[0].moved);
    CHECK(set.casters()[1].moved);
}

TEST_CASE("Erasing what is not there changes nothing", "[m2][shadow]") {
    M2ShadowSet set;
    set.erase(1, 0);
    set.add({.modelId = 1, .index = 0});
    set.settle();
    set.erase(1, 5);
    set.erase(2, 0);
    CHECK(set.casters().size() == 1);
}

TEST_CASE("The set follows the instances through swap-removes", "[m2][shadow]") {
    std::mt19937 rng(12340);
    std::vector<uint32_t> instances;  // the model of each
    M2ShadowSet set;

    for (int step = 0; step < 4000; ++step) {
        if (instances.empty() || rng() % 5 < 3) {
            const uint32_t model = rng() % 12;
            set.add({.modelId = model, .index = static_cast<uint32_t>(instances.size())});
            instances.push_back(model);
        } else {
            // As M2Renderer::removeInstance: the last one takes the hole.
            const auto hole = static_cast<uint32_t>(rng() % instances.size());
            const auto last = static_cast<uint32_t>(instances.size() - 1);
            set.erase(instances[hole], hole);
            if (hole != last) set.reindex(instances[last], last, hole);
            instances[hole] = instances[last];
            instances.pop_back();
        }
        if (rng() % 4 == 0) {
            set.settle();
            REQUIRE(sideBySide(set));
        }
        std::vector<std::pair<uint32_t, uint32_t>> expected;
        for (uint32_t i = 0; i < instances.size(); ++i) expected.emplace_back(instances[i], i);
        std::sort(expected.begin(), expected.end());
        REQUIRE(held(set) == expected);
    }
}
