local h = require("harness")
local test = h.test

test("list gives the mods in order", function()
  local mods = trx.mods.list
  assert(#mods == 2)
  assert(mods[1].id == "bfg")
  assert(mods[2].id == "gun")
end)

test("get finds a mod by id and returns nil for an unknown one", function()
  assert(trx.mods.get("gun").id == "gun")
  assert(trx.mods.get("nope") == nil)
end)

test("a mod gives its name and description", function()
  local bfg = trx.mods.get("bfg")
  assert(bfg.name == "BFG9000")
  assert(bfg.description == "Adds a joke weapon.")
end)

test("a mod with no texts is named by its id", function()
  local gun = trx.mods.get("gun")
  assert(gun.name == "gun")
  assert(gun.description == nil)
end)

test("a mod says whether it applies", function()
  assert(trx.mods.get("bfg").enabled == true)
  assert(trx.mods.get("gun").enabled == false)
end)

test("a mod says whether a startup script of it failed", function()
  local gun = trx.mods.get("gun")
  assert(gun.script_failed == false)
  fake.fail_script(1)
  assert(gun.script_failed == true)
  assert(trx.mods.get("bfg").script_failed == false)
end)

test("a mod says whether it has a switch", function()
  assert(trx.mods.get("bfg").has_switch == false)
  assert(trx.mods.get("gun").has_switch == true)
end)

test("a mod says where its switch sits", function()
  local bfg = trx.mods.get("bfg")
  assert(bfg.tab == "gameplay_mods")
  assert(bfg.after == nil)
  local gun = trx.mods.get("gun")
  assert(gun.tab == "sound_misc")
  assert(gun.after == "audio.some_key")
end)

test("a mod keeps the table it exports", function()
  local exports = trx.mods.get("bfg").exports
  local listed
  for _, mod in ipairs(trx.mods.list) do
    if mod.id == "bfg" then
      listed = mod.exports
    end
  end
  exports.exports_test_value = 1
  local kept = trx.mods.get("bfg").exports.exports_test_value
  local leaked = trx.mods.get("gun").exports.exports_test_value
  exports.exports_test_value = nil
  assert(kept == 1)
  assert(leaked == nil)
  assert(listed == exports)
end)

test("a mod gives why it does not apply", function()
  assert(trx.mods.get("bfg").reason == nil)
  assert(trx.mods.get("bfg").missing == nil)
  local gun = trx.mods.get("gun")
  assert(gun.reason == trx.mods.Reason.SWITCHED_OFF)
  assert(gun.missing == "base")
  assert(gun.missing_reason == trx.mods.Reason.NOT_INSTALLED)
  assert(gun.reason_text == "It needs the mod base, which is not installed.")
  assert(trx.mods.get("bfg").reason_text == nil)
end)

test("a mod has no writable members", function()
  local bfg = trx.mods.get("bfg")
  assert(not pcall(function()
    bfg.id = "x"
  end))
  assert(not pcall(function()
    bfg.enabled = false
  end))
  assert(not pcall(function()
    bfg.script_failed = true
  end))
  assert(not pcall(function()
    bfg.exports = {}
  end))
  assert(not pcall(function()
    bfg.tab = "x"
  end))
  assert(not pcall(function()
    bfg.after = "x"
  end))
  assert(not pcall(function()
    bfg.has_switch = true
  end))
end)

return h.report()
