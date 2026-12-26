local raw = trxc.json
local h = require("trx.internal.helpers")

---@class (partial) trx
---@field json trx.json

---Reading and writing JSON, both as text and as a file on disk. The API dump the
---reference is generated from goes through this, so what a script writes out is
---encoded the way the engine's own data is.
---@trx.module 36 JSON
---@class (exact) trx.json
local M = h.module("json")

local ESCAPED = {
  ["\\"] = "\\\\",
  ['"'] = '\\"',
  ["\n"] = "\\n",
  ["\t"] = "\\t",
  ["\r"] = "\\r",
}

local function quoted(text)
  return '"'
    .. text:gsub('[%c"\\]', function(c)
      return ESCAPED[c] or ("\\u%04x"):format(c:byte())
    end)
    .. '"'
end

local function is_list(value)
  return value[1] ~= nil or next(value) == nil
end

local function is_encodable(value)
  local kind = type(value)
  return kind == "nil"
    or kind == "boolean"
    or kind == "number"
    or kind == "string"
    or kind == "table"
end

local function write(value, out, open_tables)
  local kind = type(value)
  if value == nil then
    out[#out + 1] = "null"
  elseif kind == "boolean" then
    out[#out + 1] = tostring(value)
  elseif kind == "number" then
    assert(
      value == value and value ~= math.huge and value ~= -math.huge,
      "trx.json.encode: " .. tostring(value) .. " has no JSON"
    )
    out[#out + 1] = tostring(value)
  elseif kind == "string" then
    out[#out + 1] = quoted(value)
  elseif kind == "table" then
    assert(
      not open_tables[value],
      "trx.json.encode: the table contains itself"
    )
    open_tables[value] = true
    if is_list(value) then
      out[#out + 1] = "["
      for i, held in ipairs(value) do
        if i > 1 then
          out[#out + 1] = ","
        end
        if not is_encodable(held) then
          held = nil
        end
        write(held, out, open_tables)
      end
      out[#out + 1] = "]"
    else
      local keys, by_name = {}, {}
      for key, entry in pairs(value) do
        local kind_of_key = type(key)
        if
          (kind_of_key == "string" or kind_of_key == "number")
          and is_encodable(entry)
        then
          local name = tostring(key)
          keys[#keys + 1] = name
          by_name[name] = entry
        end
      end
      table.sort(keys)
      out[#out + 1] = "{"
      for i, key in ipairs(keys) do
        if i > 1 then
          out[#out + 1] = ","
        end
        out[#out + 1] = quoted(key)
        out[#out + 1] = ":"
        write(by_name[key], out, open_tables)
      end
      out[#out + 1] = "}"
    end
    open_tables[value] = nil
  else
    out[#out + 1] = "null"
  end
end

---Writes a value out as JSON, on one line. Keys come out in sorted order, so
---the same value encodes the same way twice and a file that is committed and
---diffed only moves when its JSON changes.
---
---A table is written as a list when entry 1 is present, or when the table is
---empty, and as an object otherwise. A number an object is keyed by comes out
---as text, and a key of any other kind is left out. A function, a handle and
---anything else with no JSON form is left out of an object, and stands as
---`null` in a list, which keeps the entries after it where they were. A number
---that is not finite, and a table that contains itself, raise.
---<!--noref: null-->
---
---```lua
---trx.json.encode({ name = "wolf", ids = { 7, 8 } })
----- {"ids":[7,8],"name":"wolf"}
---```
---@param value any What to write out.
---@return string # The JSON text.
function M.encode(value)
  local out = {}
  write(value, out, {})
  return table.concat(out)
end

---Reads a value out of JSON text, as the game reads its own data files: a
---comment, a trailing comma and an unquoted key are all taken. Text that does
---not parse raises with the line and the column.
---
---Text nested deeper than 100 levels raises as well.
---
---An object comes back as a table keyed by name and an array as a table keyed
---from 1, which is what `trx.json.encode` writes back out. `null` comes back as
---`nil`, so a key with `null` reads the same as an absent key, and an array
---entry with `null` ends the list there.
---<!--noref: null-->
---
---```lua
---local held = trx.json.decode('{"hp": 6, "seen": ["vilcabamba"]}')
---print(held.hp, held.seen[1])
---```
---@param text string The JSON to read.
---@return any? # The decoded value.
---@type fun(text: string): any?
M.decode = raw.decode

---Reads a file as JSON, which is `trx.files.read` and `trx.json.decode` in one
---call. A file that is not there answers `nil`, and one that does not parse
---raises with the file, the line and the column.
---
---The file is named the way `trx.files.read` takes it: as a name in the game
---such as `weapons.json5`, <!--noref: weapons.json5--> or as a `trx.path.Path`.
---
---Every table read from a file carries where it was written, which
---`trx.json.where` reads back.
---
---```lua
---local weapons = trx.json.read_file("weapons.json5") or {}
---for key, spec in pairs(weapons) do
---  print(key, spec.damage)
---end
---```
---@param path trx.path.Path|string The file, as a name in the game such as `weapons.json5`, or as a path. <!--noref: weapons.json5-->
---@return any? # The decoded value, or `nil` where there is no such file.
function M.read_file(path)
  local text = trx.files.read(path)
  if text == nil then
    return nil
  end
  return raw.decode_from(text, tostring(path))
end

---Writes a value as JSON and saves it to the file, which is `trx.json.encode`
---and `trx.files.write` in one call.
---
---A value `trx.json.encode` has no JSON for raises, and nothing is written. A
---file outside the folders that the game writes to raises as well, so
---`trx.path.cfg` is where a script's own file belongs.
---
---```lua
---local kept = trx.path.cfg / "mymod" / "state.json"
---trx.json.write_file(kept, { seen = { "vilcabamba" } })
---```
---@param path trx.path.Path|string Which file. `trx.path.cfg` is for a script's own files.
---@param value any What to write out.
function M.write_file(path, value)
  trx.files.write(path, M.encode(value))
end

---The keys of an object read as JSON, in the order they were written, which a
---Lua table does not keep. A table a script built itself, and anything that is
---not a table, answer `nil`.
---
---```lua
---local looks = trx.json.decode('{ "pc": 1, "ps1": 2 }')
---for _, key in ipairs(trx.json.keys(looks)) do
---  print(key, looks[key])
---end
---```
---@param value any A table `trx.json.decode` or `trx.json.read_file` gave back.
---@return string[]? # The keys in written order, or `nil` for a table that was not read as an object.
---@type fun(value: any): string[]?
M.keys = raw.keys

---Says where a table read from a file was written: the file, the line and the
---column. Use it when a script must report the source line for bad file data.
---A table a script built itself, and anything that is not a table, answer
---`nil`.
---
---```lua
---local weapons = trx.json.read_file("weapons.json5")
---for key, spec in pairs(weapons) do
---  if spec.damage == nil then
---    error(("%s: '%s' says no damage"):format(trx.json.where(spec), key))
---  end
---end
---```
---@param value any A table `trx.json.read_file` gave back.
---@return string? # Where the table was written, or `nil` without file location data.
---@type fun(value: any): string?
M.where = raw.where
