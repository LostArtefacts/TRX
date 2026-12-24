---
title: Files
order: 45
---

<!--
  GENERATED FILE - do not edit.
  Regenerate with: tools/lint/gen/lua_docs
  The public API is declared next to its implementation, in
  data/trx/ship/lua/trx/files.lua. Edit it there.
-->

## <a id="files" name="files"></a>Files module

Reads and writes the files of the game as the engine sees them. A name such
as `cfg/presets/classic.json5` stands for one file, whichever folder
supplies it: a mod's own copy first, then each game below it, down to the
base game. A folder holds the files of every one of them. Names use `/`, are
relative, and do not hold `..`. Each function also takes a [`trx.path.Path`](PATH.md#path.Path).

Scripts write only below the folders that the game writes to:
[`trx.path.cfg`](PATH.md#path.cfg), [`trx.path.cache`](PATH.md#path.cache), [`trx.path.saves`](PATH.md#path.saves) and
[`trx.path.screenshots`](PATH.md#path.screenshots).

### Functions

- <a id="files.exists" name="files.exists"></a>[lua]`trx.files.exists(path)`  
  Tells whether a file is there.

  Parameters:
  - <a id="files.exists.path" name="files.exists.path"></a>**`path`** ([trx.path.Path](PATH.md#path.Path) or string). The file, such as `weapons.json5`.

  Returns: boolean. True if some folder of the game has the file.

  Example:
  ```lua
  if trx.files.exists("weapons.json5") then
    trx.log.info("the game has its own weapons")
  end
  ```

- <a id="files.read" name="files.read"></a>[lua]`trx.files.read(path)`  
  Reads a file as text.

  Parameters:
  - <a id="files.read.path" name="files.read.path"></a>**`path`** ([trx.path.Path](PATH.md#path.Path) or string). The file, such as `cfg/ui.json5`.

  Returns: string or `nil`. The text, or `nil` where there is no such file.

  Example:
  ```lua
  local text = trx.files.read("cfg/ui.json5")
  ```

- <a id="files.list" name="files.list"></a>[lua]`trx.files.list(path)`  
  Lists the files in a folder, in name order. The folder holds the files of
  every place that has it, so a mod adds files to it rather than replacing it.
  A name that several places hold is listed once.

  Parameters:
  - <a id="files.list.path" name="files.list.path"></a>**`path`** ([trx.path.Path](PATH.md#path.Path) or string). The folder, such as `cfg/presets`.

  Returns: a list of string or `nil`. The file names, or `nil` where there is no such folder.

  Example:
  ```lua
  for _, name in ipairs(trx.files.list("cfg/presets")) do
    trx.log.info(name)
  end
  ```

- <a id="files.write" name="files.write"></a>[lua]`trx.files.write(path, text)`  
  Writes text into a file, making the folders it sits in and writing over a
  file that is there. Raises where the game does not write to the folder.

  Parameters:
  - <a id="files.write.path" name="files.write.path"></a>**`path`** ([trx.path.Path](PATH.md#path.Path) or string). The file, such as `config/mymod/state.json`.
  - <a id="files.write.text" name="files.write.text"></a>**`text`** (string). What to write.

  Example:
  ```lua
  trx.files.write(trx.path.cfg / "mymod" / "state.json", "{}")
  ```

- <a id="files.is_writable" name="files.is_writable"></a>[lua]`trx.files.is_writable(path)`  
  Tells whether [`trx.files.write`](#files.write) can write the file, which is so only below
  the folders that the game writes to.

  Parameters:
  - <a id="files.is_writable.path" name="files.is_writable.path"></a>**`path`** ([trx.path.Path](PATH.md#path.Path) or string). The file, such as `config/mymod/state.json`.

  Returns: boolean. True if a write can reach the file.

  Example:
  ```lua
  assert(trx.files.is_writable(trx.path.cfg / "mymod" / "state.json"))
  ```
