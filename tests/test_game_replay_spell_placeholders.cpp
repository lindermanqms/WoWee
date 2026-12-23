// Regression tests ensuring spell, cast, aura, and pet action APIs never
// fabricate "Unknown" or INV_Misc_QuestionMark placeholders when a spell id is
// 0 or missing from Spell.dbc.
#include <catch_amalgamated.hpp>

#include "addons/lua_engine.hpp"
#include "game/pet_action.hpp"
#include "game_replay.hpp"

#include <string>

using replay::Session;

namespace {

using wowee::addons::LuaEngine;
using wowee::game::GameHandler;
using wowee::game::Opcode;
using wowee::game::wireOpcode;
using wowee::network::Packet;

constexpr uint32_t kFireball = 133;
constexpr uint32_t kMissingSpell = 999999;

struct LuaReplay {
    Session session;
    LuaEngine lua;

    LuaReplay() : session("wotlk") {
        session.handler().spellNameCacheLoadedRef() = true;
        REQUIRE(lua.initialize());
        lua.setGameHandler(&session.handler());
        // Missing APIs must fail instead of turning a typo into a no-op.
        REQUIRE(lua.executeString("setmetatable(_G, nil)"));
    }

    ~LuaReplay() { lua.releaseInput(); }

    void addSpell(uint32_t id, const char* name, const char* rank = "") {
        GameHandler::SpellNameEntry entry;
        entry.name = name;
        entry.rank = rank;
        session.handler().spellNameCacheRef()[id] = std::move(entry);
    }

    bool truth(const std::string& expr) {
        INFO(expr);
        INFO(lua.lastError());
        return lua.evaluateBoolean(expr);
    }
};

Packet resumeCastBar(uint32_t spellId, uint32_t remainMs, uint32_t totalMs) {
    Packet p(wireOpcode(Opcode::SMSG_RESUME_CAST_BAR));
    p.writePackedGuid(Session::kPlayerGuid);
    p.writePackedGuid(0);
    p.writeUInt32(spellId);
    p.writeUInt32(remainMs);
    p.writeUInt32(totalMs);
    return p;
}

Packet channelStart(uint32_t spellId, uint32_t totalMs) {
    Packet p(wireOpcode(Opcode::MSG_CHANNEL_START));
    p.writePackedGuid(Session::kPlayerGuid);
    p.writeUInt32(spellId);
    p.writeUInt32(totalMs);
    return p;
}

Packet auraUpdateAll(uint32_t firstSpellId, uint32_t secondSpellId) {
    Packet p(wireOpcode(Opcode::SMSG_AURA_UPDATE_ALL));
    p.writePackedGuid(Session::kPlayerGuid);
    // Slot 0: helpful buff (no 0x80 negative flag), caster is player (0x08).
    p.writeUInt8(0);
    p.writeUInt32(firstSpellId);
    p.writeUInt8(0x08);  // NOT_CASTER -> casterGuid = owner
    p.writeUInt8(1);     // level
    p.writeUInt8(0);     // charges
    // Slot 1: second helpful buff.
    p.writeUInt8(1);
    p.writeUInt32(secondSpellId);
    p.writeUInt8(0x08);
    p.writeUInt8(1);
    p.writeUInt8(0);
    return p;
}

}  // namespace

TEST_CASE("UnitCastingInfo and UnitChannelInfo return nil instead of Unknown",
          "[replay][spell-placeholders]") {
    LuaReplay fx;
    fx.addSpell(kFireball, "Fireball", "Rank 1");

    // A zero spell id must not install a cast or channel state at all.
    fx.session.receive(resumeCastBar(0, 3500, 3500));
    CHECK_FALSE(fx.session.handler().isCasting());
    CHECK(fx.truth("UnitCastingInfo('player') == nil"));

    fx.session.receive(channelStart(0, 3500));
    CHECK_FALSE(fx.session.handler().isCasting());
    CHECK(fx.truth("UnitChannelInfo('player') == nil"));

    // A cast whose spell id is missing from Spell.dbc returns nil rather than "Unknown".
    fx.session.receive(resumeCastBar(kMissingSpell, 3500, 3500));
    CHECK(fx.truth("UnitCastingInfo('player') == nil"));

    // A known spell returns its DBC name/rank and nil (not question mark) when no icon is resolved.
    fx.session.receive(resumeCastBar(kFireball, 1500, 2000));
    CHECK(fx.truth(
        "(function() local n, sub, txt, tex = UnitCastingInfo('player'); "
        "return n == 'Fireball' and sub == 'Rank 1' and txt == 'Fireball' and tex == nil end)()"));

    // Same for channels missing from Spell.dbc vs present.
    fx.session.receive(channelStart(kMissingSpell, 3500));
    CHECK(fx.truth("UnitChannelInfo('player') == nil"));

    fx.session.receive(channelStart(kFireball, 3000));
    CHECK(fx.truth(
        "(function() local n, sub, txt, tex = UnitChannelInfo('player'); "
        "return n == 'Fireball' and sub == 'Rank 1' and txt == 'Fireball' and tex == nil end)()"));
}

TEST_CASE("UnitBuff skips auras missing from Spell.dbc without returning Unknown",
          "[replay][spell-placeholders]") {
    LuaReplay fx;
    fx.addSpell(kFireball, "Fireball");

    fx.session.receive(auraUpdateAll(kMissingSpell, kFireball));

    // Index 1 must jump straight to Fireball instead of returning "Unknown" or
    // returning nil and truncating later buffs.
    CHECK(fx.truth(
        "(function() local n, _, icon = UnitBuff('player', 1); "
        "return n == 'Fireball' and icon == nil end)()"));
    CHECK(fx.truth("UnitBuff('player', 2) == nil"));
}

TEST_CASE("GetPetActionInfo returns nil instead of Unknown or question mark",
          "[replay][spell-placeholders]") {
    using wowee::game::pet::ActionType;
    using wowee::game::pet::packPetAction;

    LuaReplay fx;
    fx.addSpell(kFireball, "Fireball");

    fx.session.handler().petActionSlotsRef()[0] = packPetAction(ActionType::Disabled, kMissingSpell);
    fx.session.handler().petActionSlotsRef()[1] = packPetAction(ActionType::Disabled, kFireball);

    CHECK(fx.truth("GetPetActionInfo(1) == nil"));
    CHECK(fx.truth(
        "(function() local n, _, tex = GetPetActionInfo(2); "
        "return n == 'Fireball' and tex == nil end)()"));
}

TEST_CASE("resetDbcCaches advances dbcCacheEpoch",
          "[replay][spell-placeholders]") {
    Session s("wotlk");
    const uint64_t before = s.handler().dbcCacheEpoch();
    s.handler().resetDbcCaches();
    CHECK(s.handler().dbcCacheEpoch() > before);
}
