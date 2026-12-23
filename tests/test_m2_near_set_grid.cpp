// Regression test for M2NearSetGrid: verifies incremental insert, update,
// extra-flag toggling, and swap-remove against a full rebuild from scratch.
#include <catch_amalgamated.hpp>

#include <algorithm>
#include <random>
#include <vector>

#include "rendering/m2_near_set_grid.hpp"

using namespace wowee::rendering;

namespace {

struct Item {
    uint32_t id = 0;
    float x = 0.0f;
    float y = 0.0f;
    bool extra = false;
};

std::vector<uint32_t> queryIds(const M2NearSetGrid& grid,
                               const std::vector<Item>& items,
                               float minX, float minY, float maxX, float maxY) {
    std::vector<uint32_t> out;
    grid.forEachInBox(minX, minY, maxX, maxY, [&](uint32_t slot) {
        REQUIRE(slot < items.size());
        out.push_back(items[slot].id);
    });
    std::sort(out.begin(), out.end());
    return out;
}

M2NearSetGrid rebuildFromScratch(const std::vector<Item>& items) {
    M2NearSetGrid fresh;
    for (size_t i = 0; i < items.size(); ++i) {
        fresh.insert(static_cast<uint32_t>(i), items[i].x, items[i].y, items[i].extra);
    }
    return fresh;
}

} // namespace

TEST_CASE("negative and boundary coordinates floor cleanly", "[m2nearsetgrid]") {
    CHECK(M2NearSetGrid::toCell(0.0f) == 0);
    CHECK(M2NearSetGrid::toCell(63.99f) == 0);
    CHECK(M2NearSetGrid::toCell(64.0f) == 1);
    CHECK(M2NearSetGrid::toCell(-0.01f) == -1);
    CHECK(M2NearSetGrid::toCell(-64.0f) == -1);
    CHECK(M2NearSetGrid::toCell(-64.01f) == -2);
    CHECK(M2NearSetGrid::toCell(-1.0e20f) == M2NearSetGrid::toCell(-M2NearSetGrid::kMaxCoord));
    CHECK(M2NearSetGrid::toCell(1.0e20f) == M2NearSetGrid::toCell(M2NearSetGrid::kMaxCoord));
}

TEST_CASE("out-of-range query boxes are ignored safely", "[m2nearsetgrid]") {
    M2NearSetGrid grid;
    grid.insert(0, 0.0f, 0.0f, false);
    int visited = 0;
    grid.forEachInBox(-1.0e20f, -10.0f, 1.0e20f, 10.0f, [&](uint32_t) { ++visited; });
    CHECK(visited == 0);
}

TEST_CASE("extra slots are yielded outside the box without duplicates inside", "[m2nearsetgrid]") {
    M2NearSetGrid grid;
    std::vector<Item> items = {
        {10, 10.0f, 10.0f, true},
        {20, 500.0f, 500.0f, true},
        {30, 500.0f, 500.0f, false},
    };
    for (size_t i = 0; i < items.size(); ++i) {
        grid.insert(static_cast<uint32_t>(i), items[i].x, items[i].y, items[i].extra);
    }

    CHECK(grid.extraCount() == 2);
    // Item 10 is inside the box (must appear once), item 20 is outside but extra,
    // item 30 is outside and normal.
    CHECK(queryIds(grid, items, 0.0f, 0.0f, 32.0f, 32.0f) == std::vector<uint32_t>{10, 20});
    CHECK(queryIds(grid, items, -200.0f, -200.0f, -100.0f, -100.0f) == std::vector<uint32_t>{10, 20});
}

TEST_CASE("incremental updates match full rebuild after random churn", "[m2nearsetgrid]") {
    std::mt19937 rng(12345);
    std::uniform_real_distribution<float> posDist(-512.0f, 512.0f);
    std::uniform_real_distribution<float> boxHalfDist(16.0f, 256.0f);
    std::uniform_int_distribution<int> opDist(0, 99);
    std::uniform_int_distribution<int> extraDist(0, 15);

    M2NearSetGrid grid;
    std::vector<Item> items;
    uint32_t nextId = 1;

    for (int step = 0; step < 1500; ++step) {
        const int op = opDist(rng);
        if (items.empty() || op < 45) {
            Item it{nextId++, posDist(rng), posDist(rng), extraDist(rng) == 0};
            const auto slot = static_cast<uint32_t>(items.size());
            items.push_back(it);
            grid.insert(slot, it.x, it.y, it.extra);
        } else if (op < 70) {
            std::uniform_int_distribution<size_t> pick(0, items.size() - 1);
            const size_t slot = pick(rng);
            items[slot].x = posDist(rng);
            items[slot].y = posDist(rng);
            items[slot].extra = extraDist(rng) == 0;
            grid.update(static_cast<uint32_t>(slot), items[slot].x, items[slot].y, items[slot].extra);
        } else if (op < 80) {
            std::uniform_int_distribution<size_t> pick(0, items.size() - 1);
            const size_t slot = pick(rng);
            items[slot].extra = !items[slot].extra;
            grid.setExtra(static_cast<uint32_t>(slot), items[slot].extra);
        } else {
            std::uniform_int_distribution<size_t> pick(0, items.size() - 1);
            const size_t hole = pick(rng);
            grid.eraseSwapRemove(static_cast<uint32_t>(hole));
            if (hole < items.size() - 1) {
                items[hole] = items.back();
            }
            items.pop_back();
        }

        if (step % 75 == 0 || step == 1499) {
            REQUIRE(grid.size() == items.size());
            const M2NearSetGrid rebuilt = rebuildFromScratch(items);
            CHECK(grid.extraCount() == rebuilt.extraCount());
            for (int q = 0; q < 5; ++q) {
                const float cx = posDist(rng);
                const float cy = posDist(rng);
                const float half = boxHalfDist(rng);
                const auto incRes = queryIds(grid, items, cx - half, cy - half, cx + half, cy + half);
                const auto refRes = queryIds(rebuilt, items, cx - half, cy - half, cx + half, cy + half);
                CHECK(incRes == refRes);
                // Ensure no duplicates were emitted.
                CHECK(std::adjacent_find(incRes.begin(), incRes.end()) == incRes.end());
            }
        }
    }
}
