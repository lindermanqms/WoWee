#pragma once

namespace wowee::addons {

/// SecureCmdOptionParse, the conditional parser behind secure slash commands
/// and every state driver. It is written in Lua over the public API, so a
/// condition sees exactly the state an addon would read for itself.
///
/// Returns the text of the first alternative that holds and its target= unit,
/// or nil when none does. An unknown condition never holds: answering yes would
/// send "[bonusbar:5] 11; 1" to page 11 for good.
inline constexpr const char* kSecureCmdOptionsLua = R"lua(
do
    local function truthy(v) return v ~= nil and v ~= false and v ~= 0 end
    local function trim(s) return (s:gsub("^%s+", ""):gsub("%s+$", "")) end

    -- Holds when any of the "/"-separated values does; without values, asks bare().
    local function any(values, test, bare)
        if not values then return truthy(bare()) end
        for value in values:gmatch("[^/]+") do
            if truthy(test(trim(value))) then return true end
        end
        return false
    end
    local function number(read)
        return function(values)
            return any(values, function(v) return tonumber(v) == read() end,
                       function() return read() > 0 end)
        end
    end
    local function flag(read)
        return function(_, unit) return truthy(read(unit)) end
    end
    local function same(a, b) return a and a:lower() == b:lower() end

    local modifiers = {
        shift = function() return IsShiftKeyDown() end,
        ctrl = function() return IsControlKeyDown() end,
        alt = function() return IsAltKeyDown() end,
    }

    local conditions = {
        modifier = function(values)
            return any(values, function(v)
                local held = modifiers[v:lower()]
                if held then return held() end
                return IsModifiedClick(v:upper())
            end, function()
                return truthy(IsShiftKeyDown()) or truthy(IsControlKeyDown()) or truthy(IsAltKeyDown())
            end)
        end,
        actionbar = number(function() return GetActionBarPage() or 1 end),
        bonusbar = number(function() return GetBonusBarOffset() or 0 end),
        stance = number(function() return GetShapeshiftForm() or 0 end),
        spec = number(function() return GetActiveTalentGroup() or 1 end),
        button = function(values)
            return any(values, function(v)
                local clicked = GetMouseButtonClicked()
                return same(clicked, v) or
                    same(clicked, ({"LeftButton", "RightButton", "MiddleButton"})[tonumber(v)] or "Button" .. v)
            end, function() return false end)
        end,
        group = function(values)
            local raid, party = GetNumRaidMembers() > 0, GetNumPartyMembers() > 0
            return any(values, function(v)
                if v == "raid" then return raid end
                return v == "party" and (party or raid)
            end, function() return party or raid end)
        end,
        pet = function(values)
            return any(values, function(v)
                return same(UnitName("pet"), v) or same(UnitCreatureFamily("pet"), v)
            end, function() return UnitExists("pet") end)
        end,
        channeling = function(values)
            local spell = UnitChannelInfo("player")
            return any(values, function(v) return same(spell, v) end, function() return spell end)
        end,
        combat = flag(function() return UnitAffectingCombat("player") end),
        stealth = flag(function() return IsStealthed() end),
        mounted = flag(function() return IsMounted() end),
        swimming = flag(function() return IsSwimming() end),
        flying = flag(function() return IsFlying() end),
        flyable = flag(function() return IsFlyableArea() end),
        indoors = flag(function() return IsIndoors() end),
        outdoors = flag(function() return IsOutdoors() end),
        exists = flag(function(unit) return UnitExists(unit) end),
        dead = flag(function(unit) return UnitIsDeadOrGhost(unit) end),
        help = flag(function(unit) return UnitCanAssist("player", unit) end),
        harm = flag(function(unit) return UnitCanAttack("player", unit) end),
        party = flag(function(unit) return UnitInParty(unit) end),
        raid = flag(function(unit) return UnitInRaid(unit) end),
        vehicleui = flag(function() return UnitHasVehicleUI("player") end),
        unithasvehicleui = flag(function(unit) return UnitHasVehicleUI(unit) end),
    }
    conditions.mod = conditions.modifier
    conditions.bar = conditions.actionbar
    conditions.form = conditions.stance
    conditions.btn = conditions.button

    local function holds(condition, unit)
        local name, values = condition:match("^([^:]+):?(.*)$")
        if not name then return true end
        name = trim(name):lower()
        if values == "" then values = nil end
        if conditions[name] then return conditions[name](values, unit) end
        local negated = name:match("^no(.+)$")
        if negated and conditions[negated] then return not conditions[negated](values, unit) end
        return false
    end

    -- The unit applies to the whole block, wherever in it target= was written.
    local function blockHolds(block)
        local target
        for part in block:gmatch("[^,]+") do
            target = target or trim(part):match("^target=(.+)$") or trim(part):match("^@(.+)$")
        end
        for part in block:gmatch("[^,]+") do
            part = trim(part)
            if part ~= "" and not part:find("^target=") and not part:find("^@")
                and not holds(part, target or "target") then
                return false
            end
        end
        return true, target
    end

    function SecureCmdOptionParse(options)
        if not options then return nil end
        for alternative in (options .. ";"):gmatch("([^;]*);") do
            local rest = trim(alternative)
            local conditional, matched, target = false, false, nil
            while true do
                local block, after = rest:match("^%[([^%]]*)%]%s*(.*)$")
                if not block then break end
                conditional, rest = true, after
                if not matched then matched, target = blockHolds(block) end
            end
            if matched or not conditional then return rest, target end
        end
        return nil
    end
end
)lua";

} // namespace wowee::addons
