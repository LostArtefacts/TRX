local raw = trxc.path
local h = require("trx.internal.helpers")

---@class (partial) trx
---@field path trx.path

---Paths in the game tree for Lua scripts. A path is a value rather than text,
---so joining one uses `/` and its parts are properties. `trx.files` reads and
---writes the file that a path names.
---@trx.module 35 Paths
---@class (exact) trx.path
---@trx.readonly cache, cfg, saves, screenshots
---@field cfg trx.path.Path The directory of the settings, which also holds
---  files a script keeps. A file that the player puts in it replaces the
---  shipped file of the same name.
---@field cache trx.path.Path The directory for files the game can make again.
---@field saves trx.path.Path The directory of the saved games.
---@field screenshots trx.path.Path The directory of the screenshots.
local M = h.module("path")

-- Both are defined below the class, which they build and recognise.
local make, raw_of

local function joined(a, b)
  local left, right = raw_of(a), raw_of(b)
  if left == nil or right == nil then
    error("trx.path: a path joins a path or text, and nothing else", 2)
  end
  if right == "" then
    return make(left)
  end
  if left == "" or right:sub(1, 1) == "/" or right:sub(1, 1) == "\\" then
    return make(right)
  end
  return make((left:gsub("[/\\]+$", "")) .. "/" .. right)
end

---A path in the game tree. Joining one with `/` appends a child segment, and
---its parts are available as properties.
---
---A path only points to a location. It does not say whether a file is present
---until `trx.files.exists` checks it.
---
---```lua
---local kept = trx.path.cfg / "mymod" / "state.json"
---trx.log.info(tostring(kept))
---if trx.files.exists(kept) then
---  trx.log.info(trx.files.read(kept))
---end
---```
---@class (exact) trx.path.Path
---@trx.readonly name, parent, stem, suffix
---@operator div(trx.path.Path|string): trx.path.Path
---@operator concat(string): string
---@trx.operator div Appends a child segment, as `cfg / "mymod" / "state.json"`. A path on the right that starts with `/` replaces the left side.
---@trx.operator tostring The path as the text the engine would open.
---@trx.operator eq Two paths are equal when their text is equal.
---@trx.operator concat A path joins text as itself, whichever side of the `..` it is on.
---@field parent trx.path.Path The directory the path sits in.
---@field name string The final component of the path, with its extension.
---@field stem string The final component of the path, without its extension.
---@field suffix string The extension at the end of the final component, leading `.` and all, or the empty string where there is none.
local Path = h.class("path.Path", {
  fields = {
    parent = {
      get = function(self)
        return make(raw.parent(rawget(self, "_raw")))
      end,
    },
    name = {
      get = function(self)
        return raw.name(rawget(self, "_raw"))
      end,
    },
    stem = {
      get = function(self)
        return raw.stem(rawget(self, "_raw"))
      end,
    },
    suffix = {
      get = function(self)
        return raw.name(rawget(self, "_raw")):match("%.[^.]*$") or ""
      end,
    },
  },
  operators = {
    div = joined,
    tostring = function(self)
      return rawget(self, "_raw")
    end,
    eq = function(a, b)
      return raw_of(a) == raw_of(b)
    end,
    concat = function(a, b)
      return tostring(a) .. tostring(b)
    end,
  },
})

function make(text)
  local path = h.new(Path)
  rawset(path, "_raw", text)
  return path
end

function raw_of(value)
  if type(value) == "string" then
    return value
  end
  if getmetatable(value) == Path then
    return rawget(value, "_raw")
  end
  return nil
end

local roots = {}
for _, name in ipairs({ "cfg", "cache", "saves", "screenshots" }) do
  roots[name] = {
    get = function()
      return make(name)
    end,
  }
end
h.properties(M, "path", roots)
