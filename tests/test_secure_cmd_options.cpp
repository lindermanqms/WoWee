// The conditional parser behind state drivers and secure slash commands, run
// against a player whose state is a plain Lua table.

#include <catch_amalgamated.hpp>

#include "addons/secure_cmd_options.hpp"

#include <string>

extern "C" {
#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>
}

namespace {

constexpr const char* kPlayer = R"lua(
S = { page = 1, bonus = 0, form = 0, units = { target = true } }
function IsShiftKeyDown() return S.shift end
function IsControlKeyDown() return S.ctrl end
function IsAltKeyDown() return S.alt end
function IsModifiedClick(name) return name == "SELFCAST" and S.alt end
function GetActionBarPage() return S.page end
function GetBonusBarOffset() return S.bonus end
function GetShapeshiftForm() return S.form end
function UnitAffectingCombat() return S.combat end
function UnitExists(unit) return S.units[unit] end
function UnitCanAttack(_, unit) return S.hostile == unit end
function UnitCanAssist(_, unit) return S.friend == unit end
function GetNumRaidMembers() return 0 end
function GetNumPartyMembers() return S.party or 0 end
)lua";

struct Lua {
    lua_State* L = luaL_newstate();
    Lua() {
        // The client links no package library, so luaL_openlibs would not link.
        for (const lua_CFunction open : {luaopen_base, luaopen_string, luaopen_table, luaopen_math}) {
            lua_pushcfunction(L, open);
            lua_call(L, 0, 0);
        }
        run(kPlayer);
        run(wowee::addons::kSecureCmdOptionsLua);
    }
    ~Lua() { lua_close(L); }
    void run(const char* code) {
        const int rc = luaL_dostring(L, code);
        INFO((rc ? lua_tostring(L, -1) : ""));
        REQUIRE(rc == 0);
    }
    // "<action>|<target>", with nil spelled out.
    std::string parse(const std::string& state, const std::string& options) {
        run(state.c_str());
        lua_pushstring(L, options.c_str());
        lua_setglobal(L, "options");
        run("local a, t = SecureCmdOptionParse(options); result = tostring(a) .. '|' .. tostring(t)");
        lua_getglobal(L, "result");
        std::string out = lua_tostring(L, -1);
        lua_pop(L, 1);
        return out;
    }
};

} // namespace

TEST_CASE("Modifier layers page an action bar", "[secure_cmd_options]") {
    Lua lua;
    const std::string bar =
        "[bonusbar:5] 11; [mod:ctrl,mod:shift] 4; [mod:ctrl] 3; [mod:shift] 2; "
        "[bonusbar:1] 7; [bonusbar:2] 8; [bonusbar:3] 9; 1";
    CHECK(lua.parse("", bar) == "1|nil");
    CHECK(lua.parse("S.bonus = 2", bar) == "8|nil");
    CHECK(lua.parse("S.shift = true", bar) == "2|nil");
    CHECK(lua.parse("S.ctrl = true", bar) == "4|nil");
    CHECK(lua.parse("S.shift = false", bar) == "3|nil");
    CHECK(lua.parse("S.bonus = 5", bar) == "11|nil");
}

TEST_CASE("Blocks, values, negation and targets", "[secure_cmd_options]") {
    Lua lua;
    CHECK(lua.parse("", "Attack") == "Attack|nil");
    CHECK(lua.parse("", "") == "|nil");
    CHECK(lua.parse("", "[combat] A") == "nil|nil");
    CHECK(lua.parse("", "[nocombat] A; B") == "A|nil");
    CHECK(lua.parse("", "[combat][nomod] A; B") == "A|nil");
    CHECK(lua.parse("S.form = 3", "[stance:1/3] A; B") == "A|nil");
    CHECK(lua.parse("", "[nostance:1/3] A; B") == "B|nil");
    CHECK(lua.parse("", "[target=focus,exists] A; [@player] B") == "B|player");
    CHECK(lua.parse("S.hostile = 'mouseover'", "[harm,target=mouseover] A; B") == "A|mouseover");
    CHECK(lua.parse("S.alt = true", "[mod:SELFCAST,target=player] A; B") == "A|player");
    CHECK(lua.parse("S.party = 1", "[group:party] show; hide") == "show|nil");
}

TEST_CASE("An unknown condition never holds, negated or not", "[secure_cmd_options]") {
    Lua lua;
    CHECK(lua.parse("", "[frobnicate:5] 11; 1") == "1|nil");
    CHECK(lua.parse("", "[nofrobnicate] 11; 1") == "1|nil");
}
