local h = require("harness")
local test = h.test

test("the game types are the reflected enum", function()
  assert(trx.games.GameType.BASE_GAME == 0)
  assert(trx.games.GameType.EXPANSION_PACK == 1)
  assert(trx.games.GameType.MISC == 2)
  assert(trx.games.GameType.DIRECT_LEVEL == 3)
  assert(trx.games.GameType.CUSTOM == 4)
end)

test("list gives the games in order, counted from one", function()
  local games = trx.games.list
  assert(#games == 2)

  assert(games[1].name == "base")
  assert(games[1].title == "Base Game")
  assert(games[1].type == trx.games.GameType.BASE_GAME)
  assert(games[1].engine_version == 4)
  assert(games[1].base_game == nil)
  assert(games[1].is_available)
  assert(games[1].is_valid)

  assert(games[2].name == "extra")
  assert(games[2].type == trx.games.GameType.CUSTOM)
  assert(games[2].base_game == "base")
  assert(not games[2].is_valid)
end)

test("current is the loaded game", function()
  assert(trx.games.current.name == "base")
end)

test("switch takes a valid game, by name or by handle", function()
  assert(trx.games.switch("base") == true)
  assert(trx.games.switch(trx.games.list[1]) == true)
end)

test("switch refuses an invalid or unknown game", function()
  assert(trx.games.switch("extra") == false)
  assert(trx.games.switch("nope") == false)
end)

return h.report()
