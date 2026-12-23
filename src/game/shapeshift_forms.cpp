#include "game/shapeshift_forms.hpp"

#include "game/protocol_constants.hpp"

namespace wowee::game {
namespace {

// The order is the order the bar shows them, which is the order the client
// has always shown them and the order every index refers to.
//
// Dire Bear is deliberately absent. It replaces Bear Form on the same button
// rather than adding one, so a druid who has learned it has two spells for one
// slot; the bar shows Bear and casting it casts whichever the server accepts.
const ShapeshiftForm kDruid[] = {
    {.spellId = SPELL_BEAR_FORM,    .formId = 5,  .name = "Bear Form",         .icon = "Interface\\Icons\\Ability_Racial_BearForm"},
    {.spellId = SPELL_AQUATIC_FORM, .formId = 4,  .name = "Aquatic Form",      .icon = "Interface\\Icons\\Ability_Druid_AquaticForm"},
    {.spellId = SPELL_CAT_FORM,     .formId = 1,  .name = "Cat Form",          .icon = "Interface\\Icons\\Ability_Druid_CatForm"},
    {.spellId = SPELL_TRAVEL_FORM,  .formId = 3,  .name = "Travel Form",       .icon = "Interface\\Icons\\Ability_Druid_TravelForm"},
    {.spellId = SPELL_MOONKIN_FORM, .formId = 31, .name = "Moonkin Form",      .icon = "Interface\\Icons\\Spell_Nature_ForceOfNature"},
    {.spellId = SPELL_TREE_OF_LIFE, .formId = 2,  .name = "Tree of Life",      .icon = "Interface\\Icons\\Ability_Druid_TreeofLife"},
    {.spellId = SPELL_FLIGHT_FORM,  .formId = 29, .name = "Flight Form",       .icon = "Interface\\Icons\\Ability_Druid_FlightForm"},
    {.spellId = SPELL_SWIFT_FLIGHT, .formId = 27, .name = "Swift Flight Form", .icon = "Interface\\Icons\\Ability_Druid_FlightForm"},
};

const ShapeshiftForm kWarrior[] = {
    {.spellId = SPELL_BATTLE_STANCE,    .formId = 17, .name = "Battle Stance",    .icon = "Interface\\Icons\\Ability_Warrior_OffensiveStance"},
    {.spellId = SPELL_DEFENSIVE_STANCE, .formId = 18, .name = "Defensive Stance", .icon = "Interface\\Icons\\Ability_Warrior_DefensiveStance"},
    {.spellId = SPELL_BERSERKER_STANCE, .formId = 19, .name = "Berserker Stance", .icon = "Interface\\Icons\\Ability_Racial_Avatar"},
};

const ShapeshiftForm kDeathKnight[] = {
    {.spellId = SPELL_BLOOD_PRESENCE,  .formId = 32, .name = "Blood Presence",  .icon = "Interface\\Icons\\Spell_Deathknight_BloodPresence"},
    {.spellId = SPELL_FROST_PRESENCE,  .formId = 33, .name = "Frost Presence",  .icon = "Interface\\Icons\\Spell_Deathknight_FrostPresence"},
    {.spellId = SPELL_UNHOLY_PRESENCE, .formId = 34, .name = "Unholy Presence", .icon = "Interface\\Icons\\Spell_Deathknight_UnholyPresence"},
};

const ShapeshiftForm kRogue[] = {
    {.spellId = SPELL_STEALTH, .formId = 30, .name = "Stealth", .icon = "Interface\\Icons\\Ability_Stealth"},
};

const ShapeshiftForm kPriest[] = {
    {.spellId = SPELL_SHADOWFORM, .formId = 28, .name = "Shadowform", .icon = "Interface\\Icons\\Spell_Shadow_Shadowform"},
};

}  // namespace

std::vector<ShapeshiftForm> allShapeshiftForms(uint8_t classId) {
    switch (classId) {
        case 1:  return {std::begin(kWarrior), std::end(kWarrior)};
        case 4:  return {std::begin(kRogue), std::end(kRogue)};
        case 5:  return {std::begin(kPriest), std::end(kPriest)};
        case 6:  return {std::begin(kDeathKnight), std::end(kDeathKnight)};
        case 11: return {std::begin(kDruid), std::end(kDruid)};
        default: return {};
    }
}

bool isCancelableShapeshiftSpell(uint32_t spellId) {
    switch (spellId) {
        // Druid forms (including Dire Bear)
        case SPELL_BEAR_FORM:
        case SPELL_DIRE_BEAR_FORM:
        case SPELL_AQUATIC_FORM:
        case SPELL_CAT_FORM:
        case SPELL_TRAVEL_FORM:
        case SPELL_MOONKIN_FORM:
        case SPELL_TREE_OF_LIFE:
        case SPELL_FLIGHT_FORM:
        case SPELL_SWIFT_FLIGHT:
        // Shaman Ghost Wolf
        case 2645u:
        // Priest Shadowform
        case SPELL_SHADOWFORM:
        // Rogue Stealth (ranks 1-4)
        case SPELL_STEALTH:
        case 1785u:
        case 1786u:
        case 1787u:
        // Warlock Metamorphosis
        case 47241u:
            return true;
        default:
            return false;
    }
}

}  // namespace wowee::game
