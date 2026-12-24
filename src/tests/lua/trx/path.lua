-- A place in the game tree as a script sees it.

local h = require("harness")
local test, raises = h.test, h.raises

test("a root is a path of its own", function()
  assert(tostring(trx.path.cfg) == "cfg")
  assert(tostring(trx.path.saves) == "saves")
end)

test("joining appends a child segment", function()
  local kept = trx.path.cfg / "mymod" / "state.json"
  assert(tostring(kept) == "cfg/mymod/state.json", tostring(kept))
end)

test("an absolute path replaces the left side when joined", function()
  local absolute = trx.path.cfg / "/etc/hosts"
  assert(tostring(absolute) == "/etc/hosts")
end)

test("the parts of a path are read off it", function()
  local kept = trx.path.cfg / "mymod" / "state.json"
  assert(kept.name == "state.json", kept.name)
  assert(kept.stem == "state", kept.stem)
  assert(kept.suffix == ".json", kept.suffix)
  assert(tostring(kept.parent) == "cfg/mymod")
  assert((trx.path.cfg / "README").suffix == "", "a file may have none")
end)

test("two paths with the same text are equal", function()
  assert(trx.path.cfg / "a" == trx.path.cfg / "a")
  assert(trx.path.cfg / "a" ~= trx.path.cfg / "b")
end)

test("a path joins text as itself", function()
  local kept = trx.path.cfg / "state.json"
  assert("at " .. kept == "at cfg/state.json")
  assert(kept .. " it is" == "cfg/state.json it is")
end)

test("paths are made from the roots only", function()
  assert(trx.path.new == nil)
end)

test("the old directory fields are gone", function()
  for _, name in ipairs({
    "trx_dir",
    "config",
    "config_dir",
    "cache_dir",
    "games_dir",
    "screenshots_dir",
    "saves_dir",
    "legacy_saves_dir",
  }) do
    assert(trx.path[name] == nil, name)
  end
end)

test("the file operations live in trx.files", function()
  for _, name in ipairs({
    "read_text",
    "write_text",
    "exists",
    "list",
    "is_reachable",
  }) do
    assert((trx.path.cfg / "a")[name] == nil, name)
  end
end)

test("the searches of the engine are not part of the surface", function()
  assert(trx.path.resolve == nil)
  assert(trx.path.resolve_all == nil)
  assert(trx.path.kinds == nil)
end)

test("a member the type does not declare is not there", function()
  local kept = trx.path.cfg / "state.json"
  assert(kept.drive == nil)
  raises(function()
    kept.name = "other.json"
  end)
end)

return h.report()
