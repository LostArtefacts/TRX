---
title: Migrating levels
order: 3
---

# Migration guide for level builders

## TRX

### Version 1.13 to 1.14

1. **Game files are read only from the game folders**
   TRX no longer reads game files from the `data`, `fmv`, `audio`, `music`
   and `cuts` folders at the top of the TRX folder. Put these files in the
   folder of the game in `games/`. The path tokens `%base_dir%`,
   `%levels_dir%`, `%images_dir%`, `%injections_dir%` and `%scripts_dir%`
   are removed.

   The path tokens `%trx_dir%`, `%games_dir%`, `%mod_dir%`,
   `%base_mod_dir%`, `%mod%`, `%base_mod%` and `%direct_level%` are also
   removed. Name a file by its name, such as `gym.phd`, or by its path in
   the game folder, such as `levels/gym.phd`.

2. **`trx.path.resolve`, `trx.path.resolve_all` and `trx.path.kinds` are
   gone**
   Read a game file with `trx.files`, which takes the path in the tree
   of the game and searches every game of the mod chain.
   - `trx.path.resolve` → `trx.files.read` or `trx.files.exists`
   - `trx.path.resolve_all` → `trx.files.list`
   - `trx.path.kinds` → no replacement
   - `trx.json.read_file` takes the path in the tree too, such as
     `trx.json.read_file("weapons.json5")`

   Before:

   ```lua
   local found = trx.path.resolve("file", "weapons.json5")
   local weapons = found ~= nil and trx.json.read_file(found) or {}
   for _, file in ipairs(trx.path.resolve_all("file", "cfg/presets")) do
     print(file.name)
   end
   ```

   After:

   ```lua
   local weapons = trx.json.read_file("weapons.json5") or {}
   for _, name in ipairs(trx.files.list("cfg/presets") or {}) do
     print(name)
   end
   ```

3. **One tree for every file**
   A game folder in `games/` now holds its files at the same paths as the
   engine. `cfg/` holds `strings*.txt`, `object_combos.json5`,
   `object_families.json5`, `object_links.json5`, `outfits.json5`,
   `poses.json5`, `ui.json5`, `presets/` and `shaders/`. The top of the
   game folder holds `catalog_*.csv`, `weapons.json5`,
   `inv_ring.json5`, `gameflow.json5` and the sound bank. A file of a
   game replaces the file of the same path
   in the `cfg` folder of the TRX folder, and the log says so.

   The kind `common_config` is gone with `trx.path.resolve`. Use
   `trx.files` with the path in the tree.

   Before:

   ```lua
   trx.path.resolve("common_config", "weapons.json5")
   trx.path.resolve_all("common_config", "presets")
   ```

   After:

   ```lua
   trx.files.read("weapons.json5")
   trx.files.list("cfg/presets")
   ```

   Music files stay in `music/` or `audio/`. TRX no longer reads
   `cdaudio.dat` or the shaders from the top of the TRX folder.

4. **Strings come from every game of the chain**
   TRX reads `cfg/strings.txt` and its language variants from each game in
   the chain of a mod, the lowest game first, and the shipped
   `cfg/strings.txt` below them. Before this, a mod read only the game it builds on. A mod
   that copied the strings of the game below it can keep only its own keys.

5. **The Lua folders moved below `lua/`**
   The Lua of the engine sits in `lua/` at the top of the TRX folder.
   TRX no longer reads the old folders.
   - `modules/` → `lua/common/`
   - `scripts/` → `lua/startup/`

   `require("common.name")` reads `lua/common/name.lua` from the TRX
   folder or from any game of the mod chain. `lua/startup/` holds
   the scripts the engine runs at the start, from every game of the
   mod chain. A game keeps its own `scripts/` and `modules/` folders.
   A file in the `lua/` folder of a game replaces the shipped file at the
   same path, a file of the Lua API in `lua/trx/` included.

   For example, `scripts/my_scripts/init.lua` becomes
   `lua/startup/my_scripts/init.lua`.

6. **Where the files live**
   An install with `cfg/` next to the executable that TRX can write to is
   portable: every folder stays in the TRX folder. Any other install,
   such as a package, keeps the files of the player in the XDG folders
   on Linux. The settings go to the configuration folder, and a file in
   it, such as `ui.json5`, replaces the shipped file of the same name in
   `cfg`.
   The `TRX_DIR`, `TRX_CONFIG_DIR`, `TRX_CACHE_DIR`, `TRX_SAVES_DIR`,
   `TRX_SCREENSHOTS_DIR` and `TRX_GAMES_DIR` variables still replace one
   folder each, and the new `TRX_LOG_DIR` replaces the folder of the log.

7. **The path tokens, `trx.path.new` and the directory fields of `trx.path` are gone**
   Scripts reach only the folders of the configuration, the cache, the
   saved games and the screenshots, and make a path by joining a name to
   one of them. `trx.json.write_file` takes such a path, not text. The
   fields name folders in the game tree, `cfg`, `cache`, `saves` and
   `screenshots`, not folders on the disk. `cfg` is the configuration
   folder over the shipped `cfg` folder. `trx.game.screenshot()` takes
   a path in one of these folders, such as `screenshots/title.png`.

   Before:

   ```lua
   trx.game.screenshot("C:/Games/TRX/screenshots/title.png")
   ```

   After:

   ```lua
   trx.game.screenshot("screenshots/title.png")
   ```

   - `trx.path.config_dir` → `trx.path.cfg`
   - `trx.path.cache_dir` → `trx.path.cache`
   - `trx.path.saves_dir` → `trx.path.saves`
   - `trx.path.screenshots_dir` → `trx.path.screenshots`
   - `trx.path.trx_dir` → no replacement
   - `trx.path.games_dir` → no replacement
   - `trx.path.legacy_saves_dir` → no replacement
   - `trx.path.new("%config_dir%/mymod")` → `trx.path.cfg / "mymod"`

8. **The old `<game>/gameflow.json5` check is gone**
   TRX no longer stops at the start for a game folder in the
   configuration folder that holds a `gameflow.json5`. A game is read
   from `games/` only.

9. **Level scripts and music tracks name a file by its game folder path**
   `game.Level.script_path` and `Track:path()` return the path of the
   file in the game folder, such as `scripts/gym.lua` or `music/track02.ogg`,
   in place of a path on the disk. Read the file with `trx.files`.

10. **Saved games are read from the folder of the game only**
    Each game reads its saved games from its own folder in `saves/`,
    such as `saves/tr1`. TRX no longer reads saved games from the top of
    the TRX folder or from the top of the `saves` folder. Move such
    files to the folder of the game.

    Before:

    ```
    save_tr1_00.dat
    saves/save_tr1_00.dat
    ```

    After:

    ```
    saves/tr1/save_tr1_00.dat
    ```

11. **A file in the per-user folder wins**
    When the per-user folder, such as the XDG folders on Linux, and the
    TRX folder next to the executable hold a file at the same path, TRX
    reads the file from the per-user folder.

12. **The file methods of `trx.path.Path` are in `trx.files`**
    A path only names a place. Read, write and list the file it names
    with `trx.files`, which takes a path or its text. A write reaches only
    the folders that the game writes to. `trx.files.list` returns the
    names of the files in a folder as text, without its folders.

    Before:

    ```lua
    local kept = trx.path.cfg / "mymod" / "state.json"
    kept:write_text("{}")
    trx.log.info(kept:read_text())
    ```

    After:

    ```lua
    local kept = trx.path.cfg / "mymod" / "state.json"
    trx.files.write(kept, "{}")
    trx.log.info(trx.files.read(kept))
    ```

    - `Path:read_text()` → `trx.files.read(path)`
    - `Path:write_text(text)` → `trx.files.write(path, text)`
    - `Path:exists()` → `trx.files.exists(path)`
    - `Path:list()` → `trx.files.list(path)`
    - `Path:is_reachable()` → `trx.files.is_writable(path)`

13. **Games are called games, not mods**
    The games in `games/` are called games. The name "mod" is for the
    folders and zip archives in `mods/`.
    - `--mod <id>` → `--game <id>`
    - `/mod {name}` → `/game {name}`
    - `last_played_mod` in the saved settings → `last_played_game`
    - `trx.mod` → `trx.games`
    - `trx.mod.list` → `trx.games.list`
    - `trx.mod.current` → `trx.games.current`
    - `trx.mod.switch` → `trx.games.switch`
    - `trx.mod.can_switch` → `trx.games.can_switch`
    - `trx.mod.Mod` → `trx.games.Game`
    - `trx.mod.Type` → `trx.games.GameType`

