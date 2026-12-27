local raw = trxc.games
local h = require("trx.internal.helpers")

---@class (partial) trx
---@field games trx.games

---The games the build can run, and which one is loaded.
---@trx.module 30
---@class (exact) trx.games
---@trx.readonly current, list
---@field list trx.games.Game[] The games the build can run, counted from one.
---@field current trx.games.Game The loaded game.
local M = h.module("games")

---What kind of game it is.
---@enum trx.games.GameType
local GameType = {
  ---The base game.
  BASE_GAME = h.IntegerConstant,
  ---An expansion pack.
  EXPANSION_PACK = h.IntegerConstant,
  ---A miscellaneous game.
  MISC = h.IntegerConstant,
  ---A single level loaded on its own.
  DIRECT_LEVEL = h.IntegerConstant,
  ---A custom game.
  CUSTOM = h.IntegerConstant,
}
M.GameType = h.enum("games.GameType", "SHELL_GAME_TYPE", GameType)

---A game the game can run. Everything on it is read-only.
---@class (exact) trx.games.Game
---@trx.readonly base_game, can_switch, engine_version, is_available, is_valid,
---  name, title, type
---@field name string The game's identifier, as `trx.games.switch` takes it.
---@field title string The game's name, as shown to the player.
---@field type trx.games.GameType What kind of game it is.
---@field engine_version integer Which Tomb Raider the game runs on.
---@field base_game string? The game this one builds on, or `nil` if it stands alone.
---@field is_available boolean Whether the game's files are present.
---@field is_valid boolean Whether the game can be loaded.
---@field can_switch boolean Whether `trx.games.switch` accepts the game. A single level loaded on its own is valid, but is not a game to switch to.
local Game = h.handle("games.Game", "SHELL_GAME", {
  fields = {
    name = "name",
    title = "title",
    type = "type",
    engine_version = "engine_version",
    base_game = "base_game",
    is_available = "is_available",
    is_valid = "is_valid",
    can_switch = "can_switch",
  },
})

h.properties(M, "games", {
  list = {
    get = function()
      local games = {}
      for i = 1, raw.count() do
        games[i] = raw.get(i - 1)
      end
      return games
    end,
  },
  current = {
    get = raw.get_current,
  },
})

---Whether the game can restart into a game.
---
---Incompatible and current games cannot be switched to.
---@param game any A `trx.games.Game` or a game name.
---@return boolean # Whether the game can be switched to.
---@type fun(game: any): boolean
M.can_switch = raw.can_switch

---Restarts the game into another game. The switch happens once the game flow
---picks it up, not on the call.
---
---```lua
---trx.games.switch("arabian-nights")
---```
---@param game any A `trx.games.Game` or a game name.
---@return boolean # Whether the game can be switched to. `false` leaves the game where it is.
---@type fun(game: any): boolean
M.switch = raw.switch
