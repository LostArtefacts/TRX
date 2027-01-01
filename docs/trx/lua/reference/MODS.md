---
title: Mods
order: 46
---

<!--
  GENERATED FILE - do not edit.
  Regenerate with: tools/lint/gen/lua_docs
  The public API is declared next to its implementation, in
  data/trx/ship/lua/trx/mods.lua. Edit it there.
-->

## <a id="mods" name="mods"></a>Mods module

The mods the game found for the loaded game.

### Properties

- <a id="mods.list" name="mods.list"></a>**`trx.mods.list`** (a list of [trx.mods.Mod](#mods.Mod)). The mods, whether or not they are switched on. *(read-only)*

### Structures

- <a id="mods.Mod" name="mods.Mod"></a>[lua]`trx.mods.Mod`

    A mod of the loaded game. Everything on it is read-only, except the contents
    of [`exports`](#mods.Mod.exports).

    A script in the mod's `lua/startup/` folder receives its mod as the one
    argument of the script, so `local mod = ...` gives it this object.

    The player switches each mod in the gameplay settings, and the switch
    applies at the next start. A mod reads its own options with
    [`trx.config.get`](CONFIG.md#config.get) and watches them with [`trx.signal.config`](SIGNAL.md#signal.config), like every
    other setting.

    Properties:
    - <a id="mods.Mod.after" name="mods.Mod.after"></a>**`after`**: string. The setting that the switch sits below, from `setting(after=...)` in `mod.txt`, or `nil` if it has none. *(read-only)*
    - <a id="mods.Mod.description" name="mods.Mod.description"></a>**`description`**: string. The mod's description in the player's language, or `nil` if it has none. *(read-only)*
    - <a id="mods.Mod.enabled" name="mods.Mod.enabled"></a>**`enabled`**: boolean. Whether the mod applies in this session. The saved switch is the setting `mods.<id>.enabled`. *(read-only)*
    - <a id="mods.Mod.exports" name="mods.Mod.exports"></a>**`exports`**: table. A table that the mod's scripts fill with what other mods may use. The field cannot be replaced; its contents can change. Any script can change the contents, but by convention only the scripts of the mod write to them. A script that reads the table of another mod can wait for [`trx.events.on_startup_end`](EVENTS.md#events.on_startup_end), by which time every startup script has run. A mod that is switched off runs no scripts, so nothing fills its table. *(read-only)*
    - <a id="mods.Mod.has_switch" name="mods.Mod.has_switch"></a>**`has_switch`**: boolean. Whether the mod has a switch in the settings. A mod with `setting(switch=no)` in `mod.txt` has none and always applies. *(read-only)*
    - <a id="mods.Mod.id" name="mods.Mod.id"></a>**`id`**: string. The mod's identifier: its folder or archive name in lowercase. *(read-only)*
    - <a id="mods.Mod.name" name="mods.Mod.name"></a>**`name`**: string. The mod's name in the player's language, as the settings show it. A mod with no name gives its identifier. *(read-only)*
    - <a id="mods.Mod.script_failed" name="mods.Mod.script_failed"></a>**`script_failed`**: boolean. Whether a startup script of the mod failed. The remaining startup scripts of the mod then do not run, but the files of the mod stay in use. *(read-only)*
    - <a id="mods.Mod.tab" name="mods.Mod.tab"></a>**`tab`**: string. The settings tab that holds the switch of the mod: `gameplay_mods` unless `mod.txt` names another in `setting(tab=...)`. *(read-only)*

### Functions

- <a id="mods.get" name="mods.get"></a>[lua]`trx.mods.get(id)`  
  Returns the mod with an identifier.

  Parameters:
  - <a id="mods.get.id" name="mods.get.id"></a>**`id`** (string). The mod's identifier.

  Returns: [trx.mods.Mod](#mods.Mod) or `nil`. The mod, or `nil` where no mod has the identifier.

  Example:
  ```lua
  local bfg = trx.mods.get("bfg")
  ```