14. **Some settings are rules now, and shipped mods set them**
    These settings are gone. A script sets the rule in their place, in
    `on_game_start` or later. A shipped mod sets the rule and gives the
    player its setting. A saved old setting, and a game flow that holds it
    in `enforced_config`, still apply to the setting of the mod. To keep
    players from changing a rule, ship without its mod.

    | Old setting                 | Rule                           | Mod setting                         |
    | ---                         | ---                            | ---                                 |
    | `fix_secrets_killing_music` | `trx.rules.music.layer_secret` | `mods.layered_secret_music.enabled` |
    | `visuals.water_color_mode`  | `trx.rules.water.color`        | `mods.water_colors.preset`          |
    | `visuals.water_color`       | `trx.rules.water.color`        | `mods.water_colors.color`           |

15. **Game strings are plain text files**
    TRX reads the game strings from `cfg/strings.txt` and
    `cfg/strings-<lang>.txt`, with one `key = value` entry on each line.
    TRX no longer reads the old JSON5 strings files. Levels, cutscenes and
    demos are named by their number in the game flow, and a file lists
    only the levels that it changes. Refer to
    [GAME_STRINGS.md](GAME_STRINGS.md).
    - `base_strings.json5` → `cfg/strings.txt`
    - `base_strings-<lang>.json5` → `cfg/strings-<lang>.txt`
    - `games/<id>/strings.json5` → `games/<id>/cfg/strings.txt`
    - `games/<id>/strings-<lang>.json5` → `games/<id>/cfg/strings-<lang>.txt`

    Before:

    ```json5
    {
        "objects": {"key_item_1": {"name": "Silver Key"}},
        "levels": [
            {"title": "Caves"},
            {
                "title": "City of Vilcabamba",
                "objects": {"key_item_1": {"name": "Gold Key"}},
            },
        ],
    }
    ```

    After:

    ```ini
    objects/key_item_1/name = Silver Key

    levels/0/title = Caves

    levels/1/title = City of Vilcabamba
    levels/1/objects/key_item_1/name = Gold Key
    ```

### Version 1.12 to 1.13

1. **`trx.weapons.all` lists the TR4 torch**
   The torch Lara carries in TR4 is a weapon of the kind
   `trx.weapons.Kind.TORCH`. It has no pickup object, no ammunition and no
   draw key, and it never enters the inventory. A script that goes through
   `trx.weapons.all` to hand out or show weapons should leave it out.

2. **TR4 cutscenes leave Lara at the scene's origin**
   When a cutscene ends, Lara now stays at the scene's origin, facing angle
   0, as in the original game. Before this, she went back to the place where
   she stood when the scene started. A script that needs her somewhere else
   must name the place with `trx.cutscenes.set_lara_return`.

3. **End-level triggers count every AI object in TR4**
   The timer of an end-level trigger names the point where Lara starts the
   next level. In TR4, it now counts all of that level's AI objects, in the
   order the level file lists them, as the original game does. Before this,
   it counted only Lara's start positions. A TR4 level that lists other AI
   objects before its start positions needs its timers checked. TR1, TR2 and
   TR3 levels have no AI object list, so their timers still count only the
   `lara_start_pos` items. These games have no slot for `lara_start_pos`, so
   a level must add one to its `cfg/catalog_objects.csv`.

4. **A level keeps its state for Lara's return**
   A level that Lara leaves keeps its items, rooms and `trx.store.level` until
   a `reset_hub` event or a new game. When she comes back, the level is as she
   left it. A script that sets up a starting state in
   `trx.events.on_game_start` should check
   `trx.game.current_level.is_remembered` first, so it does not overwrite the
   kept state.

5. **TR4 has no boat sample names**
   TR4 has no boat, so the TR4 sample catalog no longer names samples 195 and
   197 after it. Sample 197 now has the name the original game gives it, and
   sample 195 has no name:
   - `trx.catalog.samples.rib_moving` → `trx.catalog.samples.electric_arcing_loop`
   - `trx.catalog.samples.rib_idle` → nothing

6. **Allies are registered outside `on_game_start`**
   The kill count in the statistics now leaves allies out only if the level
   script registers them at its top level. A script that calls
   `trx.creatures.add_ally` or `trx.creatures.add_ally_target` inside
   `trx.events.on_game_start` still works in game, but the statistics count
   those allies as enemies. Move the calls out of the handler.

### Version 1.11 to 1.12

1. **`display_time` no longer counts the fades**
   The time a `display_picture` or `loading_screen` event states is the time
   the picture stays on screen, and the fades run on top of it. TR2, TR3 and
   TR4 used to take the fades out of that time, so a picture stayed up for
   less than it asked for. A gameflow that worked around this needs its
   numbers lowered by `fade_in_time` plus `fade_out_time`. A `loading_screen`
   that states no `display_time` now takes two seconds rather than five.

2. **`trx.items.Item:die` takes a table**
   The arguments are named rather than positional:
   - `item:die(true, 254, trx.lara.item)` becomes
     `item:die({ explode = true, flame_variant = 254, sender = trx.lara.item })`
   - `gibs` sets the effects for the flying body parts. It supports `flame`,
     `smoke`, `blast` and `blood`. If it is left out, the parts do not draw
     these effects.

3. **`trx.items.Item:shatter` takes a table**
   The table supports `gibs`, `mesh_bits`, `speed`, `fall_speed`, `damage` and
   `flame_variant`:
   - `item:shatter(5, 254)` becomes
     `item:shatter({ damage = 5, flame_variant = 254 })`

4. **The inventory ring moved to the shipped interface**
   `trx.inventory` now holds only what Lara carries. The ring is drawn by
   the shipped `common.ui.ring` module, which holds its entries:
   - `trx.inventory.declare_ring_item` becomes
     `require("common.ui.ring").declare_item`

5. **`trx.savegame.load` raises an error for an empty slot**
   A script that can name an empty slot must check it with
   `trx.savegame.is_free` first.

6. **The passport is a script**
   The engine no longer draws the passport. The shipped
   `modules/ui/screens/passport` module does, as the
   `trx.ui.Screen.RING_ENTRY` screen of the passport entry. A mod that defines that screen with `override = true` replaces the
   whole menu.

   The module, not the engine, now declares the strings that only the
   passport uses. The strings files still provide their text and translations.

7. **`trx.inventory` and `trx.stats` take a dot**
   Their functions are plain functions, not methods of the inventory Lara
   carries or of the level being played:
   - `trx.inventory:give(object)` becomes `trx.inventory.give(object)`
   - `trx.inventory:icon_of(object)` becomes `trx.inventory.icon_of(object)`
   - `trx.stats:give_secret(1)` becomes `trx.stats.give_secret(1)`

   A `trx.inventory.Inventory` or `trx.stats.Stats` reached through
   `trx.game.Level` still takes a colon.

8. **Drawing hooks moved to the modules that draw**
   The interface and the scene are now drawn through the module that owns
   them, rather than through `trx.events`:
   - `trx.events.on_ui_draw` becomes `trx.ui.on_reserve`
   - `trx.events.on_ui_paint` becomes `trx.ui.on_paint`

   The handlers take the same arguments and return the same listeners.

9. **Fire heads no longer require a timer**
   OG TR3 used a fire head's timer value from its trigger to control how long it
   blew fire for before resetting and looping. This is now a property on the
   object and so the trigger timer returns to having normal effect. Update any
   triggers as required and set the fire head's `blow_time` property value.

10. **The shipped overlay modules moved to `modules/ui/hud`**
    The modules that draw the overlay, the assault course readouts and the
    level captions now sit in `modules/ui/hud`. Require them by their place,
    for example `require("common.ui.hud.overlay")` in place of
    `require("common.overlay")`.

11. **A released widget cannot be used again**
    `trx.ui.Widget:release` ends the widget and every widget under it, and
    returns nothing. A released widget cannot go in a region, a layer or
    another widget, so build a new one instead. A layer that closes releases
    its widgets in the same way. Releasing a widget that another widget or a
    layer holds is an error: release the holder.

12. **`trx.ui.Widget:wakes_on` is gone**
    A widget follows every signal that it reads while it measures, however it
    reads it. Remove the calls.

13. **`trx.ui.regions.fallback` is gone**
    A region draws nothing while no widget in it is visible. A script that
    drew something in that case gives that widget a `visible` signal of its
    own, such as `~bar_visible`, and places it in the region.

14. **`trx.ui.widgets.Row` is gone**
    Build the row as a horizontal `trx.ui.widgets.Stack`: a `Label` of
    `\{button left}`, the widget, and a `Label` of `\{button right}`, each
    arrow in a `trx.ui.widgets.Blank` that blanks it when `left` or `right`
    did not take it.

