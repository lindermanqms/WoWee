#pragma once

namespace wowee::addons {

/// The 3.3.5a widget methods and globals that addons use and FrameXML does not,
/// so nothing had asked for them. Run once the metatables and font objects exist.
///
/// Most are the reading half of a setter that was already there. Where the
/// client has nothing behind a name the value is kept and handed back, which is
/// what a caller that saves and restores it needs. Approximations say so.
inline constexpr const char* kWidgetGapsLua = R"lua(
local mt = __WoweeFrameMT
local frame = CreateFrame('Frame')
local texture = getmetatable(frame:CreateTexture()).__index
local fontString = getmetatable(frame:CreateFontString()).__index
local groupObject = frame:CreateAnimationGroup()
local group = getmetatable(groupObject).__index
local anim = getmetatable(groupObject:CreateAnimation('Alpha')).__index
local font = __WoweeFontMT.__index

local function add(class, name, fn)
    if rawget(class, name) == nil then class[name] = fn end
end

-- Give a setter its getter: what was set comes back, or the default.
local function remember(class, set, get, ...)
    if rawget(class, get) ~= nil then return end
    local default, n, key = {...}, select('#', ...), '__' .. get
    local original = rawget(class, set)
    class[set] = function(self, ...)
        rawset(self, key, {n = select('#', ...), ...})
        if original then return original(self, ...) end
    end
    class[get] = function(self)
        local v = rawget(self, key)
        if v then return unpack(v, 1, v.n) end
        return unpack(default, 1, n)
    end
end

-- Frames
add(mt, 'GetEffectiveAlpha', function(self)
    local alpha = 1
    while self do
        alpha = alpha * (self:GetAlpha() or 1)
        self = self:GetParent()
    end
    return alpha
end)
remember(mt, 'EnableMouseWheel', 'IsMouseWheelEnabled', nil)
remember(mt, 'SetClampRectInsets', 'GetClampRectInsets', 0, 0, 0, 0)
remember(mt, 'SetMinResize', 'GetMinResize', 0, 0)
remember(mt, 'SetMaxResize', 'GetMaxResize', 0, 0)
remember(mt, 'SetDepth', 'GetDepth', 0)
remember(mt, 'IgnoreDepth', 'IsIgnoringDepth', nil)
add(mt, 'GetTitleRegion', function() return nil end)
add(mt, 'CanChangeAttribute', function() return true end)
add(mt, 'EnableDrawLayer', function(self, layer) self:__SetDrawLayerEnabled(layer, true) end)
add(mt, 'DisableDrawLayer', function(self, layer) self:__SetDrawLayerEnabled(layer, false) end)

-- Buttons, bars and sliders
remember(mt, 'SetNormalFontObject', 'GetNormalFontObject', nil)
remember(mt, 'SetHighlightFontObject', 'GetHighlightFontObject', nil)
remember(mt, 'SetDisabledFontObject', 'GetDisabledFontObject', nil)
remember(mt, 'SetStatusBarColor', 'GetStatusBarColor', 1, 1, 1, 1)
remember(mt, 'SetOrientation', 'GetOrientation', 'HORIZONTAL')
remember(mt, 'SetRotatesTexture', 'GetRotatesTexture', nil)
-- The thumb is drawn from its path, so a slider given only a path answers with
-- a region that takes the calls made on it and does not move the picture.
do
    local set = mt.SetThumbTexture
    mt.SetThumbTexture = function(self, thumb, ...)
        if type(thumb) == 'table' then rawset(self, '__thumb', thumb) end
        return set(self, thumb, ...)
    end
    add(mt, 'GetThumbTexture', function(self)
        if not rawget(self, '__thumb') then
            rawset(self, '__thumb', self:CreateTexture(nil, 'ARTWORK'))
        end
        return rawget(self, '__thumb')
    end)
end
remember(mt, 'SetReverse', 'GetReverse', nil)
remember(mt, 'SetDrawEdge', 'GetDrawEdge', nil)

-- Edit boxes and message frames
remember(mt, 'SetShadowColor', 'GetShadowColor', 0, 0, 0, 0)
remember(mt, 'SetShadowOffset', 'GetShadowOffset', 0, 0)
remember(mt, 'SetJustifyH', 'GetJustifyH', 'LEFT')
remember(mt, 'SetJustifyV', 'GetJustifyV', 'MIDDLE')
remember(mt, 'SetAutoFocus', 'IsAutoFocus', 1)
remember(mt, 'SetMultiLine', 'IsMultiLine', nil)
remember(mt, 'SetNumeric', 'IsNumeric', nil)
remember(mt, 'SetPassword', 'IsPassword', nil)
remember(mt, 'SetAltArrowKeyMode', 'GetAltArrowKeyMode', nil)
remember(mt, 'SetBlinkSpeed', 'GetBlinkSpeed', 0.5)
remember(mt, 'SetIndentedWordWrap', 'GetIndentedWordWrap', nil)
remember(mt, 'SetMaxLines', 'GetMaxLines', 128)
remember(mt, 'SetFading', 'GetFading', 1)
remember(mt, 'SetFadeDuration', 'GetFadeDuration', 3)
remember(mt, 'SetInsertMode', 'GetInsertMode', 'BOTTOM')
remember(mt, 'SetHyperlinksEnabled', 'GetHyperlinksEnabled', 1)
remember(mt, 'SetHyperlinkFormat', 'GetHyperlinkFormat', '|H%s|h%s|h')
add(mt, 'ScrollToTop', function(self)
    for _ = 1, self:GetNumMessages() or 0 do self:ScrollUp() end
end)
add(mt, 'AtTop', function(self) return (self:GetNumMessages() or 0) == 0 end)
add(mt, 'GetNumLinesDisplayed', function(self) return self:GetNumMessages() or 0 end)
add(mt, 'GetCurrentScroll', function() return 0 end)
add(mt, 'GetCurrentLine', function(self) return self:GetNumMessages() or 0 end)

-- Models and colour pickers
remember(mt, 'SetModel', 'GetModel', nil)
remember(mt, 'SetModelScale', 'GetModelScale', 1)
remember(mt, 'SetPosition', 'GetPosition', 0, 0, 0)
remember(mt, 'SetLight', 'GetLight', 0)
for _, name in ipairs({'AdvanceTime', 'ClearFog', 'SetFogColor', 'SetFogNear', 'SetFogFar'}) do
    add(mt, name, function() end)
end
add(mt, 'GetColorHSV', function(self)
    local r, g, b = self:GetColorRGB()
    local high, low = math.max(r, g, b), math.min(r, g, b)
    local d, h = high - low, 0
    if d > 0 then
        if high == r then h = ((g - b) / d) % 6
        elseif high == g then h = (b - r) / d + 2
        else h = (r - g) / d + 4 end
    end
    return h * 60, high > 0 and d / high or 0, high
end)
add(mt, 'SetColorHSV', function(self, h, s, v)
    local function channel(n)
        local k = (n + h / 60) % 6
        return v - v * s * math.max(0, math.min(k, 4 - k, 1))
    end
    self:SetColorRGB(channel(5), channel(3), channel(1))
end)

-- The minimap's own art. This client draws the map itself, round.
remember(mt, 'SetMaskTexture', '__GetMaskTexture', nil)
add(mt, 'GetPingPosition', function() return 0, 0 end)
for _, name in ipairs({'SetArrowModel', 'SetPlayerModel', 'SetIconTexture', 'SetBlipTexture',
                       'SetClassBlipTexture', 'SetPOIArrowTexture', 'SetStaticPOIArrowTexture',
                       'SetCorpsePOIArrowTexture'}) do
    add(mt, name, function() end)
end

-- Regions
local function isMouseOver(self, top, bottom, left, right)
    local l, b, w, h = self:GetLeft(), self:GetBottom(), self:GetWidth(), self:GetHeight()
    local parent = self:GetParent()
    if not l or not parent or not self:IsVisible() then return nil end
    local scale = parent:GetEffectiveScale()
    local x, y = GetCursorPosition()
    x, y = x / scale, y / scale
    if x >= l + (left or 0) and x <= l + w + (right or 0) and
       y >= b + (bottom or 0) and y <= b + h + (top or 0) then
        return 1
    end
end
add(texture, 'IsMouseOver', isMouseOver)
add(fontString, 'IsMouseOver', isMouseOver)
remember(texture, 'SetNonBlocking', 'GetNonBlocking', nil)
-- One colour a texture here, so a gradient is drawn as the middle of it.
add(texture, 'SetGradient', function(self, _, r1, g1, b1, r2, g2, b2)
    self:SetVertexColor((r1 + r2) / 2, (g1 + g2) / 2, (b1 + b2) / 2)
end)
add(texture, 'SetGradientAlpha', function(self, _, r1, g1, b1, a1, r2, g2, b2, a2)
    self:SetVertexColor((r1 + r2) / 2, (g1 + g2) / 2, (b1 + b2) / 2, (a1 + a2) / 2)
end)
-- Counter-clockwise about the middle, by sampling each corner from the picture
-- turned the other way.
texture.SetRotation = function(self, angle)
    local c, s = math.cos(angle or 0) / 2, math.sin(angle or 0) / 2
    local function corner(x, y) return 0.5 + x * c - y * s, 0.5 + x * s + y * c end
    local ax, ay = corner(-1, -1)
    local bx, by = corner(-1, 1)
    local cx, cy = corner(1, -1)
    self:SetTexCoord(ax, ay, bx, by, cx, cy, corner(1, 1))
end
add(texture, 'IsDesaturated', function(self) return rawget(self, '__desaturated') end)
add(fontString, 'GetShadowColor', function() return 0, 0, 0, 1 end)
add(fontString, 'GetShadowOffset', function() return 0, 0 end)
add(fontString, 'CanNonSpaceWrap', function() return 1 end)
add(fontString, 'SetMultilineIndent', function() end)

-- Tiling is not drawn: a bar's picture is stretched along it either way.
remember(texture, 'SetHorizTile', 'GetHorizTile', nil)
remember(texture, 'SetVertTile', 'GetVertTile', nil)

-- An edit box's first five regions are the client's own: its text, three pieces
-- of selection and the cursor. Addons count past them to reach the art.
do
    local regions = mt.GetRegions
    mt.GetRegions = function(self)
        local kind = self:GetObjectType()
        -- A label replaced by the button's <ButtonText> is no longer a region.
        if kind == 'Button' or kind == 'CheckButton' then
            local label, kept = rawget(self, '__fontString'), {}
            for _, region in ipairs({regions(self)}) do
                if region == label or region:GetObjectType() ~= 'FontString' or
                   region:GetName() or (region:GetText() or '') ~= '' then
                    kept[#kept + 1] = region
                end
            end
            return unpack(kept)
        end
        if kind ~= 'EditBox' then return regions(self) end
        local own = rawget(self, '__ownRegions')
        if not own then
            own = {self:CreateFontString()}
            for i = 2, 5 do own[i] = self:CreateTexture() end
            for i = 1, 5 do own[i]:Hide() own[own[i]] = true end
            rawset(self, '__ownRegions', own)
        end
        local all = {unpack(own, 1, 5)}
        for _, region in ipairs({regions(self)}) do
            if not own[region] then all[#all + 1] = region end
        end
        return unpack(all)
    end
end

-- Animations
for class, kind in pairs({[group] = 'AnimationGroup', [anim] = 'Animation'}) do
    add(class, 'IsPaused', function(self) return self.paused end)
    add(class, 'GetName', function(self) return self.name end)
    add(class, 'GetObjectType', function(self) return self.kind or kind end)
    add(class, 'IsObjectType', function(self, t) return t == kind or t == self.kind end)
    add(class, 'HasScript', function(_, s)
        return s == 'OnPlay' or s == 'OnPause' or s == 'OnStop' or s == 'OnFinished' or
               s == 'OnUpdate' or s == 'OnLoad' or (kind == 'AnimationGroup' and s == 'OnLoop')
    end)
    add(class, 'HookScript', function(self, s, fn)
        local before = self:GetScript(s)
        self:SetScript(s, before and function(...) before(...) fn(...) end or fn)
    end)
end
add(group, 'GetProgress', function() return 0 end)
add(group, 'GetLoopState', function(self) return self.IsPlaying and self:IsPlaying() and 'FORWARD' or 'NONE' end)
add(group, 'GetMaxOrder', function() return 1 end)
remember(group, 'SetInitialOffset', 'GetInitialOffset', 0, 0)
add(anim, 'IsDone', function(self) return not self:IsPlaying() end)
add(anim, 'IsStopped', function(self) return not self:IsPlaying() end)
add(anim, 'GetEndDelay', function(self) return self.endDelay or 0 end)
add(anim, 'GetDegrees', function(self) return self.degrees or 0 end)
add(anim, 'GetRadians', function(self) return math.rad(self.degrees or 0) end)
add(anim, 'SetRadians', function(self, r) self:SetDegrees(math.deg(r)) end)
add(anim, 'GetScale', function(self) return self.scaleX or 1, self.scaleY or 1 end)
remember(anim, 'SetMaxFramerate', 'GetMaxFramerate', 0)

-- Font objects
add(font, 'SetShadowColor', function(self, r, g, b, a) self.shadow = {r, g, b, a or 1} end)
add(font, 'SetShadowOffset', function(self, x, y) self.shadowX, self.shadowY = x, y end)
add(font, 'SetSpacing', function(self, s) self.spacing = s end)
add(font, 'SetJustifyH', function(self, j) self.justifyH = j end)
add(font, 'SetJustifyV', function(self, j) self.justifyV = j end)
add(font, 'SetAlpha', function(self, a) self.a = a end)
add(font, 'GetAlpha', function(self) return self.a or 1 end)
add(font, 'GetName', function(self) return self.name end)
add(font, 'IsObjectType', function(_, t) return t == 'Font' end)
add(font, 'CopyFontObject', function(self, other)
    if type(other) == 'string' then other = _G[other] end
    for k, v in pairs(other or {}) do if k ~= 'name' then self[k] = v end end
end)
add(font, 'SetFontObject', font.CopyFontObject)
function CreateFont(name)
    local object = setmetatable({name = name, height = 12, r = 1, g = 1, b = 1, a = 1}, __WoweeFontMT)
    if name then _G[name] = object end
    return object
end

-- RestrictedFrames stands a second table in for a frame, {[0] = frame[0],
-- [1] = frame}, and calls methods on it. The client finds the frame through [0];
-- here a frame's state is in its table, so the stand-in reads and writes that.
do
    local real = setmetatable
    function setmetatable(t, meta)
        if type(t) == 'table' and rawget(t, 0) ~= nil then
            local original = rawget(t, 1)
            if type(original) == 'table' and rawget(original, 0) == rawget(t, 0) then
                return real(t, {__index = original, __newindex = original})
            end
        end
        return real(t, meta)
    end
end

-- Globals
local function global(name, fn)
    if rawget(_G, name) == nil then _G[name] = fn end
end
global('GetItemIcon', function(item) return (select(10, GetItemInfo(item))) end)
global('GetInventoryItemQuality', function(unit, slot)
    local link = GetInventoryItemLink(unit, slot)
    return link and (select(3, GetItemInfo(link)))
end)
global('GetVehicleUIIndicator', function() return 0, 0 end)
global('GetVehicleUIIndicatorSeat', function() end)
global('GetAddOnCPUUsage', function() return 0 end)
global('GetFunctionCPUUsage', function() return 0, 0 end)
global('debugprofilestop', function() return GetTime() * 1000 end)
global('debuglocals', function() return '' end)
global('PlayMusic', function() end)
)lua";

} // namespace wowee::addons
