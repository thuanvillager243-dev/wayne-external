-- Deliberately exceeds the callback execution budget.
WAYNE.events.on("tick", function()
    while true do end
end)