15. **`h_bars` of `trx.ui.widgets.Resize` is gone**
    A `trx.ui.widgets.Bar` follows the player's bar scale on its own. Give
    `h` a plain height for any other widget.

16. **`trx.signal.Signal:above` is gone**
    Use `trx.signal.Signal:map`: `poison:above(0)` becomes
    `poison:map(function(value) return type(value) == "number" and value > 0 end)`.

17. **`shown` is now `visible`**
    Every widget takes `visible` in place of `shown`, with the same meaning: a
    widget that is not visible keeps no room and leaves no gap.
    - `shown` → `visible`
    - `trx.ui.Widget:is_shown` → `trx.ui.Widget:is_visible`

18. **`hidden` is gone**
    A widget that keeps its room but draws nothing goes in a
    `trx.ui.widgets.Blank`: `Label({ text = t, hidden = h })` becomes
    `Blank({ when = h, child = Label({ text = t }) })`.

19. **`trx.overlay.signals.health_bar_forced` is gone**
    The inventory ring says when it asks for Lara's health bar through the
    signals of the shipped `common.ui.ring` module:
    - `trx.overlay.signals.health_bar_forced` →
      `require("common.ui.ring").signals.health_bar`

20. **Strings that only styled other text are gone**
    The shipped `common.ui.accent` module styles text by what it is:
    `accent.text(name, accent.Role.NAME)` gives the look of an entry's name.
    These strings are gone:
    - `general/inventory_ring/heading_fmt`
    - `general/inventory_ring/object_name_fmt`
    - `general/inventory_ring/item_count_fmt`
    - `general/overlay/item_count_fmt_pc`
    - `general/overlay/item_count_fmt_ps1`
    - `general/stats/assault_best_time_fmt`
    - `general/stats/assault_other_times_fmt`

21. **Text names its colours by their shades**
    The numbered colours of the text markup and `\{dim}` are gone. A colour
    is `#rrggbb` or `#rrggbbaa`, one for a flat colour or two for one that
    grades from the top of a glyph to its bottom, with `pulse` for one that
    brightens and dims. In TR4, a channel of `80` draws a glyph as it is:
    - `\{color 6}` → `\{color #c08040 #401000}` in TR4
    - `\{dim}…\{/dim}` → `\{color #808080}…\{/color}`, or `#404040` in TR4
    The shipped `common.ui.accent` module names the colours each game uses:
    `accent.text(text, accent.Role.DIM)`.

### Version 1.10 to 1.11

1. **The waterfall mist object was renamed**
   The object that emits waterfall mist is `waterfall_mist` in every game,
   leaving the `waterfall` name to TR4's animated waterfall meshes. A script
   naming the old one, and a strings file overriding its name, need updating:
   - `trx.catalog.objects.WATERFALL` is now `trx.catalog.objects.WATERFALL_MIST`
   - the string key `objects/waterfall/name` is now
     `objects/waterfall_mist/name`

2. **A color is a value, not a string**
   Anything that reads a color hands back a `trx.math.Color`, which carries its
   `r`, `g` and `b` channels and the hex text as `hex`. A script comparing one
   with a string needs the text:
   - `trx.config.get("visuals.water_color") == "0080ff"` becomes
     `trx.config.get("visuals.water_color").hex == "0080ff"`

   Writing is unchanged: hex text is still taken, as is a color.

3. **Drop the golden outfits**
   Lara turns to gold in whichever outfit she has on, so the golden outfits are
   gone from `outfits.json5`, and with them:
   - the gold gun map,
   - the braid `gold_offset`,
   - the `BRAID_MODE_TR1_GOLD` mode,
   - the two gold braid extra meshes and their equivalent Lua
     `trx.lara.ExtraMesh` enum members,
   - the `is_reflective` property.

   Remove them from your own file, and from any game flow or `lara_outfit`
   setting that names one; `extra_outfits` no longer takes
   `LS_EXTRA_MIDAS_KILL` either. An outfit says what gold it turns with
   `gold_color`, and the mesh objects the golden ones used are free for outfits
   of your own.

4. **`trx.game.end_level()` is silent**
   The call ends the level without announcing it; the "Level complete!"
   message belongs to the `/endlevel` console command. A script that wants the
   message shown prints it itself.

5. **`trx.game.trx_version` is now a constant**
   The build's own version never changes while the game runs, so it is spelled
   as the constant it is:
   - `trx.game.trx_version` is now `trx.game.TRX_VERSION`

6. **A cutscene is reached by number**
   `trx.cutscenes[30]` is the cutscene itself, and `trx.cutscenes.current`
   hands over one of those rather than a number:
   - `trx.cutscenes.current == 5` becomes
     `trx.cutscenes.current == trx.cutscenes[5]`, or
     `trx.cutscenes.current.num == 5`

   The cutscene events hand one over as well, `on_cutscene_trigger` apart,
   which still names a number because a trigger may name one no scene
   answers to:
   - `trx.events.on_cutscene_start(function(num)` becomes
     `function(cutscene)`, and `num` becomes `cutscene.num`
   - `trx.events.on_cutscene_end` the same, as does the new
     `trx.events.on_cutscene_frame`

   The functions taking a number still work and say what to use instead:
   - `trx.cutscenes.play(5)` becomes `trx.cutscenes[5]:play()`, taking
     `{ fade = false }` where it took `false`
   - `trx.cutscenes.is_played(5)` becomes `trx.cutscenes[5].is_played`
   - `trx.cutscenes.set_played(5, true)` becomes
     `trx.cutscenes[5].is_played = true`

7. **The TR1 moored boat was renamed**
   The boat moored in TR1 is `moored_boat`, leaving the `boat` name to TR2's
   speedboat. A script naming the old one, and a strings file overriding its
   name, need updating:
   - `trx.catalog.objects.MOTOR_BOAT` is now `trx.catalog.objects.MOORED_BOAT`
   - `trx.objects.boat` is now `trx.objects.moored_boat`
   - the string key `objects/boat/name` is now `objects/moored_boat/name`

8. **TR1's grenade pickup was removed**
   No TR1 level places it, so the pickup and its inventory item are gone, and
   so are the TR1 catalog rows that bound them to slots 92 and 107. A script naming either one, and
   a catalog file listing either row, need updating:
   - `trx.catalog.objects.EXPLOSIVE_ITEM` and
     `trx.catalog.objects.EXPLOSIVE_OPTION` no longer exist
   - the slots are free for an object of your own to take

