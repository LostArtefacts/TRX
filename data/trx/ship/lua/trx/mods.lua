local raw = trxc.mods
local h = require("trx.internal.helpers")

---@class (partial) trx
---@field mods trx.mods

---The mods the game found for the loaded game.
---@trx.module 46
---@class (exact) trx.mods
---@trx.readonly list
---@field list trx.mods.Mod[] The mods, whether or not they are switched on.
local M = h.module("mods")

---Why a mod does not apply.
---@enum trx.mods.Reason
local Reason = {
  ---The mod is not installed. Only `trx.mods.Mod.missing_reason` gives this.
  NOT_INSTALLED = h.IntegerConstant,
  ---The player switched the mod off.
  SWITCHED_OFF = h.IntegerConstant,
  ---A mod that the mod requires does not apply.
  LACKS_REQUIREMENT = h.IntegerConstant,
  ---The mod requires itself, directly or through other mods.
  CYCLE = h.IntegerConstant,
  ---The mod failed to mount.
  MOUNT_FAILED = h.IntegerConstant,
  ---A startup script of the mod failed.
  SCRIPT_FAILED = h.IntegerConstant,
}
M.Reason = h.enum("mods.Reason", "GAME_MOD_REASON", Reason)

-- Reads the state of the mod now, since a failed startup script changes it.
local function state(self)
  return assert(raw.state(self._index))
end

---A mod of the loaded game. Everything on it is read-only, except the contents
---of `trx.mods.Mod.exports`.
---
---A script in the mod's `lua/startup/` folder receives its mod as the one
---argument of the script, so `local mod = ...` gives it this object.
---
---The player switches each mod in the gameplay settings, and the switch
---applies at the next start. A mod reads its own options with
---`trx.config.get` and watches them with `trx.signal.config`, like every
---other setting.
---
---```lua
---local bfg = trx.mods.get("bfg")
---if bfg.enabled then
---  trx.log.info(bfg.name .. " is on")
---end
---```
---@class (exact) trx.mods.Mod
---@trx.readonly id, name, description, enabled, script_failed, has_switch,
---  tab, after, exports, reason, missing, missing_reason, reason_text
---@field id string The mod's identifier: its folder or archive name in lowercase, with an underscore for each character that is not a letter or a digit.
---@field name string The mod's name in the player's language, as the settings show it. A mod with no name gives its identifier.
---@field description string? The mod's description in the player's language, or `nil` if it has none.
---@field enabled boolean Whether the mod applies in this session. The saved switch is the setting `mods.<id>.enabled`.
---@field script_failed boolean Whether a startup script of the mod failed. The remaining startup scripts of the mod then do not run, but the files of the mod stay in use.
---@field has_switch boolean Whether the mod has a switch in the settings. A mod with `setting(switch=no)` in `mod.txt` has none, and applies while it has the mods it requires. <!--noref: mod.txt-->
---@field tab string The settings tab that holds the switch of the mod: `gameplay_mods` unless `mod.txt` names another in `setting(tab=...)`. <!--noref: mod.txt, gameplay_mods-->
---@field after string? The setting that the switch sits below, from `setting(after=...)` in `mod.txt`, or `nil` if it has none. <!--noref: mod.txt-->
---@field exports table<string, any> A table that the mod's scripts fill with what other mods may use. The field cannot be replaced; its contents can change. Any script can change the contents, but by convention only the scripts of the mod write to them. A script that reads the table of another mod can wait for `trx.events.on_startup_end`, by which time every startup script has run. A mod that is switched off runs no scripts, so nothing fills its table.
---@field reason trx.mods.Reason? Why the mod does not apply, or why its startup scripts stopped, or `nil` where neither is so.
---@field missing string? The id of the first mod that this mod requires and that does not apply, or `nil` where it has them all. Where that mod is hidden and lacks a mod itself, it gives the id of the mod that the hidden mod lacks instead.
---@field missing_reason trx.mods.Reason? Why the mod that `trx.mods.Mod.missing` names does not apply, or `nil` where it names none.
---@field reason_text string? The sentence that says why the mod does not apply or why its startup scripts stopped, in the player's language, or `nil` where there is none. The description of the switch of the mod holds the same sentence. The sentence never names a hidden mod.
local Mod = h.class("mods.Mod", {
  fields = {
    id = {
      get = function(self)
        return self._id
      end,
    },
    name = {
      get = function(self)
        return raw.name(self._index)
      end,
    },
    description = {
      get = function(self)
        return raw.description(self._index)
      end,
    },
    enabled = {
      get = function(self)
        return self._enabled
      end,
    },
    script_failed = {
      get = function(self)
        return raw.script_failed(self._index) == true
      end,
    },
    has_switch = {
      get = function(self)
        return self._has_switch
      end,
    },
    tab = {
      get = function(self)
        return self._tab
      end,
    },
    after = {
      get = function(self)
        return self._after
      end,
    },
    exports = {
      get = function(self)
        return self._exports
      end,
    },
    reason = {
      get = function(self)
        return state(self).reason
      end,
    },
    missing = {
      get = function(self)
        return state(self).missing
      end,
    },
    missing_reason = {
      get = function(self)
        return state(self).missing_reason
      end,
    },
    reason_text = {
      get = function(self)
        return raw.reason_text(self._index)
      end,
    },
  },
})

local function wrap(index, info)
  return setmetatable({
    _index = index,
    _id = info.id,
    _enabled = info.enabled,
    _has_switch = info.has_switch,
    _tab = info.tab,
    _after = info.after,
    _exports = {},
  }, Mod) --[[@as trx.mods.Mod]]
end

local mods = nil --[[@as trx.mods.Mod[]?]]

-- The mods are mounted before any script runs and stay for the whole session.
local function load_all()
  if mods == nil then
    mods = {}
    for i = 0, raw.count() - 1 do
      mods[#mods + 1] = wrap(i, raw.get(i))
    end
  end
  return mods
end

h.properties(M, "mods", {
  list = {
    get = function()
      return { table.unpack(load_all()) }
    end,
  },
})

---Returns the mod with an identifier.
---
---```lua
---local bfg = trx.mods.get("bfg")
---```
---@param id string The mod's identifier.
---@return trx.mods.Mod? # The mod, or `nil` where no mod has the identifier.
function M.get(id)
  for _, mod in ipairs(load_all()) do
    if mod.id == id then
      return mod
    end
  end
  return nil
end
