#include <catch_amalgamated.hpp>

#include "game/attack_power.hpp"

using wowee::game::attackPowerForStat;

namespace {

constexpr uint8_t kWarrior     = 1;
constexpr uint8_t kPaladin     = 2;
constexpr uint8_t kHunter      = 3;
constexpr uint8_t kRogue       = 4;
constexpr uint8_t kPriest      = 5;
constexpr uint8_t kDeathKnight = 6;
constexpr uint8_t kShaman      = 7;
constexpr uint8_t kMage        = 8;
constexpr uint8_t kWarlock     = 9;
constexpr uint8_t kDruid       = 11;

constexpr uint8_t kNoForm      = 0;
constexpr uint8_t kFormCat     = 1;
constexpr uint8_t kFormBear    = 5;
constexpr uint8_t kFormDireBear = 8;

}  // namespace

TEST_CASE("Strength attack power per WotLK class", "[stats][attack_power]") {
    constexpr int kStrength = 1;
    // 2 AP per Strength above 10
    for (uint8_t cls : {kWarrior, kPaladin, kDeathKnight, kDruid}) {
        CHECK(attackPowerForStat(cls, kNoForm, kStrength, 10.0) == Catch::Approx(0.0));
        CHECK(attackPowerForStat(cls, kNoForm, kStrength, 50.0) == Catch::Approx(80.0));
    }
    // 1 AP per Strength above 10
    for (uint8_t cls : {kHunter, kRogue, kPriest, kShaman, kMage, kWarlock}) {
        CHECK(attackPowerForStat(cls, kNoForm, kStrength, 10.0) == Catch::Approx(0.0));
        CHECK(attackPowerForStat(cls, kNoForm, kStrength, 50.0) == Catch::Approx(40.0));
    }
}

TEST_CASE("Agility attack power per WotLK class and Druid form", "[stats][attack_power]") {
    constexpr int kAgility = 2;
    // 1 AP per Agility above 10
    for (uint8_t cls : {kHunter, kRogue, kShaman}) {
        CHECK(attackPowerForStat(cls, kNoForm, kAgility, 10.0) == Catch::Approx(0.0));
        CHECK(attackPowerForStat(cls, kNoForm, kAgility, 50.0) == Catch::Approx(40.0));
    }
    // 0 AP from Agility
    for (uint8_t cls : {kWarrior, kPaladin, kPriest, kDeathKnight, kMage, kWarlock}) {
        CHECK(attackPowerForStat(cls, kNoForm, kAgility, 50.0) == Catch::Approx(0.0));
    }
    // Druid gains Agility AP in Cat Form only
    CHECK(attackPowerForStat(kDruid, kFormCat, kAgility, 50.0) == Catch::Approx(40.0));
    CHECK(attackPowerForStat(kDruid, kNoForm, kAgility, 50.0) == Catch::Approx(0.0));
    CHECK(attackPowerForStat(kDruid, kFormBear, kAgility, 50.0) == Catch::Approx(0.0));
    CHECK(attackPowerForStat(kDruid, kFormDireBear, kAgility, 50.0) == Catch::Approx(0.0));
}

TEST_CASE("Other stats, low values, and unknown classes return zero", "[stats][attack_power]") {
    CHECK(attackPowerForStat(kWarrior, kNoForm, 1, 5.0) == Catch::Approx(0.0));
    CHECK(attackPowerForStat(kRogue, kNoForm, 2, 0.0) == Catch::Approx(0.0));
    CHECK(attackPowerForStat(kWarrior, kNoForm, 3, 100.0) == Catch::Approx(0.0));
    CHECK(attackPowerForStat(kMage, kNoForm, 4, 100.0) == Catch::Approx(0.0));
    CHECK(attackPowerForStat(kPriest, kNoForm, 5, 100.0) == Catch::Approx(0.0));
    CHECK(attackPowerForStat(0, kNoForm, 1, 100.0) == Catch::Approx(0.0));
}