9. **Some objects were renamed**
   The catalog takes an object's name from its C spelling, so the spellings
   that read badly have been fixed. The old name no longer resolves: a
   script, a catalog CSV or a strings file naming one of these needs
   updating, and `trx.catalog.objects.PISTOL_ITEM` is now
   `trx.catalog.objects.PISTOLS_ITEM`.

   | Was                     | Is now                      |
   | ---                     | ---                         |
   | `O_PISTOL_ITEM`         | `O_PISTOLS_ITEM`            |
   | `O_PISTOL_OPTION`       | `O_PISTOLS_OPTION`          |
   | `O_PISTOL_AMMO_ITEM`    | `O_PISTOLS_AMMO_ITEM`       |
   | `O_PISTOL_AMMO_OPTION`  | `O_PISTOLS_AMMO_OPTION`     |
   | `O_MAGNUM_ITEM`         | `O_MAGNUMS_ITEM`            |
   | `O_MAGNUM_OPTION`       | `O_MAGNUMS_OPTION`          |
   | `O_MAGNUM_AMMO_ITEM`    | `O_MAGNUMS_AMMO_ITEM`       |
   | `O_MAGNUM_AMMO_OPTION`  | `O_MAGNUMS_AMMO_OPTION`     |
   | `O_UZI_ITEM`            | `O_UZIS_ITEM`               |
   | `O_UZI_OPTION`          | `O_UZIS_OPTION`             |
   | `O_UZI_AMMO_ITEM`       | `O_UZIS_AMMO_ITEM`          |
   | `O_UZI_AMMO_OPTION`     | `O_UZIS_AMMO_OPTION`        |
   | `O_HARPOON_ITEM`        | `O_HARPOON_GUN_ITEM`        |
   | `O_HARPOON_OPTION`      | `O_HARPOON_GUN_OPTION`      |
   | `O_HARPOON_AMMO_ITEM`   | `O_HARPOON_GUN_AMMO_ITEM`   |
   | `O_HARPOON_AMMO_OPTION` | `O_HARPOON_GUN_AMMO_OPTION` |
   | `O_LEADBAR_ITEM`        | `O_LEAD_BAR_ITEM`           |
   | `O_LEADBAR_OPTION`      | `O_LEAD_BAR_OPTION`         |
   | `O_FLAREBOX_ITEM`       | `O_FLARES_BOX_ITEM`         |
   | `O_FLAREBOX_OPTION`     | `O_FLARES_BOX_OPTION`       |
   | `O_DINO_WARRIOR`        | `O_DINO_MUTANT`             |
   | `O_FISH`                | `O_FISH_MUTANT`             |
   | `O_DETAIL_OPTION`       | `O_GRAPHICS_OPTION`         |
   | `O_CONTROL_OPTION`      | `O_CONTROLS_OPTION`         |
   | `O_GLOBE_SELECT_OPTION` | `O_GLOBE_OPTION`            |
   | `O_PIRAHNAS`            | `O_PIRANHAS`                |
   | `O_PIRAHNA_GFX`         | `O_PIRANHA_GFX`             |
   | `O_SKATEKID`            | `O_SKATE_KID`               |
   | `O_DOOR_TYPE_1`         | `O_DOOR_1`                  |
   | `O_DOOR_TYPE_2`         | `O_DOOR_2`                  |
   | `O_DOOR_TYPE_3`         | `O_DOOR_3`                  |
   | `O_DOOR_TYPE_4`         | `O_DOOR_4`                  |
   | `O_DOOR_TYPE_5`         | `O_DOOR_5`                  |
   | `O_DOOR_TYPE_6`         | `O_DOOR_6`                  |
   | `O_DOOR_TYPE_7`         | `O_DOOR_7`                  |
   | `O_DOOR_TYPE_8`         | `O_DOOR_8`                  |
   | `O_TRAPDOOR_TYPE_1`     | `O_TRAPDOOR_1`              |
   | `O_TRAPDOOR_TYPE_2`     | `O_TRAPDOOR_2`              |
   | `O_TRAPDOOR_TYPE_3`     | `O_TRAPDOOR_3`              |
   | `O_SMASH_OBJECT_1`      | `O_SMASHABLE_1`             |
   | `O_SMASH_OBJECT_2`      | `O_SMASHABLE_2`             |
   | `O_SMASH_OBJECT_3`      | `O_SMASHABLE_3`             |
   | `O_SMASH_OBJECT_4`      | `O_SMASHABLE_4`             |

10. **An object's key is its C spelling without the prefix**
   Object keys now come from the C object name without `O_`, in lower case:
   `O_SHOTGUN_ITEM` is `shotgun_item`. Before this,
   `objects/names.def` declared separate keys. Update strings files, game
   flows and weapon definitions that name an object:
   - the string key `objects/shotgun/name` is now `objects/shotgun_item/name`
   - `"object_id": "pistols"` becomes `"object_id": "pistols_item"`

   | Was                     | Is now                   |
   | ---                     | ---                      |
   | `autos`                 | `autos_item`             |
   | `autos_ammo`            | `autos_ammo_item`        |
   | `binoculars`            | `binoculars_item`        |
   | `compass`               | `compass_option`         |
   | `controls`              | `controls_option`        |
   | `crossbow`              | `crossbow_item`          |
   | `crossbow_ammo`         | `crossbow_ammo_1_item`   |
   | `crowbar`               | `crowbar_item`           |
   | `crystal`               | `save_crystal_option`    |
   | `desert_eagle`          | `desert_eagle_item`      |
   | `desert_eagle_ammo`     | `desert_eagle_ammo_item` |
   | `examine_1`             | `examine_item_1`         |
   | `examine_2`             | `examine_item_2`         |
   | `examine_3`             | `examine_item_3`         |
   | `flare`                 | `flare_item`             |
   | `flares_box`            | `flares_box_item`        |
   | `gamma`                 | `gamma_option`           |
   | `globe`                 | `globe_option`           |
   | `graphics`              | `graphics_option`        |
   | `grenade_launcher`      | `grenade_gun_item`       |
   | `grenade_launcher_ammo` | `grenade_ammo_item`      |
   | `harpoon_gun`           | `harpoon_gun_item`       |
   | `harpoon_gun_ammo`      | `harpoon_gun_ammo_item`  |
   | `key_1`                 | `key_item_1`             |
   | `key_10`                | `key_item_10`            |
   | `key_11`                | `key_item_11`            |
   | `key_12`                | `key_item_12`            |
   | `key_1_combo_1`         | `key_item_1_combo_1`     |
   | `key_1_combo_2`         | `key_item_1_combo_2`     |
   | `key_2`                 | `key_item_2`             |
   | `key_2_combo_1`         | `key_item_2_combo_1`     |
   | `key_2_combo_2`         | `key_item_2_combo_2`     |
   | `key_3`                 | `key_item_3`             |
   | `key_3_combo_1`         | `key_item_3_combo_1`     |
   | `key_3_combo_2`         | `key_item_3_combo_2`     |
   | `key_4`                 | `key_item_4`             |
   | `key_4_combo_1`         | `key_item_4_combo_1`     |
   | `key_4_combo_2`         | `key_item_4_combo_2`     |
   | `key_5`                 | `key_item_5`             |
   | `key_5_combo_1`         | `key_item_5_combo_1`     |
   | `key_5_combo_2`         | `key_item_5_combo_2`     |
   | `key_6`                 | `key_item_6`             |
   | `key_6_combo_1`         | `key_item_6_combo_1`     |
   | `key_6_combo_2`         | `key_item_6_combo_2`     |
   | `key_7`                 | `key_item_7`             |
   | `key_7_combo_1`         | `key_item_7_combo_1`     |
   | `key_7_combo_2`         | `key_item_7_combo_2`     |
   | `key_8`                 | `key_item_8`             |
   | `key_8_combo_1`         | `key_item_8_combo_1`     |
   | `key_8_combo_2`         | `key_item_8_combo_2`     |
   | `key_9`                 | `key_item_9`             |
   | `lara_grenade`          | `lara_grenade_gun`       |
   | `lara_harpoon`          | `lara_harpoon_gun`       |
   | `lara_rocket`           | `lara_rocket_gun`        |
   | `large_medipack`        | `large_medipack_item`    |
   | `lasersight`            | `lasersight_item`        |
   | `lead_bar`              | `lead_bar_item`          |
   | `m16`                   | `m16_item`               |
   | `m16_ammo`              | `m16_ammo_item`          |
   | `magnums`               | `magnums_item`           |
   | `magnums_ammo`          | `magnums_ammo_item`      |
   | `mp5`                   | `mp5_item`               |
   | `mp5_ammo`              | `mp5_ammo_item`          |
   | `passport`              | `passport_option`        |
   | `pda`                   | `pda_option`             |
   | `photo`                 | `photo_option`           |
   | `pickup_1`              | `pickup_item_1`          |
   | `pickup_1_combo_1`      | `pickup_item_1_combo_1`  |
   | `pickup_1_combo_2`      | `pickup_item_1_combo_2`  |
   | `pickup_2`              | `pickup_item_2`          |
   | `pickup_2_combo_1`      | `pickup_item_2_combo_1`  |
   | `pickup_2_combo_2`      | `pickup_item_2_combo_2`  |
   | `pickup_3`              | `pickup_item_3`          |
   | `pickup_3_combo_1`      | `pickup_item_3_combo_1`  |
   | `pickup_3_combo_2`      | `pickup_item_3_combo_2`  |
   | `pickup_4`              | `pickup_item_4`          |
   | `pickup_4_combo_1`      | `pickup_item_4_combo_1`  |
   | `pickup_4_combo_2`      | `pickup_item_4_combo_2`  |
   | `pirahnas`              | `piranhas`               |
   | `pistols`               | `pistols_item`           |
   | `pistols_ammo`          | `pistols_ammo_item`      |
   | `puzzle_1`              | `puzzle_item_1`          |
   | `puzzle_10`             | `puzzle_item_10`         |
   | `puzzle_11`             | `puzzle_item_11`         |
   | `puzzle_12`             | `puzzle_item_12`         |
   | `puzzle_1_combo_1`      | `puzzle_item_1_combo_1`  |
   | `puzzle_1_combo_2`      | `puzzle_item_1_combo_2`  |
   | `puzzle_2`              | `puzzle_item_2`          |
   | `puzzle_2_combo_1`      | `puzzle_item_2_combo_1`  |
   | `puzzle_2_combo_2`      | `puzzle_item_2_combo_2`  |
   | `puzzle_3`              | `puzzle_item_3`          |
   | `puzzle_3_combo_1`      | `puzzle_item_3_combo_1`  |
   | `puzzle_3_combo_2`      | `puzzle_item_3_combo_2`  |
   | `puzzle_4`              | `puzzle_item_4`          |
   | `puzzle_4_combo_1`      | `puzzle_item_4_combo_1`  |
   | `puzzle_4_combo_2`      | `puzzle_item_4_combo_2`  |
   | `puzzle_5`              | `puzzle_item_5`          |
   | `puzzle_5_combo_1`      | `puzzle_item_5_combo_1`  |
   | `puzzle_5_combo_2`      | `puzzle_item_5_combo_2`  |
   | `puzzle_6`              | `puzzle_item_6`          |
   | `puzzle_6_combo_1`      | `puzzle_item_6_combo_1`  |
   | `puzzle_6_combo_2`      | `puzzle_item_6_combo_2`  |
   | `puzzle_7`              | `puzzle_item_7`          |
   | `puzzle_7_combo_1`      | `puzzle_item_7_combo_1`  |
   | `puzzle_7_combo_2`      | `puzzle_item_7_combo_2`  |
   | `puzzle_8`              | `puzzle_item_8`          |
   | `puzzle_8_combo_1`      | `puzzle_item_8_combo_1`  |
   | `puzzle_8_combo_2`      | `puzzle_item_8_combo_2`  |
   | `puzzle_9`              | `puzzle_item_9`          |
   | `quest_1`               | `quest_item_1`           |
   | `quest_2`               | `quest_item_2`           |
   | `quest_3`               | `quest_item_3`           |
   | `quest_4`               | `quest_item_4`           |
   | `quest_5`               | `quest_item_5`           |
   | `quest_6`               | `quest_item_6`           |
   | `revolver`              | `revolver_item`          |
   | `revolver_ammo`         | `revolver_ammo_item`     |
   | `rocket_launcher`       | `rocket_gun_item`        |
   | `rocket_launcher_ammo`  | `rocket_ammo_item`       |
   | `save_crystal`          | `save_crystal_item`      |
   | `scion`                 | `scion_item_1`           |
   | `shotgun`               | `shotgun_item`           |
   | `shotgun_ammo`          | `shotgun_ammo_item`      |
   | `small_medipack`        | `small_medipack_item`    |
   | `snake`                 | `cobra`                  |
   | `sound`                 | `sound_option`           |
   | `stopwatch`             | `stopwatch_option`       |
   | `uzis`                  | `uzis_item`              |
   | `uzis_ammo`             | `uzis_ammo_item`         |
   | `waterskin_1`           | `waterskin_1_empty`      |
   | `waterskin_2`           | `waterskin_2_empty`      |

