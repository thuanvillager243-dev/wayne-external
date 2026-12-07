# Input API

```lua
WAYNE.input.is_down(0x20)
local jump = WAYNE.input.binding("jump")
WAYNE.input.key(0x20, true)
WAYNE.input.key(0x20, false)
WAYNE.input.tap(0x20)
WAYNE.input.mouse_move(4, -2)
WAYNE.input.mouse_button("primary", true)
WAYNE.input.mouse_button("primary", false)
```

Binding names are `forward`, `back`, `left`, `right`, `walk`, `duck`, `jump`,
`attack`, and `attack2`. New presses are blocked while the menu is open or game
input is unavailable. The runtime tracks ownership per script and releases all
owned states when that script stops.
