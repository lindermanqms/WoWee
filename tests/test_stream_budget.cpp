// One amount of main-thread time a frame for loading and unloading terrain.
//
// Each had its own, so a frame that crossed a tile border spent both, on top of
// whatever had already made it slow.
#include <catch_amalgamated.hpp>
#include "rendering/stream_budget.hpp"

using wowee::rendering::StreamBudget;

namespace {
StreamBudget settledAt(float deltaTime) {
    StreamBudget budget;
    for (int i = 0; i < 200; ++i) budget.next(deltaTime, false);
    return budget;
}
} // namespace

TEST_CASE("A steady frame gets the whole amount", "[terrain][budget]") {
    StreamBudget budget;
    CHECK(budget.next(0.014f, false) == StreamBudget::kOnFootMs);
    CHECK(budget.next(0.014f, false) == StreamBudget::kOnFootMs);
}

TEST_CASE("The frame after a slow one gets little, never nothing", "[terrain][budget]") {
    StreamBudget budget = settledAt(0.014f);
    CHECK(budget.next(0.030f, false) == StreamBudget::kSlowFrameMs);
    CHECK(StreamBudget::kSlowFrameMs > 0.0f);
    CHECK(budget.next(0.014f, false) == StreamBudget::kOnFootMs);
}

TEST_CASE("A long stall does not hide the next one", "[terrain][budget]") {
    StreamBudget budget = settledAt(0.014f);
    budget.next(2.0f, false);
    CHECK(budget.next(0.030f, false) == StreamBudget::kSlowFrameMs);
}

TEST_CASE("A machine that is always slow still loads at full speed", "[terrain][budget]") {
    StreamBudget budget = settledAt(0.014f);
    for (int i = 0; i < 200; ++i) budget.next(0.040f, false);
    CHECK(budget.next(0.040f, false) == StreamBudget::kOnFootMs);
}

TEST_CASE("A taxi keeps its larger amount on a slow frame", "[terrain][budget]") {
    StreamBudget budget = settledAt(0.014f);
    CHECK(budget.next(0.050f, true) == StreamBudget::kTaxiMs);
}

TEST_CASE("Loading leaves room only when there is something to unload", "[terrain][budget]") {
    CHECK(StreamBudget::loadShare(3.0f, false) == 3.0f);
    CHECK(StreamBudget::loadShare(3.0f, true) < 3.0f);
    CHECK(StreamBudget::loadShare(3.0f, true) > 0.0f);
}