11. **An object's names are one string**
   A strings file now gives an object one `name` string. Put `|` between the
   name the game shows and the names the console accepts:

   ```json5
   "objects": {
       "large_medipack_item": {
           "name": "Large Medipack|Big Medipack",
       },
   }
   ```

   The names live as the game string `objects/<key>/name`, so
   `trx.locale.get("objects/large_medipack_item/name")` reads them. An object
   can also name another object with a reference such as
   `$objects/key_item_1`. It then reads that object's fields, including
   `name` and `description`, and follows level-specific names.

   `object.names` still returns a list. Inventory options reference the items
   they show, so `object.default_names` is empty for those options.

12. **Weapon, outfit and mesh names drop their C prefix**
   The names for weapons, weapon types, extra meshes, braid modes and extra
   outfit states now come from the C constant without its prefix, in lower
   case, the same way an object key does. Before this, a builder wrote
   `LGT_SHOTGUN` in one file and `shotgun_item` in the next. Update
   `weapons.json5` and `outfits.json5`:

   | Field                            | Was                    | Is now         |
   | ---                              | ---                    | ---            |
   | a weapon, and a `gun_maps` entry | `LGT_SHOTGUN`          | `shotgun`      |
   | `type`                           | `WEAPON_TYPE_RIFLE`    | `rifle`        |
   | `extra_meshes`                   | `EXTRA_MESH_OAR`       | `oar`          |
   | a braid `mode`                   | `BRAID_MODE_TR1_FULL`  | `tr1_full`     |
   | `extra_outfits`                  | `LS_EXTRA_TREX_KILL`   | `trex_kill`    |

   `extra_mesh_positions` takes the same names as `extra_meshes`.

   A name that is not recognized is reported where the file is read, except in
   `gun_maps`, where an entry the engine does not know is skipped.

13. **`-`, `:` and `_` name the same value**
   Anywhere a name is read, `-`, `:` and `_` are the same separator, so
   `software-renderer` and `software_renderer` name one value, as do `4:3`
   and `4_3`. A settings file needs no updating, and still keeps its own
   spelling until 1.15, so a file written then still loads here.

   A script does. A setting's value now reaches Lua with `_`, so a comparison
   against the old spelling no longer matches and reports nothing:
   - `trx.config.get("ui.enemy_healthbar_show_mode") == "boss-only"` becomes
     `== "boss_only"`

   The values a setting lists, and its default, read back the same way.

14. **A catalog file names identities by their key**
   The catalog CSVs, and the shipped files that name an object, a sample or a
   music track, now use the key rather than the C spelling: `O_LARA` is
   `lara`, `SFX_LARA_NO` is `lara_no`, and the same holds for Lara states,
   Lara animations and item actions.

   ```
   0,   lara
   2,   lara_no
   ```

   A file of your own needs no change. The C spelling still loads, and the
   game reports each catalog file that uses it in `trx.log`. It stops loading
   in 1.15, so move your files before then.

15. **The weapons file defines each game's weapons**
   The file now lists the weapons in the game and the routines each weapon
   uses. A weapon not listed in the file is not in the game.

   A file written for an earlier version keeps its numbers. It no longer gets
   these values from the engine: what each weapon fires, what cheats give it,
   whether Lara starts with it, and the names used to save its ammunition. Copy
   those keys from
   the shipped `weapons.json5` of the game you are building on.

   The file also groups related values, and the old spelling no longer loads.
   See [Weapons](WEAPONS.md) for the new layout:
   - `gun_object`, `ammo_object` and `anim_object` are `objects.pickup`,
     `objects.ammo` and `objects.anim`
   - `aim_speed`, `shot_accuracy` and the three sets of angles are `aim.speed`,
     `aim.accuracy`, `aim.lock`, `aim.left` and `aim.right`
   - `flash_*`, `glow_*`, `muzzle_*`, `smoke_*`, `shell_*`, `stow_*`, `save_*`
     and `cheat_*` are the `flash`, `glow`, `muzzle`, `smoke`, `shell`, `stow`,
     `save` and `cheat` groups
   - `sample_num` is `sound.fire`, `equip_anim_idx` is `anim.equip`, and `type`
     is `kind`

   The game reports a value with the wrong type and stops reading the file.

16. **End-level trigger parameters now have meaning**
   In OG TR1-3, assigning a parameter to end-level triggers served no purpose;
   the gameflow always dictated the level sequencing. 1.11 introduces basic
   support for hubs, allowing triggers to dictate which level comes next. Legacy
   levels that use these parameters incorrectly will need to be amended and
   recompiled; using parameter 0 is recommended to allow the gameflow sequencing
   to take precedence.

### Version 1.9 to 1.10

The Lua API was rewritten, and most of what it breaks is a rename. Run your
scripts with `trx.api.strict()` turned on and fix what it reports, then read
"Changed behavior" below - those are the changes that leave a script running
and doing something else.

#### Game flow and level data

1. **Name Lua scripts after what they belong to**
   A game flow no longer declares its scripts; both the global `main_script`
   key and each level's `script` key were removed. A level loading `wall.tr2`
   runs `scripts/wall.lua` in its own game's directory, so rename any script
   whose name does not already match its level. What `main_script` pointed at
   goes in `scripts/_game.lua`, which the game runs as it starts.

   A game that extends another looks in its own directory alone, and brings
   its own copy of any level script it wants. One that ships no `_game.lua`
   runs its base game's.

2. **Update Lara's outfit definitions**
   The `braid` entries became arrays, to support up to two, and a
   `joints_object` can be given for TR4/5 outfits. Update `outfits.json5`
   against the shipped file and the [outfits documentation](OUTFITS.md).

3. **Update weapon definitions**
   The ammunition keys in `weapons.json5` were renamed to say what they count.
   A shot is one pull of the trigger, which for the shotgun spends six rounds;
   the flare counts a flare where a weapon counts a shot. The old names are
   still read, so a file that keeps them goes on working.
   - `initial_qty` is now `initial_shots`
   - `pickup_qty` is now `box_shots`
   - `inventory_qty` is now `box_label_qty`

   `ammo.pickup_qty_alt` is ignored. It only applied to flares in Japanese NG,
   which is no longer a game mode, and a flare box now always gives
   `ammo.pickup_qty` flares.

