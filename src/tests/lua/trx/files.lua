-- The files of the game as a script sees them.

local h = require("harness")
local test, raises = h.test, h.raises

fake_put_file("weapons.json5", "{ hp: 3 }")
fake_put_file("cfg/presets/b.json5", "b")
fake_put_file("cfg/presets/a.json5", "a")

test("a file of the game is there or it is not", function()
  assert(trx.files.exists("weapons.json5"))
  assert(not trx.files.exists("nothing.json5"))
end)

test("a file reads as text, or as nothing", function()
  assert(trx.files.read("cfg/presets/a.json5") == "a")
  assert(trx.files.read("nothing.json5") == nil)
end)

test("a folder lists its files in name order", function()
  local names = trx.files.list("cfg/presets")
  assert(#names == 2 and names[1] == "a.json5" and names[2] == "b.json5")
  assert(trx.files.list("cfg/nothing") == nil)
end)

test("a path names a file as its text does", function()
  fake_put_file("cfg/mymod/seen.json", "seen")
  local kept = trx.path.cfg / "mymod" / "seen.json"
  assert(trx.files.exists(kept))
  assert(trx.files.read(kept) == "seen")
  assert(trx.files.list(kept.parent)[1] == "seen.json")
end)

test("a script writes what it keeps and reads it back", function()
  local kept = trx.path.cfg / "mymod" / "state.json"
  assert(trx.files.read(kept) == nil, "nothing is there to begin with")
  trx.files.write(kept, "hello")
  assert(trx.files.read(kept) == "hello")
  trx.files.write(kept, "again")
  assert(
    trx.files.read(kept) == "again",
    "a file that is there is written over"
  )
end)

test("only the folders the game writes to are writable", function()
  assert(trx.files.is_writable(trx.path.cfg / "mymod" / "state.json"))
  assert(not trx.files.is_writable("weapons.json5"))
  raises(function()
    trx.files.write("weapons.json5", "no")
  end, "writable")
end)

test("a name outside the game tree raises", function()
  for _, name in ipairs({ "/etc/passwd", "cfg/../../escape", "C:/x" }) do
    raises(function()
      trx.files.read(name)
    end, "relative path")
    raises(function()
      trx.files.is_writable(name)
    end, "relative path")
  end
end)

return h.report()
