// Battleground score world state keys verified against WorldStateUI.dbc and
// AzerothCore's WorldStateDefines.h.
#include <catch_amalgamated.hpp>

#include "game/bg_score_defs.hpp"

using namespace wowee::game;

TEST_CASE("battleground world state keys match 3.3.5a WorldStateUI.dbc", "[bg_score]") {
    const auto* wsg = findBgScoreDef(489);
    REQUIRE(wsg != nullptr);
    CHECK(wsg->allianceKey == 1581);
    CHECK(wsg->hordeKey == 1582);
    CHECK(wsg->maxKey == 1601);

    const auto* ab = findBgScoreDef(529);
    REQUIRE(ab != nullptr);
    CHECK(ab->allianceKey == 1776);
    CHECK(ab->hordeKey == 1777);
    CHECK(ab->maxKey == 1780);

    const auto* av = findBgScoreDef(30);
    REQUIRE(av != nullptr);
    CHECK(av->allianceKey == 3127);
    CHECK(av->hordeKey == 3128);

    const auto* ey = findBgScoreDef(566);
    REQUIRE(ey != nullptr);
    CHECK(ey->allianceKey == 2749);
    CHECK(ey->hordeKey == 2750);

    const auto* ic = findBgScoreDef(628);
    REQUIRE(ic != nullptr);
    CHECK(ic->allianceKey == 4226);
    CHECK(ic->hordeKey == 4227);
}