4. **Update game flows that anchor Bacon Lara**
   The `setup_bacon_lara` sequence event was removed. The anchor room is an
   `anchor_room` object property now, which a level editor can set on the
   object or on a single item, and a script can set in `on_game_start`:
   ```lua
   trx.objects.bacon_lara.properties.anchor_room = 10
   ```
   At its default of -1, the room Bacon Lara is placed in is the anchor. Refer
   to the Atlantis level in the default game flow.

5. **Update TR3 artefact pickups and plinth scions**
   The glow color and rotation speed of TR3 artefacts are Lua properties now
   rather than hardcoded, and an `O_SCION_ITEM_1` pickup needs a pickup mode
   of `PLINTH_SCION` to invoke Lara's extra animation. Refer to the OG Lua
   scripts.

#### Renamed

Mechanical, one for one:

| 1.9                            | 1.10                      |
| ------------------------------ | ------------------------- |
| `trx.items.fn.get()`           | `trx.items.get()`         |
| `trx.rooms.fn.get()`           | `trx.rooms.get()`         |
| `trx.rooms.fn.Room`            | `trx.rooms.Room`          |
| `trx.rooms.fn.FlipStatus`      | `trx.rooms.FlipStatus`    |
| `trx.rooms.fn.flip()`          | `trx.rooms.flip()`        |
| `trx.rooms.fn.flip_effect()`   | `trx.rooms.flip_effect()` |
| `room.idx`                     | `room.num`                |
| `item.index`                   | `item.num`                |
| `item.anim`                    | `item.anim_num`           |
| `item.frame`                   | `item.frame_num`          |
| `level.name`                   | `level.title`             |
| `trx.lara.mesh.hand_r`         | `trx.lara.Mesh.HAND_R`    |
| `trx.lara.extra_mesh.oar`      | `trx.lara.ExtraMesh.OAR`  |
| `trx.pickup.Mode.X`            | `trx.items.PickupMode.X`  |
| `trx.console.log.LogLevel`     | `trx.log.LogLevel`        |
| `trx.music.get_track()`        | `trx.music.current_track` |
| `trx.music.get_looped_track()` | `trx.music.looped_track`  |
| `trx.music.available_tracks()` | `trx.music.tracks`        |

The `fn` namespaces are gone: index the module directly, `trx.items[16]`,
`trx.items["lara"]`, `trx.rooms[14]`. The mesh tables became declared enums,
so every name in them is upper case, not the two shown above alone.

Handler arguments now say what kind of number they carry: `on_room_change`
takes `old_room_num` and `new_room_num`, `on_flyby_end` takes `sequence_num`,
the `on_cutscene_*` handlers take `cutscene_num`, `trx.savegame`'s slot
argument is `slot_num` and `trx.inventory`'s object argument is `object_id`.
They are positional, so this only matters to a script's own documentation.

#### Removed

| 1.9                                     | Use instead                              |
| --------------------------------------- | ---------------------------------------- |
| `item.idx`                              | the handle itself                        |
| `item.flags`                            | `trigger_mask`, `is_reversed`, `is_triggered`, `is_killed`, `is_one_shot` |
| `item.status`, `items.Status`           | the boolean fields - see below            |
| `trx.items.find()`, `trx.items.first()` | `trx.items.query`, `:of_object()` and `:in_room()`, then `:matches()` or `:first()` |
| `trx.game.settings.play_any_level = true` | `trx.config.override("flow.play_any_level", true)` |
| `trx.pickup`                            | `trx.items.PickupMode`                   |
| `trx.events.EventType`, hook `._type`   | nothing; the nine hooks are the whole API |
| `trx.music.play_track()`                | `trx.music.play()`                       |
| `trx.music.is_available(id)`            | `trx.music.tracks[id] ~= nil`            |
| `trx.sound.is_available(id)`            | `trx.sound.samples[id] ~= nil`           |
| `before_level_file`, `after_level_file`, `before_item_setup`, `after_item_setup`, `after_level_state` | `on_game_start` - see below |

#### Changed behavior

The first four change what a script does without raising. The rest report
themselves.

1. **Items and rooms count from 0**
   The numbering matches what level editors show: `trx.items[13]` is
   `trx.items[12]` now, and `trx.rooms[15]` is `trx.rooms[14]`.
   `item.room_num`, `camera.room_num`, `camera.target_room_num` and
   `find_valid_pos`'s room argument follow, and
   `for i = 1, #trx.items do local item = trx.items[i]` becomes
   `for num, item in pairs(trx.items) do`. `on_pickup` always counted from 0,
   so drop the `item_num + 1` that bridged the gap.

2. **`trx.config.get()` returns the option's own type**
   `trx.config.get("flow.cheat_keys") == "true"` is false whatever the setting
   holds; test the value itself. Colors and enums are still strings. `set()`
   still writes to the player's settings and keeps the change - use the new
   `override()` and `restore()` for what a level wants only while it runs.

3. **`trx.lara.extra_anim` is a boolean**
   It says whether a scripted animation is driving Lara, where it used to be
   the relative animation number of `O_LARA_EXTRA`, or `-1`. `~= -1` is now
   always true. The number itself is `trx.lara.item.anim_num`.

4. **`max_hit_points` carries `hit_points` with it**
   Writing it moves the item's current hit points by the same difference, so
   the companion write is no longer needed.

5. **Handles are opaque, compare by identity, and go stale**
   An item or room handle is no longer a `{ idx = ... }` table and cannot
   carry keys of your own; pass the handle where you passed the index.
   `trx.items[0] == trx.items[0]` is true now, where every lookup used to hand
   back a fresh table. A handle to a killed item, or any room handle after a
   level change, raises `stale ITEM handle` rather than addressing whatever
   took the slot - guard one held across time with `:is_valid()`.

6. **`item.status` became separate boolean fields**

   | `status` in 1.9             | 1.10                                     |
   | --------------------------- | ---------------------------------------- |
   | `ACTIVE`, running           | `is_simulated`, started by `activate()`   |
   | `ACTIVE`, targetable enemy  | `is_in_play`; `is_targetable` for auto-aim |
   | `INVISIBLE`                 | `not is_visible`                          |
   | `DEACTIVATED`               | `is_finished`                             |

   `is_present` is new: in the world at all, linked in its room. The item
   query narrows on each - `simulated`, `present`, `visible`, `finished`,
   `in_play`, `alive`, `targetable`.

7. **`on_game_start` replaces the level lifecycle events**
   It is the one moment a level script gets before play: the level file is
   loaded, its items are set up, savegame state has been applied, and nothing
   has been drawn. A handler moves across as it stands, and an object property
   no longer has to be written before its item is initialised, which is what
   the earlier moments were for.
   ```lua
   trx.events.on_game_start(function(is_save)
     trx.items[65].properties.range = { x = 14, y = 6, z = 14 }
   end)
   ```
   It fires for cutscene and demo levels too, and the title screen has
   `on_title_start`. The level is `trx.game.current_level` rather than a
   number handed to the handler.

8. **`trx.game.levels` leaves out the gym**
   Where a game flow has one, every entry has shifted down by one and the last
   level - previously unreachable - is in the list. Drop any offset that
   stepped over the gym; it is `trx.game.gym` and `trx.game.play_gym()`. The
   same holds for `trx.game.cutscenes`, `trx.game.demos` and their `play_`
   functions. Every field on a level is read-only.

9. **Music and sound take a catalog id**
   `trx.music.play`, `trx.sound.play` and `trx.sound.stop` take a
   `trx.catalog.music` or `trx.catalog.samples` value, which maps to the right
   track or sample per game, rather than the level's own slot. Reach a slot
   through its handle - `trx.music.tracks[slot]:play()`,
   `trx.sound.samples[slot]:play()` - and both `play` functions hand back the
   stream they started. `trx.sound.stop_all` is unchanged.

10. **These raise where they used to pass**

    | Call                              | Why                                |
    | --------------------------------- | ---------------------------------- |
    | `item.hit_points = 99999`         | truncated to the field's width     |
    | `room.wind = 1`, `room.cold = nil` | room flags take booleans only     |
    | writing an out-of-range room      | did nothing                        |
    | `trx.rooms["5"]`                  | index with a number                |
    | `trx.console.log("a", "b")`       | format the message yourself        |
    | `item.object_id = ...`            | spawn the type you want instead    |
    | writing to an enum or catalog     | broke every later lookup           |
    | `{ x = , y = }`                   | a position needs all three         |

