local texture, error_message = WAYNE.draw.load_texture("ct.png")
WAYNE.storage.set("texture_loaded", texture ~= nil)
WAYNE.storage.set("texture_error", error_message)

WAYNE.events.on("frame", function()
    if texture then
        WAYNE.draw.image(texture, 20, 20, 48, 48, 255, 255, 255, 255)
    end
end)
