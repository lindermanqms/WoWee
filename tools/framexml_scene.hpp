#pragma once

// Game state for framexml_run, so a picture can show an interface in use.
//
//   --learn:ID,ID              spells in the player's book
//   --form:ID                  shapeshift form; 17 is Battle Stance
//   --aura:ID,ID               auras on the player
//   --cooldown:ID=SECONDS,...  spells recharging
//   --health:N                 the player's health, of 1000
//   --power:N                  the player's rage, of 100
//   --target:NAME,LEVEL,HEALTH a hostile target, health out of 1000
//   --group:N                  N companions; more than four makes a raid
//   --combat                   the player is in combat

#include "addons/addon_manager.hpp"
#include "game/combat_handler.hpp"
#include "game/entity.hpp"
#include "game/game_handler.hpp"
#include "game/spell_handler.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace scene {

constexpr uint64_t kPlayer = 1, kTarget = 0xF130000000000100ull, kFirstMember = 0x100;

inline std::vector<std::string> split(const std::string& text) {
    std::vector<std::string> parts;
    std::stringstream in(text);
    for (std::string part; std::getline(in, part, ',');) parts.push_back(part);
    return parts;
}
inline uint32_t number(const std::string& text) {
    return static_cast<uint32_t>(std::strtoul(text.c_str(), nullptr, 10));
}

/// True when `arg` was one of the options above.
inline bool apply(const char* arg, wowee::game::GameHandler& gh, wowee::addons::AddonManager& mgr) {
    using namespace wowee::game;
    const std::string text = arg;
    const auto colon = text.find(':');
    const std::string name = text.substr(0, colon);
    const std::string value = colon == std::string::npos ? "" : text.substr(colon + 1);
    auto* spells = gh.getSpellHandler();
    auto player = std::static_pointer_cast<Unit>(gh.getEntityManager().getEntity(kPlayer));
    if (!spells || !player) return false;

    if (name == "--learn") {
        for (const auto& id : split(value)) spells->addKnownSpell(number(id));
        mgr.fireEvent("SPELLS_CHANGED", {});
    } else if (name == "--form") {
        gh.shapeshiftFormIdRef() = static_cast<uint8_t>(number(value));
        mgr.fireEvent("UPDATE_SHAPESHIFT_FORM", {});
        mgr.fireEvent("UPDATE_BONUS_ACTIONBAR", {});
    } else if (name == "--aura") {
        for (const auto& id : split(value)) {
            AuraSlot aura;
            aura.spellId = number(id);
            aura.casterGuid = kPlayer;
            spells->getPlayerAurasMut().push_back(aura);
        }
        mgr.fireEvent("UNIT_AURA", {"player"});
    } else if (name == "--cooldown") {
        for (const auto& entry : split(value)) {
            const auto equals = entry.find('=');
            if (equals == std::string::npos) continue;
            const uint32_t id = number(entry);
            const float seconds = std::strtof(entry.c_str() + equals + 1, nullptr);
            for (auto& slot : gh.getActionBar()) {
                if (slot.id == id) slot.cooldownTotal = slot.cooldownRemaining = seconds;
            }
        }
        mgr.fireEvent("ACTIONBAR_UPDATE_COOLDOWN", {});
        mgr.fireEvent("SPELL_UPDATE_COOLDOWN", {});
    } else if (name == "--health") {
        player->setHealth(number(value));
        mgr.fireEvent("UNIT_HEALTH", {"player"});
    } else if (name == "--power") {
        player->setPowerType(1);  // rage, which the wire carries in tenths
        player->setMaxPower(1000);
        player->setPower(number(value) * 10);
        mgr.fireEvent("UNIT_DISPLAYPOWER", {"player"});
        mgr.fireEvent("UNIT_MAXRAGE", {"player"});
        mgr.fireEvent("UNIT_RAGE", {"player"});
    } else if (name == "--target") {
        const auto parts = split(value);
        auto unit = std::make_shared<Unit>(kTarget);
        unit->setType(ObjectType::UNIT);
        unit->setName(parts.empty() ? "Target" : parts[0]);
        unit->setLevel(parts.size() > 1 ? number(parts[1]) : 80);
        unit->setMaxHealth(1000);
        unit->setHealth(parts.size() > 2 ? number(parts[2]) : 1000);
        unit->setHostile(true);
        gh.getEntityManager().addEntity(kTarget, unit);
        gh.setTargetGuidRaw(kTarget);
        mgr.fireEvent("PLAYER_TARGET_CHANGED", {});
    } else if (name == "--group") {
        static const char* const kNames[] = {"Brunna", "Tadeu", "Isolda", "Caio", "Mirela",
                                             "Otto", "Lívia", "Ravi", "Nina"};
        static const Class kClasses[] = {Class::PRIEST, Class::HUNTER, Class::MAGE,
                                         Class::PALADIN, Class::DRUID, Class::ROGUE,
                                         Class::SHAMAN, Class::WARLOCK, Class::DEATH_KNIGHT};
        const uint32_t count = std::min<uint32_t>(number(value), 9);
        // The handler owns this and only hands out a view; the harness fills it
        // where a packet would.
        auto& party = const_cast<GroupListData&>(gh.getPartyData());
        party = {};
        party.groupType = count > 4 ? 1 : 0;
        party.leaderGuid = kPlayer;
        for (uint32_t i = 0; i < count; ++i) {
            GroupMember member;
            member.name = kNames[i];
            member.guid = kFirstMember + i;
            member.isOnline = member.onlineStatus = 1;
            member.subGroup = static_cast<uint8_t>((i + 1) / 5);
            member.maxHealth = 1000;
            member.curHealth = 1000 - i * 90;
            member.maxPower = 1000;
            member.curPower = static_cast<uint16_t>(900 - i * 70);
            member.level = 80;
            member.hasPartyStats = true;
            auto unit = std::make_shared<Player>(member.guid);
            unit->setName(member.name);
            unit->setLevel(80);
            unit->setMaxHealth(member.maxHealth);
            unit->setHealth(member.curHealth);
            unit->setMaxPower(member.maxPower);
            unit->setPower(member.curPower);
            unit->setField(fieldIndex(UF::UNIT_FIELD_BYTES_0),
                           static_cast<uint32_t>(Race::HUMAN) |
                               (static_cast<uint32_t>(kClasses[i]) << 8));
            gh.getEntityManager().addEntity(member.guid, unit);
            party.members.push_back(member);
        }
        party.memberCount = count;
        mgr.fireEvent("PARTY_MEMBERS_CHANGED", {});
        mgr.fireEvent("RAID_ROSTER_UPDATE", {});
    } else if (name == "--combat") {
        gh.getCombatHandler()->startAutoAttack(kTarget);
        mgr.fireEvent("PLAYER_REGEN_DISABLED", {});
    } else {
        return false;
    }
    return true;
}

} // namespace scene