11. **These read differently**
    - An unset room flag is `false`, not `nil`, so
      `if room.underwater == nil` no longer detects a dry room
    - `trx.objects[id]` is `nil` for an id the game does not have, where it
      used to hand back an object that answered to nothing
    - An enum answers to a constant's name in any case, and `pairs()` over one
      yields the constants alone
    - `trx.events.detach` takes the `Listener` an attach handed back, not a
      number; `listener.id` is the number

### Version 1.8 to 1.9

1. **Update Lara pushblock animations**
   Lara's pushblock animations (non-continuous) are now split to line up with
   the length of the animations of the blocks themselves. Ensure to update
   `catalog_lara_anims.csv` and either `lara_animations.bin` or the Lara object
   in your level WADs.

2. **Update Lara's outfit definitions and samples**
   The `footstep_sample_id` SFX reference was removed from Lara's outfit
   definitions and replaced with an `is_barefoot` flag. Update `outfits.json5`
   and `catalog_samples.csv` accordingly - refer to OG shipped assets.

3. **Update game mode selection config option**
   `enable_game_modes` (boolean) was changed to `game_modes_policy`, with the
   options being `never`, `always` and `on-completion`. Update the gameflow if
   this setting is enforced.

4. **Update O_SPARKS_GFX sprites**
   The `O_SPARKS_GFX` sprites from TR3 were combined with TR4. Download the TR3X
   assets file from https://lostartefacts.dev/pub/tr3-assets.zip, or use the
   shipped `sparks_gfx.bin` injection.

### Version 1.7 to 1.8

1. **Update Assault Course Lua stats access**:
   The separate `trx.assault_stats` module has been merged into
   `trx.assault.stats`.
   - Before: `trx.assault_stats.add_record(30.0)`
   - After: `trx.assault.stats.add_record(30.0)`

2. **TR3 sparks object was renamed**:
   In `cfg/catalog_objects.csv`, update the following object name:
    - `O_EXPLOSION_1` → `O_SPARKS_GFX`

3. **Update fish/piranha setup**:
   Fish and piranha objects no longer require a timer field to be set in
   triggers, and instead their swim range needs to be defined in Lua. Refer to
   the OG TR3 level scripts for reference.
   The `O_EXPLOSION_1` sprite sequence is no longer used for these objects. Use
   `fish_sprites.bin` for TR3 levels, or define `O_PIRAHNA_GFX` and
   `O_TROPICAL_FISH_GFX` in your level WAD. The TRX assets WAD for TR3 contains
   the default setup.

4. **Update bat emitter sprites**:
   The `O_EXPLOSION_1` sprite sequence is no longer used for bat emitters. Use
   `bat_sprites.bin` for TR3 levels, or define `O_BAT_GFX` in your level WAD.
   The TRX assets WAD for TR3 contains the default setup.

5. **Update Cobra setup**:
   Cobras in level sequence 9 and above are no longer hard-coded to have a small
   attack, forget and alert radius. Use Lua to specify this setup if required.

6. **Update quest item end-level handling**:
   TR3's quest items will no longer end the level by default when picked up. Use
   Lua or regular pickup triggers instead; refer to the OG TR3 level scripts for
   reference.

7. **Update side flame emitters**:
   `O_FLAME_EMITTER_SIDE` instances will no longer have a hard-coded 4 second
   interval in level sequence 7; all instances will default to 2 seconds. Refer
   to the Madubu Gorge Lua script to alter the interval.

8. **Update spikes sound effects**:
   Animated spikes in TR3 are no longer hard-coded to play specific sound
   effects in levels 5 and 7 only. Regular animation commands can be used
   instead to play in any level.

9. **Update AI Patrol 1**:
   Levels with sequence 14 and 15 are no longer hard-coded to retain
   `O_AI_PATROL_1` items where an enemy should have the AI bits set but also use
   the item as a pathing target. Instead, place two `O_AI_PATROL_1` items in the
   same position to retain behaviour.

10. **Vehicles and heavy triggers**:
   All vehicle types except for the mounted gun can now activate heavy triggers.
   This is configurable per object and item in Lua, and the setting is enabled
   by default. Disable the option in cases where this may interfere with
   triggers intended for other heavy activators e.g. pushblocks. This is not
   configurable for the mine cart, which still relies on Lara striking switches.

11. **Replace `cold_water` with room flags**:
   The `cold_water` game-flow property has been removed. Use room flags instead:
   - `damaging` controls Lara's exposure meter.
   - `cold` controls Lara's visible breath.

   You can set these flags from Lua:
   - `trx.rooms[room_num].damaging = true`
   - `trx.rooms[room_num].cold = true`

12. **Replace disposable animating objects**:
   `O_DISPOSABLE_ANIMATING_1…10` have been removed. Use
   `O_ANIMATING_EXT_1…10` instead, and set the `kill_on_trigger` item property
   to `true` when you want the old disposable behavior.

### Version 1.6 to 1.7

1. **Update Lua item maximum HP access**:
   The direct `item.max_hit_points` Lua field has been removed. Use item
   properties instead:
   - Before: `item.max_hit_points = 20`
   - After: `item.properties.max_hit_points = 20`

### Version 1.5 to 1.6

1. **TR1 and TR2 blood catalog names were renamed**:
    In `cfg/catalog_objects.csv`, update old symbols to the new names:
    - `O_BLOOD_1` → `O_BLOOD`

    This also affects catalog-derived Lua names (`trx.catalog.objects`):
    - `blood_1` → `blood`

2. **Update weapon ammo quantities**:
   In `weapons.json5`, the old `pickup_qty` and `pickup_qty_alt` fields have
   been reorganized under a new nested `ammo` object. This lets weapon pickups
   grant a different amount of ammo than their matching ammo pickups.

   To match the previous setup:

   1. Open `weapons.json5`.
   2. For each weapon entry:
      - Create a nested `ammo` object if it doesn't already exist.
      - Move the value from `pickup_qty` into both `ammo.initial_qty` and
        `ammo.pickup_qty` fields.
      - Fill `ammo.inventory_qty` field.
   3. If the weapon had a `pickup_qty_alt` field (e.g. flares):
      - Move that value into `ammo.pickup_qty_alt`.
   4. Remove the old `pickup_qty` and `pickup_qty_alt` fields.

3. **TR1 Atlantean catalog names were changed**:
   In `cfg/catalog_objects.csv`, update old symbols to the new names:
    - `O_WARRIOR_1` → `O_ATLANTEAN_WINGED`
    - `O_WARRIOR_2` → `O_ATLANTEAN_SHOOTER`
    - `O_WARRIOR_3` → `O_ATLANTEAN_GROUND`

    This also affects catalog-derived Lua names (`trx.catalog.objects`):
    - `warrior_1` → `atlantean_winged`
    - `warrior_2` → `atlantean_shooter`
    - `warrior_3` → `atlantean_ground`

### Version 1.4 to 1.5

