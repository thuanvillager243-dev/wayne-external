-- This file is also used by the repository's manual runtime smoke test.
assert(WAYNE.api.major == 1)
assert(debug == nil)

WAYNE.ui.toggle("enabled", "Smoke overlay", true)
WAYNE.ui.slider("x", "X", 30, 0, 400, 1)
WAYNE.ui.select("style", "Style", {"Text", "Circle"}, 0)
WAYNE.ui.input("label", "Label", "Lua smoke")
WAYNE.ui.color("accent", "Accent", {r=120, g=200, b=255, a=255})
WAYNE.ui.keybind("key", "Test key", 0)
WAYNE.ui.separator("test_section", "Runtime test")
WAYNE.ui.button("reset", "Reset counter")

local unused = WAYNE.events.on("unused_test_event", function() end)
assert(WAYNE.events.off("unused_test_event", unused))
assert(WAYNE.config.schema() ~= nil)

local ticks = WAYNE.storage.get("ticks") or 0

WAYNE.events.on("load", function()
    WAYNE.storage.set("loaded", true)
    WAYNE.storage.set("loads", (WAYNE.storage.get("loads") or 0) + 1)
end)

WAYNE.events.on("tick", function()
    ticks = ticks + 1
    if ticks % 60 == 0 then WAYNE.storage.set("ticks", ticks) end
    if WAYNE.ui.consume("reset") then ticks = 0 end
end)

WAYNE.events.on("frame", function(frame)
    assert(frame.sequence ~= nil)
    if not WAYNE.ui.get("enabled") then return end
    local x = WAYNE.ui.get("x")
    if WAYNE.ui.get("style") == 0 then
        local color = WAYNE.ui.get("accent")
        WAYNE.draw.text(x, 120, WAYNE.ui.get("label") .. ": " .. #frame.players,
            color.r, color.g, color.b, color.a)
    else
        WAYNE.draw.circle(x, 120, 10, 120, 200, 255, 255, 2)
    end
end)
