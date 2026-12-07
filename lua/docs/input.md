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

Имена binding: `forward`, `back`, `left`, `right`, `walk`, `duck`, `jump`,
`attack`, `attack2`. Новые нажатия блокируются при открытом меню или неготовом
game input. Runtime отслеживает ownership каждого скрипта и гарантированно
отпускает его состояния при остановке.
