#include "game/game_handler.hpp"

#include "game/group_defines.hpp"

namespace wowee {
namespace game {

// Every name the interface has for one unit. A companion who is also the
// target answers to both "target" and "party2", and the original client raises
// a unit event once for each: a party frame listens for its own name only.
std::vector<std::string> GameHandler::unitIdsForGuid(uint64_t guid) const {
    std::vector<std::string> ids;
    if (guid == 0) return ids;
    if (guid == playerGuid) ids.emplace_back("player");
    if (guid == targetGuid) ids.emplace_back("target");
    if (guid == focusGuid)  ids.emplace_back("focus");
    if (guid == petGuid_)   ids.emplace_back("pet");

    // Numbered exactly as resolveUnitGuid reads them back.
    const GroupListData& group = getPartyData();
    const bool raid = groupIsRaid(group.groupType);
    int party = 0;
    for (size_t i = 0; i < group.members.size(); ++i) {
        const auto& member = group.members[i];
        const bool inParty = member.guid != playerGuid &&
                             (!raid || member.subGroup == group.subGroup);
        if (inParty) ++party;
        if (member.guid != guid) continue;
        if (inParty && party <= 4) ids.push_back("party" + std::to_string(party));
        if (raid) ids.push_back("raid" + std::to_string(i + 1));
        return ids;
    }
    if (raid && guid == playerGuid) ids.push_back("raid" + std::to_string(group.members.size() + 1));
    return ids;
}

std::string GameHandler::guidToUnitId(uint64_t guid) const {
    auto ids = unitIdsForGuid(guid);
    return ids.empty() ? std::string{} : std::move(ids.front());
}

// This interface has one event per kind of power; UNIT_POWER came later.
const char* GameHandler::powerEventName(uint8_t powerType) {
    static constexpr const char* kNames[7] = {
        "UNIT_MANA", "UNIT_RAGE", "UNIT_FOCUS", "UNIT_ENERGY",
        "UNIT_HAPPINESS", "UNIT_RUNIC_POWER", "UNIT_RUNIC_POWER"
    };
    return powerType < 7 ? kNames[powerType] : "UNIT_POWER";
}

} // namespace game
} // namespace wowee
