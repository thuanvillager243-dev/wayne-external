# Script UI and drawing

Script controls appear in the script's popup under `Misc -> Lua API`.

```lua
WAYNE.ui.text("status", "Status", "Waiting")
WAYNE.ui.button("reset", "Reset", "Apply")
WAYNE.ui.toggle("enabled", "Enabled", true)
WAYNE.ui.slider("size", "Size", 10, 1, 40, 0.5)
WAYNE.ui.select("mode", "Mode", {"First", "Second"}, 0)
WAYNE.ui.input("endpoint", "Helper pipe", [[\\.\pipe\my_helper]])
WAYNE.ui.color("accent", "Accent", {r=128, g=90, b=255, a=255})
WAYNE.ui.keybind("toggle_key", "Toggle key", 0x74)
WAYNE.ui.separator("advanced", "Advanced")

local enabled = WAYNE.ui.get("enabled")
if WAYNE.ui.consume("reset") then WAYNE.storage.remove("counter") end
```

Calling `ui.text` again updates its dynamic value. Toggle, slider, select,
input, color, and keybind values persist for the script lifetime and are read
with `get`. Controls use WAYNE's native widgets and inherit its DPI and style.

## Drawing

The following calls are available inside `frame`:

- `line`, `rect`, `filled_rect`;
- `circle`, `filled_circle`;
- `text`;
- `world_line`, `world_text`;
- `load_texture`, `image` for local PNG/JPEG/BMP files;
- `panel` for a separate styled overlay information panel.

Colors use four RGBA channels in the `0..255` range. World commands are
projected with the current camera matrix on the render thread, so camera motion
does not receive an extra Lua frame of delay.

```lua
WAYNE.events.on("frame", function(frame)
    for _, p in ipairs(frame.players) do
        WAYNE.draw.world_text(p.origin, p.name, 255, 255, 255, 255)
    end
end)
```

An information window can reuse WAYNE styling:

```lua
WAYNE.draw.panel(24, 180, 220, 90, "Web radar", 128, 90, 255, 255)
WAYNE.draw.text(34, 216, "Helper: connected", 210, 212, 220, 255)
```

Textures must be inside the active script directory. They are limited to
4096×4096, 16 MiB per file, and 64 resources per runtime. Decode and D3D11
resource creation are lazy; Lua receives only an opaque id.

```lua
local logo = WAYNE.draw.load_texture("assets/logo.png")
WAYNE.events.on("frame", function()
    if logo then
        WAYNE.draw.image(logo, 30, 120, 64, 64, 255, 255, 255, 255)
    end
end)
```
