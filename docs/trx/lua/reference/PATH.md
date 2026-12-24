---
title: Paths
order: 35
---

<!--
  GENERATED FILE - do not edit.
  Regenerate with: tools/lint/gen/lua_docs
  The public API is declared next to its implementation, in
  data/trx/ship/lua/trx/path.lua. Edit it there.
-->

## <a id="path" name="path"></a>Paths module

Paths in the game tree for Lua scripts. A path is a value rather than text,
so joining one uses `/` and its parts are properties. [`trx.files`](FILES.md#files) reads and
writes the file that a path names.

### Properties

- <a id="path.cfg" name="path.cfg"></a>**`trx.path.cfg`** ([trx.path.Path](#path.Path)). The directory of the settings, which also holds
  files a script keeps. A file that the player puts in it replaces the
  shipped file of the same name. *(read-only)*
- <a id="path.cache" name="path.cache"></a>**`trx.path.cache`** ([trx.path.Path](#path.Path)). The directory for files the game can make again. *(read-only)*
- <a id="path.saves" name="path.saves"></a>**`trx.path.saves`** ([trx.path.Path](#path.Path)). The directory of the saved games. *(read-only)*
- <a id="path.screenshots" name="path.screenshots"></a>**`trx.path.screenshots`** ([trx.path.Path](#path.Path)). The directory of the screenshots. *(read-only)*

### Structures

- <a id="path.Path" name="path.Path"></a>[lua]`trx.path.Path`

    A path in the game tree. Joining one with `/` appends a child segment, and
    its parts are available as properties.

    A path only points to a location. It does not say whether a file is present
    until [`trx.files.exists`](FILES.md#files.exists) checks it.

    Properties:
    - <a id="path.Path.name" name="path.Path.name"></a>**`name`**: string. The final component of the path, with its extension. *(read-only)*
    - <a id="path.Path.parent" name="path.Path.parent"></a>**`parent`**: [trx.path.Path](#path.Path). The directory the path sits in. *(read-only)*
    - <a id="path.Path.stem" name="path.Path.stem"></a>**`stem`**: string. The final component of the path, without its extension. *(read-only)*
    - <a id="path.Path.suffix" name="path.Path.suffix"></a>**`suffix`**: string. The extension at the end of the final component, leading `.` and all, or the empty string where there is none. *(read-only)*

    Operators:
    - **`path .. path`**. A path joins text as itself, whichever side of the `..` it is on.
    - **`path / path`**. Appends a child segment, as `cfg / "mymod" / "state.json"`. A path on the right that starts with `/` replaces the left side.
    - **`path == path`**. Two paths are equal when their text is equal.
    - **`tostring(path)`**. The path as the text the engine would open.
