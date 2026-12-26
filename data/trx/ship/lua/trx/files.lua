local raw = trxc.files
local h = require("trx.internal.helpers")

---@class (partial) trx
---@field files trx.files

---Reads and writes the files of the game as the engine sees them. A name such
---as `cfg/presets/classic.json5` stands for one file, whichever folder
---supplies it: a mod's own copy first, then each game below it, down to the
---base game. A folder holds the files of every one of them. Names use `/`, are
---relative, and do not hold `..`. Each function also takes a `trx.path.Path`.
---
---Scripts write only below the folders that the game writes to:
---`trx.path.cfg`, `trx.path.cache`, `trx.path.saves` and
---`trx.path.screenshots`.
---@trx.module 45 Files
---@class (exact) trx.files
local M = h.module("files")

-- Returns the text of a trx.path.Path, and anything else as it is, so that the
-- engine raises for a value that is no path.
local function text_of(path)
  if type(path) == "table" then
    return tostring(path)
  end
  return path
end

---Tells whether a file is there.
---
---```lua
---if trx.files.exists("weapons.json5") then
---  trx.log.info("the game has its own weapons")
---end
---```
---@param path trx.path.Path|string The file, such as `weapons.json5`. <!--noref: weapons.json5-->
---@return boolean # True if some folder of the game has the file.
function M.exists(path)
  return raw.exists(text_of(path))
end

---Reads a file as text.
---
---```lua
---local text = trx.files.read("cfg/ui.json5")
---```
---@param path trx.path.Path|string The file, such as `cfg/ui.json5`. <!--noref: cfg/ui.json5-->
---@return string? # The text, or `nil` where there is no such file.
function M.read(path)
  return raw.read(text_of(path))
end

---Lists the files in a folder, in name order. The folder holds the files of
---every place that has it, so a mod adds files to it rather than replacing it.
---A name that several places hold is listed once.
---
---```lua
---for _, name in ipairs(trx.files.list("cfg/presets")) do
---  trx.log.info(name)
---end
---```
---@param path trx.path.Path|string The folder, such as `cfg/presets`. <!--noref: cfg/presets-->
---@return string[]? # The file names, or `nil` where there is no such folder.
function M.list(path)
  return raw.list(text_of(path))
end

---Writes text into a file, making the folders it sits in and writing over a
---file that is there. Raises where the game does not write to the folder.
---
---```lua
---trx.files.write(trx.path.cfg / "mymod" / "state.json", "{}")
---```
---@param path trx.path.Path|string The file, such as `config/mymod/state.json`. <!--noref: config/mymod/state.json-->
---@param text string What to write.
function M.write(path, text)
  raw.write(text_of(path), text)
end

---Tells whether `trx.files.write` can write the file, which is so only below
---the folders that the game writes to.
---
---```lua
---assert(trx.files.is_writable(trx.path.cfg / "mymod" / "state.json"))
---```
---@param path trx.path.Path|string The file, such as `config/mymod/state.json`. <!--noref: config/mymod/state.json-->
---@return boolean # True if a write can reach the file.
function M.is_writable(path)
  return raw.is_writable(text_of(path))
end
