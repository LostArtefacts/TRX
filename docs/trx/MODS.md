# Mods

A mod is a folder or a zip file in `mods/`, with a `mod.txt` at its root.
TRX reads `mods/` in the TRX directory and in the data folder of the player,
beside `games/`. When both hold a mod with the same id, TRX uses the mod of
the player, leaves out the other one, and the log gives a warning. This is so
even when `game()` limits the mod of the player to another game. In one
`mods/` folder, TRX uses the mod whose name comes later when uppercase letters
sort before lowercase ones, so `my_mod` wins over `My Mod`. A folder wins over
a zip file of the same name, so an unpacked copy of a mod wins over its zip.

A mod puts its files over the files of the games. A file in a mod replaces
the file at the same path in the game, such as a level, a picture or a
`cfg/` file, and a new file adds to the game. Mods go in name order, and a
later mod replaces the files of an earlier one.

TRX ships three mods: `bfg`, `layered_secret_music` and `water_colors`. To
keep players from changing a rule that a shipped mod exposes, ship the game
without that mod.

## Folder layout

```
mods/
└── my_mod/
    ├── mod.txt
    ├── cfg/
    │   ├── strings.txt
    │   └── strings-de.txt
    ├── lua/
    │   └── startup/
    │       └── init.lua
    └── ...
```

The name of the folder or zip file is the id of the mod, in lowercase and with
an underscore for each character that is not a letter or a digit.
`mods/My Mod.zip` has the id `my_mod`. Settings keys and strings keys use
this id.

## mod.txt

`mod.txt` holds one call per line. An empty `mod.txt` is correct: the mod
then applies to every game.

| Call        | Effect                                                         |
|-------------|----------------------------------------------------------------|
| `game(tr1)` | Limits the mod to the game named. Give one call for each game. |
| `setting(tab=sound_misc, after=audio.enable_music_in_menu, old=old_key)` | Places the mod switch on a settings tab, below a setting, and names the key that an older release saved the setting under. All keys are optional. |
| `setting(switch=no)` | Gives the mod no switch. The mod then applies while it is installed and has the mods it requires. |
| `requires(outfits)` | Applies the mod only while each mod named applies. TRX turns each name into an id in the same way as the name of a mod folder. |
| `hidden()` | Gives the mod no switch, as `setting(switch=no)` does, and keeps its name out of the settings. See below. |

Lines that start with `#` are comments. TRX ignores a call that it does not
know, so that a mod for a later version of TRX still loads.

## The mod switch

Each mod has one switch in the gameplay settings, with the key
`mods.<id>.enabled`. The switch is on by default. When the player switches
a mod off, TRX does not load its files, scripts or strings at the next
start.

The switch sits in the mods tab of the gameplay settings. A `setting()` call
in `mod.txt` moves it to another tab, below the setting that `after` names.
The switch goes to the end of the tab where `after` is missing or names no
setting of that tab. When the settings file has no value for the switch, the
value of the `old` key at the root of the file is used. A game flow that holds
the `old` key in `enforced_config` keeps the switch on that value, and cannot
hold the switch under its own name. It works in `mod.txt` and not in a script,
because the switch shows while the mod is off and a script of the mod does
not run then.

A mod with `setting(switch=no)` in `mod.txt` has no switch. The mod then
applies while it is installed and has the mods it requires, and the settings
show nothing for it.
Such a mod can still declare its own options.

A mod with `requires(...)` in `mod.txt` applies only while each mod it names
applies. `trx.mods.Reason` lists why a mod does not apply. A named mod that
`game()` limits to another game does not count, so a mod can require mods of
every game. When a required mod does not apply, the mod does not apply, and
the log and the description of its switch name the mod it needs, unless that
mod is hidden.
`trx.mods.Mod.missing` gives the same id to a script, and
`trx.mods.Mod.missing_reason` says why that mod does not apply. A mod that is
switched off names the mod it needs too, so that its switch warns before the
next start.

The player sees no switch for a hidden mod. Where the missing mod is hidden
and lacks a mod itself, the description and `trx.mods.Mod.missing` name that
mod instead. The description of a switch and `trx.mods.Mod.reason_text` never
name a hidden mod. A hidden mod leaves out a `setting()` call that places its
switch, and the log gives a warning.

The switch of a mod that fails to mount, fails at a startup script or is in a
cycle says so in its description. `trx.mods.Mod.reason_text` gives the same
sentence to a script. The console lists each mod without a switch that does
not apply or whose startup scripts stopped, and why, hidden mods included.

A mod mounts after the mods it requires, so its files override theirs and
its scripts run after theirs. The other mods keep their name order. The
settings and `trx.mods.list` keep the mods in name order. A mod that
requires itself does not apply, and neither does any mod of a cycle of mods
that require each other. The log says so, and a mod that requires one of
them does not apply either.

A game flow can set the switch with `"mods.<id>.enabled"` in its
`enforced_config`. The value then wins over the settings file, and the player
cannot change the switch. The entry does nothing while the mod is not present.

## Strings

A mod keeps its game strings in `cfg/strings.txt`, and the translations in
`cfg/strings-<lang>.txt`, in the same format as the strings of a game. Refer
to [GAME_STRINGS.md](GAME_STRINGS.md). The strings of a mod add to the
strings of the game.

The title and the description of the mod switch are strings of the mod:

```ini
settings/mods.my_mod.enabled/title = My mod
settings/mods.my_mod.enabled/description = Adds a new weapon.
```

A mod with no title shows its id in the settings.

## Scripts

TRX runs each script in `lua/startup/` of a mod after the startup scripts of
the engine and of the game. The script receives its mod as its one argument,
as a [`trx.mods.Mod`](lua/reference/MODS.md).

When a startup script of a mod fails, the log gives the error, and the
remaining scripts of that mod do not run. The files of the mod stay in use, and
what the earlier scripts of the mod set up stays in place, such as event
handlers and options. `trx.mods.Mod.script_failed` then gives `true`. The
scripts of the other mods still run. A failed startup script of the engine or
of the game stops the game.

A mod shares values with other mods through
`trx.mods.Mod.exports`. `trx.events.on_startup_end` happens once every startup
script and the game script have run, so a handler of it finds the exports of
every mod filled. A mod that is switched off runs no scripts, so nothing fills
its exports; check for the export itself.

```lua
local mod = ...
mod.exports.greet = function(name)
  trx.log.info("hello, " .. name)
end

trx.events.on_startup_end(function()
  local other = trx.mods.get("other_mod")
  if other ~= nil and other.exports.greet ~= nil then
    other.exports.greet("Lara")
  end
end)
```

The scripts of a mod run after the scripts of the mods it requires. When a
startup script of a mod fails, the remaining scripts of every mod that requires
it do not run either. The files of those mods stay in use.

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
