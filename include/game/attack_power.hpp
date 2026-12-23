#pragma once

#include <algorithm>
#include <cstdint>

namespace wowee::game {

/// Melee attack power contributed by a primary stat in WotLK 3.3.5a.
///
/// Mirrors Player::UpdateAttackPowerAndDamage in AzerothCore StatSystem.cpp:
/// the first 10 points of Strength or Agility contribute no attack power, and
/// class/form multipliers determine the gain per point above 10.
///
/// Used by GetAttackPowerForStat(statIndex, effectiveStat) for the paperdoll
/// Strength (1) and Agility (2) tooltips.
inline double attackPowerForStat(uint8_t classId, uint8_t shapeshiftForm,
                                 int statIndex, double statValue) {
    // FORM_CAT is 1 in both WotLK Spell.dbc and AzerothCore UnitDefines.h.
    constexpr uint8_t kFormCat = 1;
    const double aboveTen = std::max(0.0, statValue - 10.0);

    if (statIndex == 1) {  // Strength
        switch (classId) {
            case 1:  // Warrior
            case 2:  // Paladin
            case 6:  // Death Knight
            case 11: // Druid
                return aboveTen * 2.0;
            case 3:  // Hunter
            case 4:  // Rogue
            case 5:  // Priest
            case 7:  // Shaman
            case 8:  // Mage
            case 9:  // Warlock
                return aboveTen;
            default:
                return 0.0;
        }
    }

    if (statIndex == 2) {  // Agility
        switch (classId) {
            case 3:  // Hunter
            case 4:  // Rogue
            case 7:  // Shaman
                return aboveTen;
            case 11: // Druid (Cat Form only)
                return shapeshiftForm == kFormCat ? aboveTen : 0.0;
            default:
                return 0.0;
        }
    }

    return 0.0;
}

}  // namespace wowee::game
