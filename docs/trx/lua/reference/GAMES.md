---
title: Games
order: 30
---

<!--
  GENERATED FILE - do not edit.
  Regenerate with: tools/lint/gen/lua_docs
  The public API is declared next to its implementation, in
  data/trx/ship/lua/trx/games.lua. Edit it there.
-->

## <a id="games" name="games"></a>Games module

The games the build can run, and which one is loaded.

### Properties

- <a id="games.list" name="games.list"></a>**`trx.games.list`** (a list of [trx.games.Game](#games.Game)). The games the build can run, counted from one. *(read-only)*
- <a id="games.current" name="games.current"></a>**`trx.games.current`** ([trx.games.Game](#games.Game)). The loaded game. *(read-only)*

### Enums

- <a id="games.GameType" name="games.GameType"></a>[lua]`trx.games.GameType`

    What kind of game it is.

    - `trx.games.GameType.BASE_GAME`  
        The base game.
    - `trx.games.GameType.EXPANSION_PACK`  
        An expansion pack.
    - `trx.games.GameType.MISC`  
        A miscellaneous game.
    - `trx.games.GameType.DIRECT_LEVEL`  
        A single level loaded on its own.
    - `trx.games.GameType.CUSTOM`  
        A custom game.

### Structures

- <a id="games.Game" name="games.Game"></a>[lua]`trx.games.Game`

    A game the game can run. Everything on it is read-only.

    Handles are live references: if the underlying object is destroyed,
    using the handle raises an error rather than silently reading an
    unrelated one.

    Properties:
    - <a id="games.Game.base_game" name="games.Game.base_game"></a>**`base_game`**: string. The game this one builds on, or `nil` if it stands alone. *(read-only)*
    - <a id="games.Game.can_switch" name="games.Game.can_switch"></a>**`can_switch`**: boolean. Whether [`trx.games.switch`](#games.switch) accepts the game. A single level loaded on its own is valid, but is not a game to switch to. *(read-only)*
    - <a id="games.Game.engine_version" name="games.Game.engine_version"></a>**`engine_version`**: integer. Which Tomb Raider the game runs on. *(read-only)*
    - <a id="games.Game.is_available" name="games.Game.is_available"></a>**`is_available`**: boolean. Whether the game's files are present. *(read-only)*
    - <a id="games.Game.is_valid" name="games.Game.is_valid"></a>**`is_valid`**: boolean. Whether the game can be loaded. *(read-only)*
    - <a id="games.Game.name" name="games.Game.name"></a>**`name`**: string. The game's identifier, as [`trx.games.switch`](#games.switch) takes it. *(read-only)*
    - <a id="games.Game.title" name="games.Game.title"></a>**`title`**: string. The game's name, as shown to the player. *(read-only)*
    - <a id="games.Game.type" name="games.Game.type"></a>**`type`**: [trx.games.GameType](#games.GameType). What kind of game it is. *(read-only)*

### Functions

- <a id="games.can_switch" name="games.can_switch"></a>[lua]`trx.games.can_switch(game)`  
  Whether the game can restart into a game.

  Incompatible and current games cannot be switched to.

  Parameters:
  - <a id="games.can_switch.game" name="games.can_switch.game"></a>**`game`** (any). A [`trx.games.Game`](#games.Game) or a game name.

  Returns: boolean. Whether the game can be switched to.

- <a id="games.switch" name="games.switch"></a>[lua]`trx.games.switch(game)`  
  Restarts the game into another game. The switch happens once the game flow
  picks it up, not on the call.

  Parameters:
  - <a id="games.switch.game" name="games.switch.game"></a>**`game`** (any). A [`trx.games.Game`](#games.Game) or a game name.

  Returns: boolean. Whether the game can be switched to. `false` leaves the game where it is.

  Example:
  ```lua
  trx.games.switch("arabian-nights")
  ```
