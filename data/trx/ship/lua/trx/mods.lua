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

---A mod of the loaded game. Everything on it is read-only.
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
---@trx.readonly id, name, description, enabled, script_failed, has_switch, tab, after
---@field id string The mod's identifier: its folder or archive name in lowercase.
---@field name string The mod's name in the player's language, as the settings show it. A mod with no name gives its identifier.
---@field description string? The mod's description in the player's language, or `nil` if it has none.
---@field enabled boolean Whether the mod applies in this session. The saved switch is the setting `mods.<id>.enabled`.
---@field script_failed boolean Whether a startup script of the mod failed. The remaining startup scripts of the mod then do not run, but the files of the mod stay in use.
---@field has_switch boolean Whether the mod has a switch in the settings. A mod with `setting(switch=no)` in `mod.txt` has none and always applies. <!--noref: mod.txt-->
---@field tab string The settings tab that holds the switch of the mod: `gameplay_mods` unless `mod.txt` names another in `setting(tab=...)`. <!--noref: mod.txt, gameplay_mods-->
---@field after string? The setting that the switch sits below, from `setting(after=...)` in `mod.txt`, or `nil` if it has none. <!--noref: mod.txt-->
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
---@return trx.mods.Mod # The mod. An unknown identifier is an error.
function M.get(id)
  for _, mod in ipairs(load_all()) do
    if mod.id == id then
      return mod
    end
  end
  error(("no mod %s"):format(tostring(id)), 2)
end
