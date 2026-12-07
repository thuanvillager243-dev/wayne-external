# API reference 1.0

## Core

- `WAYNE.api.major`, `WAYNE.api.minor`
- `WAYNE.api.script_dir` — absolute directory of the active package
- `WAYNE.api.data_dir` — absolute private writable data directory of the active package
- `WAYNE.log(text)`
- `WAYNE.events.on(name, callback) -> token`
- `WAYNE.events.off(name [, token]) -> bool`

## Game

- `WAYNE.game.snapshot()`
- `WAYNE.game.radar_snapshot()`
- `WAYNE.game.world_to_screen(vec3)`
- `WAYNE.game.trace_ray(start, finish)`
- `WAYNE.game.bomb_damage(position [, site, eye_angles, ducked])`
- `WAYNE.game.predict_grenade(origin, velocity, kind [, remaining_lifetime])`
- `WAYNE.game.radar_overview(map_name [, output_stem])`
- `WAYNE.game.penetration_damage(start, finish [, target_handle])`

## Config and storage

- `WAYNE.config.get(path)`
- `WAYNE.config.set(path, value)`
- `WAYNE.config.patch(table)`
- `WAYNE.config.snapshot()`
- `WAYNE.config.schema()`
- `WAYNE.storage.get/set/remove(key [, value])`

## UI

- `WAYNE.ui.text(id, label, value)`
- `WAYNE.ui.button(id, label [, action_text])`
- `WAYNE.ui.toggle(id, label, default)`
- `WAYNE.ui.slider(id, label, default, min, max, step)`
- `WAYNE.ui.select(id, label, options, default_index)`
- `WAYNE.ui.input(id, label, default_text)`
- `WAYNE.ui.color(id, label, {r,g,b,a})`
- `WAYNE.ui.keybind(id, label, default_vk)`
- `WAYNE.ui.separator(id, label)`
- `WAYNE.ui.get(id)`, `WAYNE.ui.consume(id)`

## External helpers

- `WAYNE.helpers.start(relative_ps1, args) -> bool [, error]`
- `WAYNE.helpers.copy_text(text) -> bool`

`start` accepts only a `.ps1` file inside the active package directory and
returns immediately after creating the external process.

## Bundled assets

- `WAYNE.assets.weapon_font() -> string`

Возвращает байты того же TTF, который WAYNE использует для штатных иконок
оружия и гранат. Скрипт может сохранить строку в бинарном режиме и использовать
font в локальном UI/Web UI без системных шрифтов и внешней загрузки.

## Draw

- `line(x1,y1,x2,y2,r,g,b,a[,thickness])`
- `rect/filled_rect(x,y,w,h,r,g,b,a[,thickness])`
- `circle/filled_circle(x,y,radius,r,g,b,a[,thickness])`
- `text(x,y,text,r,g,b,a)`
- `world_line(vec3,vec3,r,g,b,a[,thickness])`
- `world_text(vec3,text,r,g,b,a)`
- `load_texture(relative_path) -> texture_id | nil,error`
- `image(texture_id,x,y,w,h[,r,g,b,a])`
- `panel(x,y,w,h,title[,accent_r,g,b,a])`

## Input

- `is_down(vk)`, `binding(action)`, `key(vk,down)`, `tap(vk)`
- `mouse_move(dx,dy)`, `mouse_button("primary"|"secondary",down)`