1. **Update TR2 detonator box**
   Dynamic light output when using the detonator is no longer hard-coded and now
   uses animation commands. The updated OG asset is available to download 
   [here](INJECTIONS.md#builder-workflow-keep-the-codebincode-or-bake-into-your-wad).

### Version 1.3 to 1.4

1. **Update strings file structure**
   The flat string section has been replaced with nested root sections.
   Please see shipped string files or documentation for details.

### Version 1.2 to 1.3

1. **TR1 missile catalog names were renamed**:
    In `cfg/catalog_objects.csv`, update old missile symbols to the new names:
    - `O_MISSILE_1` → `O_NATLA_GUN`
    - `O_MISSILE_2` → `O_MISSILE_ATLANTEAN_SHARD`
    - `O_MISSILE_3` → `O_MISSILE_ATLANTEAN_BOMB`
    - `O_MISSILE_4` and `O_MISSILE_5` are no longer used and should be removed.

    This also affects catalog-derived Lua names (`trx.catalog.objects`):
    - `missile_1` → `natla_gun`
    - `missile_2` → `missile_atlantean_shard`
    - `missile_3` → `missile_atlantean_bomb`

2. **TR2 breakable window catalog names were renamed**:
    In `cfg/catalog_objects.csv`, update old breakable windows to the new names:
    - `O_WINDOW_1` → `O_SMASH_OBJECT_1`
    - `O_WINDOW_2` → `O_SMASH_OBJECT_2`

    This also affects catalog-derived Lua names (`trx.catalog.objects`):
    - `window_1` → `smash_object_1`
    - `window_2` → `smash_object_2`

3. **Flooding flip effect sound ID was changed**:
    In `cfg/catalog_samples.csv`, add an alias for `SFX_FLOOD`:
    - TR1: `81, SFX_FLOOD`
    - TR2: `79, SFX_FLOOD`

### Version 1.1 to 1.2

1. **Lara skin system**:  
    Lara's outfit must now be defined using additional skin objects, along with
    game-flow and JSON setup. Refer to [outfits documentation](OUTFITS.md).

2. **Lua event name cleanup**:  
    The following events got new names:
    - `on_level_init` → `before_level_file`
    - `on_level_start` → `after_level_file`
    - `on_level_load` → `after_level_state`
    - `on_control` → `before_control`
    - `on_control_post` → `after_control`

3. **Lua objects catalog name cleanup**:  
    All keys in `trx.catalog.objects` had their `O_` prefix removed and were
    converted to lowercase.  
    Before: `trx.catalog.objects.O_BANDIT_1`  
    After: `trx.catalog.objects.bandit_1`

4. **Savegame file pattern rename**:  
    Replace `savegame_fmt_bson` with `savegame_file_fmt` in game flow files.
    The old `savegame_fmt_bson` key is still accepted but logs a warning and is
    scheduled for removal in TRX 1.5.

5. **Legacy savegame pattern removed**:  
    Remove the `savegame_fmt_legacy` key from game flow files.

### Version 1.0 to 1.1

1. **Ally and ally target behavior moved to Lua**:  
    Monks being allies and bandits being enemies who will target allies is no
    longer hardcoded and instead must be defined in Lua. Refer to the game flow
    and linked script files of the original levels for reference.

## TR1X

### Version 4.15 to TRX 1.0

1. **Game flow options moved to the config module**:
    Certain settings are no longer part of the game flow spec and instead
    became hidden player settings. To change them, put them in the
    `enforced_config` section. List of the affected settings:
    - `demo_delay`
    - `enable_killer_pushblocks`

2. **Lara shotgun animation**: 
   Lara now uses the TR2+ approach of a separate shotgun mesh on her back. You
   must use the `lara_guns.bin` injection or otherwise refer to 
   https://github.com/LostArtefacts/TRXInjectionTool/blob/main/docs/ASSETS.md

3. **Lara extra animations**: 
   Lara now uses the TR2+ approach of having defined state changes for extra
   animations (scion pickups, Midas touch etc). You must use the `lara_extra.bin`
   injection or otherwise refer to 
   https://github.com/LostArtefacts/TRXInjectionTool/blob/main/docs/ASSETS.md

### Version 4.13 to 4.14

1. **Update file paths**  
   - Move and rename the `cfg/TR1X_gameflow.json5` file to `cfg/tr1/gameflow.json5`.
   - Move and rename the `cfg/TR1X_strings*.json5` files to `cfg/tr1/strings*.json5`.
   - Move and rename the `cfg/TRX_common_strings*.json5` files to `cfg/base_strings*.json5`.
   - Remove leftover `TR1X_strings_ub.json5`.

    This is how the directory should look:
    ```
    .
    └── cfg
        ├── base_strings.json5
        ├── base_strings-pl.json5 (in case you want to provide translation files)
        ├── base_strings-….json5 (in case you want to provide translation files)
        ├── tr1
        │   ├── gameflow.json5
        │   ├── strings.json5
        │   ├── strings-pl.json5 (in case you want to provide translation files)
        │   └── strings-….json5 (in case you want to provide translation files)
        └── poses.json5
    ```

### Version 4.9 to 4.10

1. **Update fog configuration**  
    If you wish to force your fog settings on player:
    - Rename `draw_distance_fade` to `fog_start`
    - Rename `draw_distance_max` to `fog_end`

    If you wish to give the player agency to change the fog:
    - Remove `draw_distance_fade` and `draw_distance_max`

### Version 4.7 to 4.8

1. **Rename basic keys**  
   - Replace `file` key with `path` for every level.
   - Replace `music` key with `music_track` for every level.

2. **Update level enumeration structure**:
   - The `"type": "title"` property is no longer supported. Instead, the title
     level needs to be placed in the top-level `"title"` key.
   - The `"type": "cutscene"` property is no longer supported. Instead, the
     cutscenes need to be placed in the top-level `"cutscenes"` array.
   - All FMVs need to be placed in its own top-level `"fmvs"` array.

3. **Update individual level sequences**  
   - `start_game` should be removed.
   - `exit_to_cine` should be removed.
   - `exit_to_level` should be replaced with `level_complete`. No parameter needed.
   - `display_picture` no longer takes a `picture_path` argument and instead just takes a `path`.
   - `loading_screen` no longer takes a `picture_path` argument and instead just takes a `path`.
   - `level_stats` no longer takes a `level_id` argument.
   - `total_stats` no longer takes a `picture_path` argument and instead takes a `background_path`.
   - `play_fmv` no longer takes a `fmv_path` argument and instead takes a `fmv_id`.
   - `play_synced_audio` is renamed to `play_music` and takes a `music_track` argument rather than `audio_id`.

4. **Update strings**  
   The game strings are now placed in a separate file, `TR1X_strings.json5` in
   preparation to eventually support internationalization. Elements such as
   item titles or item names need to be configured entirely in the new file, so
   all `"strings"` keys can be safely removed from the game flow. Refer to
   [game strings documentation](GAME_STRINGS.md) for more details.



## TR2X

### Version 1.5 to TRX 1.0

1. **Game flow options moved to the config module**:
    Certain settings are no longer part of the game flow spec and instead
    became hidden player settings. To change them, put them in the
    `enforced_config` section. List of the affected settings:
    - `lockout_option_ring`
    - `load_save_disabled`
    - `play_any_level`
    - `demo_delay`
    - `cheat_keys`
    - `enable_killer_pushblocks`

2. **Removed game flow settings**
    The following game flow features were removed and are no longer available:
    - `cmd_init`
    - `cmd_title`
    - `cmd_death_in_demo`
    - `cmd_death_in_game`
    - `cmd_demo_end`
    - `cmd_demo_interrupt`
    - `single_level`
    - `is_demo_version`

3. **Lara extra animations**: 
   Lara's extra animations have been combined with TR1. You must use the
   `lara_extra.bin` injection or otherwise refer to 
   https://github.com/LostArtefacts/TRXInjectionTool/blob/main/docs/ASSETS.md

4. **Secret track**:
   The setting `secret_track` is no longer present – the engine will always
   play `MX_SECRET` track. To change its slot, please refer to the
   `catalog_music.csv` file.

### Version 1.3 to 1.4

1. **Update file paths**  
   - Move and rename the `cfg/TR2X_gameflow.json5` file to `cfg/tr2/gameflow.json5`.
   - Move and rename the `cfg/TR2X_strings*.json5` files to `cfg/tr2/strings*.json5`.
   - Move and rename the `cfg/TRX_common_strings*.json5` files to `cfg/base_strings*.json5`.
   - Remove leftover `TR2X_strings_ub.json5`.

    This is how the directory should look:
    ```
    .
    └── cfg
        ├── base_strings.json5
        ├── base_strings-pl.json5 (in case you want to provide translation files)
        ├── base_strings-….json5 (in case you want to provide translation files)
        ├── tr2
        │   ├── gameflow.json5
        │   ├── strings.json5
        │   ├── strings-pl.json5 (in case you want to provide translation files)
        │   └── strings-….json5 (in case you want to provide translation files)
        └── poses.json5
    ```

### Version 1.2 to 1.3

1. **Rename objects**
    - Replace `"detonator_1"` with `"gong"`.
    - Replace `"detonator_2"` with `"detonator_box"`.

2. **Re-add pistols**  
   Pistols are no longer added automatically to a level that follows one in
   which Lara previously lost her weapons. A game flow entry to re-add pistols
   will be required - refer to the Diving Area level in the default game flow.

3. **Bears, wolves and ice warriors**  
   If you wish to use the bear, wolf or ice warrior (monk with no shadow) from
   The Golden Mask while still being able to use big spiders, small spiders and
   other monks, use the following object slots.
    - Bear: slot 265
    - Wolf: slot 266
    - Ice warrior: slot 267

4. **Disabling gym**
    The option `gym_enabled` is no longer available. If you need to remove the
    access to Lara's Home, please either remove the relevant level from the
    game flow (this may break existing saves), or change its type to `"dummy"`
    to get it ignored (this will work with existing saves).

### Version 1.0.2 to 1.1

1. **Update first level inventory allocation**  
   The first level no longer hard-codes the shotgun, flare and small/large medi
   pack allocations. To continue to have Lara start with these items, refer to
   the shipped game flow file's `Great Wall` sequences, specifically the
   `give_item` entries.
