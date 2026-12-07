# Storage и modules

```lua
local count = WAYNE.storage.get("count") or 0
WAYNE.storage.set("count", count + 1)
WAYNE.storage.remove("count")
```

Данные атомарно сохраняются в `%TEMP%\WAYNE\lua\data\<script-id>\store.json`.

`require` ищет `.lua`-модули сначала в директории активного пакета, затем в общей
`lua/modules`. Это позволяет нескольким скриптам использовать общие модули без
копирования исходников.
