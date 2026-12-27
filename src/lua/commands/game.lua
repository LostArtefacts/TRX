-- Reports the loaded game, or switches to another and restarts the game.

trx.locale.declare({
  ["console/cmd/game/current"] = "Currently loaded game: %s",
  ["console/cmd/game/help"] = "Switches to the specified game and restarts the game.",
  ["console/cmd/game/invalid"] = "Invalid game: %s",
})

local function game_names()
  local out = {}
  for _, game in ipairs(trx.games.list) do
    if game.can_switch then
      out[#out + 1] = game.name
    end
  end
  return out
end

trx.console.register({
  name = "game",
  help = "console/cmd/game/help",
  args = function(parser)
    parser:rest("name", { optional = true, suggest = game_names })
  end,
  run = function(args)
    if args.name == nil then
      trx.console.log(
        trx.locale.format("console/cmd/game/current", trx.games.current.name)
      )
      return
    end

    if not trx.games.switch(args.name) then
      return trx.console.Result.FAILURE,
        trx.locale.format("console/cmd/game/invalid", args.name)
    end
  end,
})
