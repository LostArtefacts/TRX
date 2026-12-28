# Mods

A mod is a folder or a zip file in `mods/`, with a `mod.txt` at its root.
TRX reads `mods/` in the TRX directory and in the data folder of the player,
beside `games/`. When both hold a mod of the same name, the mod of the player
wins.

A mod puts its files over the files of the games. A file in a mod replaces
the file at the same path in the game, such as a level, a picture or a
`cfg/` file, and a new file adds to the game. Mods go in name order, and a
later mod replaces the files of an earlier one.

TRX ships the `bfg` mod.

## Folder layout

```
mods/
└── my_mod/
    ├── mod.txt
    ├── strings.json5
    ├── strings-de.json5
    ├── lua/
    │   └── startup/
    │       └── init.lua
    └── ...
```

The name of the folder or zip file, in lowercase, is the id of the mod.
`mods/My Mod.zip` has the id `my_mod`. Settings keys and strings keys use
this id.

## mod.txt

`mod.txt` holds one call per line. An empty `mod.txt` is correct: the mod
then applies to every game.

| Call        | Effect                                                         |
|-------------|----------------------------------------------------------------|
| `game(tr1)` | Limits the mod to the game named. Give one call for each game. |

Lines that start with `#` are comments. TRX ignores a call that it does not
know, so that a mod for a later version of TRX still loads.

## The mod switch

Each mod has one switch in the gameplay settings, with the key
`mods.<id>.enabled`. The switch is on by default. When the player switches
a mod off, TRX does not load its files, scripts or strings at the next
start.

## Strings

A mod keeps its game strings in `strings.json5`, and the translations in
`strings-<lang>.json5`, in the same format as the strings of a game. Refer
to [GAME_STRINGS.md](GAME_STRINGS.md). The strings of a mod add to the
strings of the game.

The title and the description of the mod switch are strings of the mod:

```json5
{
    "settings": {
        "mods.my_mod.enabled": {
            "title": "My mod",
            "description": "Adds a new weapon.",
        },
    },
}
```

A mod with no title shows its id in the settings.

## Scripts

TRX runs each script in `lua/startup/` of a mod after the startup scripts of
the engine and of the game. The script receives its mod as its one argument,
as a [`trx.mods.Mod`](lua/reference/MODS.md).

## Options

A mod declares its own options with `trx.config.declare`, with a key of the
form `mods.<id>.<name>`. A row with `after = "mods.<id>.enabled"` in its
`ui` field shows the option below the mod switch. The title and the description of the option are
the strings `settings/mods.<id>.<name>/title` and `description`.

```lua
local mod = ...

trx.config.declare({
  key = "mods.my_mod.loud",
  kind = "boolean",
  default = true,
  ui = { tab = "gameplay_mods", after = "mods.my_mod.enabled" },
})

if trx.config.get("mods.my_mod.loud") then
  trx.log.info(mod.name .. " is loud")
end
```

An option exists only while its mod is on.
