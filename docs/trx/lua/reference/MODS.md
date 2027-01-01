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

### Enums

- <a id="mods.Reason" name="mods.Reason"></a>[lua]`trx.mods.Reason`

    Why a mod does not apply.

    - `trx.mods.Reason.NOT_INSTALLED`  
        The mod is not installed. Only [`trx.mods.Mod.missing_reason`](#mods.Mod.missing_reason) gives this.
    - `trx.mods.Reason.SWITCHED_OFF`  
        The player switched the mod off.
    - `trx.mods.Reason.LACKS_REQUIREMENT`  
        A mod that the mod requires does not apply.
    - `trx.mods.Reason.CYCLE`  
        The mod requires itself, directly or through other mods.
    - `trx.mods.Reason.MOUNT_FAILED`  
        The mod failed to mount.
    - `trx.mods.Reason.SCRIPT_FAILED`  
        A startup script of the mod failed.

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
    - <a id="mods.Mod.has_switch" name="mods.Mod.has_switch"></a>**`has_switch`**: boolean. Whether the mod has a switch in the settings. A mod with `setting(switch=no)` in `mod.txt` has none, and applies while it has the mods it requires. *(read-only)*
    - <a id="mods.Mod.id" name="mods.Mod.id"></a>**`id`**: string. The mod's identifier: its folder or archive name in lowercase, with an underscore for each character that is not a letter or a digit. *(read-only)*
    - <a id="mods.Mod.missing" name="mods.Mod.missing"></a>**`missing`**: string. The id of the first mod that this mod requires and that does not apply, or `nil` where it has them all. Where that mod is hidden and lacks a mod itself, it gives the id of the mod that the hidden mod lacks instead. *(read-only)*
    - <a id="mods.Mod.missing_reason" name="mods.Mod.missing_reason"></a>**`missing_reason`**: [trx.mods.Reason](#mods.Reason). Why the mod that [`missing`](#mods.Mod.missing) names does not apply, or `nil` where it names none. *(read-only)*
    - <a id="mods.Mod.name" name="mods.Mod.name"></a>**`name`**: string. The mod's name in the player's language, as the settings show it. A mod with no name gives its identifier. *(read-only)*
    - <a id="mods.Mod.reason" name="mods.Mod.reason"></a>**`reason`**: [trx.mods.Reason](#mods.Reason). Why the mod does not apply, or why its startup scripts stopped, or `nil` where neither is so. *(read-only)*
    - <a id="mods.Mod.reason_text" name="mods.Mod.reason_text"></a>**`reason_text`**: string. The sentence that says why the mod does not apply or why its startup scripts stopped, in the player's language, or `nil` where there is none. The description of the switch of the mod holds the same sentence. The sentence never names a hidden mod. *(read-only)*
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
