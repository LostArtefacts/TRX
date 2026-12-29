---
title: Game strings
order: 4
---

# Game Strings

## Overview

This document describes how to use and translate the TRX game strings. Game
strings let level builders customize built-in object and level names in custom
levels, and translators translate the entire game (including UI) into other
languages. The strings files are plain text, one entry on each line, and
support a layering mechanism for overrides.

## Audiences

This document serves two main audiences:

- **Level builders**: Customize object names, level titles, and UI strings for
  custom levels and custom games.
- **Translators**: Translate the full game text (gameplay, UI, and menus) into
  different languages.

## Quick‑start example

```ini
# Override only the key_item_1 pickup in Level 2
levels/2/title = City of Vilcabamba
levels/2/objects/key_item_1/name = Gold Key
```

## File format

Each line holds one entry: a key, an equals sign, and the text.

```ini
# A line that starts with # is a comment.
general/stats/time_taken = Time Taken
objects/puzzle_item_1/description = One line.\nThe next line.\fThe next page.
general/overlay/debug_animation = "Animation: "
```

- The key is the text before the first `=`, and the text is everything after
  it. TRX removes the spaces at the start and end of both.
- Blank lines and lines that start with `#` are skipped.
- In the text, `\n` makes a new line, `\f` makes a new page, and `\\` makes a
  backslash. Other backslashes stay as they are, such as the one in the
  `\{review}` marker.
- To keep spaces at the start or end of the text, put the text in double
  quotes.
- Save the file as UTF-8.

## Layering and Override Mechanism

TRX reads the strings file `cfg/strings.txt` from each layer of the game data.
Later layers override earlier ones, allowing expansion packs, custom games and
mods to selectively override base text. The load order is:

1. `cfg/strings.txt` — Common defaults for all games.
2. `games/tr1/cfg/strings.txt` — Base strings for the main game.
3. `games/tr1-ub/cfg/strings.txt` — Overrides for the Unfinished Business
   expansion pack (or other expansion packs/custom games).

   Depending on which game you run, the third layer may vary:
   - `games/tr1-ub/cfg/strings.txt` for the Unfinished Business expansion pack
   - `games/tr2-gm/cfg/strings.txt` for the Golden Mask TR2 expansion pack
   - `games/tr1-demo-pc/cfg/strings.txt` for the PC TR1 demo
   - `games/tr*-level/cfg/strings.txt` for the -l/--level command line switch
4. `mods/<mod-id>/cfg/strings.txt` — Strings of each enabled mod.

A game that builds on a game that itself builds on another game reads the
strings file of every game in the chain, the lowest game first. Level entries
come only from the game that runs, because the levels of another game in the
chain have different numbers.

For example, if the same key exists in both `cfg/strings.txt` and
`games/tr1/cfg/strings.txt`, the value in `games/tr1/cfg/strings.txt` takes
precedence.

Each layer can also have a variant translated to other languages - see
[this section](./GAME_STRINGS.md#translating-each-layer).

## Keys

<table>
  <tr valign="top" align="left">
    <th>Key</th>
    <th>Scope / Description</th>
  </tr>

  <tr valign="top">
    <td><code>extends</code></td>
    <td>
      Fallback to another language code for missing entries. For dialects
      (e.g., "fr-ca"), specify <code>extends = fr</code> to inherit missing
      entries from the parent language. A language with no parent falls back
      to English.
    </td>
  </tr>

  <tr valign="top">
    <td><code>language_name</code></td>
    <td>
      The display name of the language (e.g., "English", "Français") shown in
      the language selection UI. Define it only in the common file,
      <code>cfg/strings.txt</code> or its translation.
    </td>
  </tr>

  <tr valign="top">
    <td><code>general/&lt;group&gt;/&lt;key&gt;</code></td>
    <td>General gameplay, UI, and menu strings.</td>
  </tr>

  <tr valign="top">
    <td><code>console/&lt;group&gt;/&lt;key&gt;</code></td>
    <td>Developer-console labels, help text, and command messages.</td>
  </tr>

  <tr valign="top">
    <td>
      <code>settings/&lt;option&gt;/title</code><br>
      <code>settings/&lt;option&gt;/description</code>
    </td>
    <td>Localized setting labels and descriptions, keyed by option path.</td>
  </tr>

  <tr valign="top">
    <td><code>enums/&lt;ENUM_TYPE&gt;/&lt;ENUM_VALUE&gt;</code></td>
    <td>Static enum labels.</td>
  </tr>

  <tr valign="top">
    <td><code>dynamic/enums/&lt;domain&gt;/&lt;value&gt;</code></td>
    <td>Runtime dynamic-enum labels.</td>
  </tr>

  <tr valign="top">
    <td>
      <code>objects/&lt;id&gt;/name</code><br>
      <code>objects/&lt;id&gt;/description</code>
    </td>
    <td>
      Object-related strings. See
      <a href="#object-entry-fields">object entry fields</a>.
    </td>
  </tr>

  <tr valign="top">
    <td><code>levels/&lt;number&gt;/title</code></td>
    <td>
      The title of the level with that number in the game flow file. Levels
      are zero-indexed.
    </td>
  </tr>

  <tr valign="top">
    <td><code>levels/&lt;number&gt;/hub_title</code></td>
    <td>
      Names the hub that the level starts: the level that a
      <code>reset_hub</code> event names. The statistics screen of the hub
      shows it as its title, and shows a generic title where the hub has no
      name.
    </td>
  </tr>

  <tr valign="top">
    <td>
      <code>levels/&lt;number&gt;/objects/…</code><br>
      <code>levels/&lt;number&gt;/general/…</code><br>
      <code>levels/&lt;number&gt;/console/…</code>
    </td>
    <td>
      Overrides for one level. If a level does not override a string, the
      global key is used next. If the global key is not defined either, the
      internal default value shipped with the engine is used.
    </td>
  </tr>

  <tr valign="top">
    <td>
      <code>cutscenes/&lt;number&gt;/…</code><br>
      <code>demos/&lt;number&gt;/…</code>
    </td>
    <td>
      The same as <code>levels</code>, for the cutscenes and demos of the
      game flow file.
    </td>
  </tr>
</table>

A file lists only the levels that it changes. A level number that the game
flow does not have is reported in the log and skipped.

### Objects that stand for other objects

An object entry can name another object instead of holding its own fields:

```ini
objects/key_item_1/name = Gold Key
objects/key_option_1 = $objects/key_item_1
```

The object reads fields from the object it names, including `name` and
`description`. A level that renames that object renames the reference too.
This keeps an inventory option in step with the item it shows. Reference
entries hold no text, so translation files do not need them.

### Object entry fields <a name="object-entry-fields"></a>

<table>
  <tr valign="top" align="left">
    <th>Field</th>
    <th>Description</th>
  </tr>

  <tr valign="top">
    <td><code>name</code></td>
    <td>
      Renames any object, including key items and pickups. Use one name, or
      separate the displayed name from console aliases with <code>|</code>.
      Inventory objects use the first name. Commands such as <code>/tp</code>
      and <code>/give</code> also accept the aliases.
    </td>
  </tr>

  <tr valign="top">
    <td><code>description</code></td>
    <td>
      Defines longer text for key and puzzle items. Use <code>\n</code> for
      new lines and <code>\f</code> for page breaks. Empty text suppresses the
      examine text UI.
    </td>
  </tr>
</table>

> [!NOTE]
> The `extends` key refers to another language code, not a file path. When
> present in the common strings layer, the manager will first load the parent
> language (and any further `extends` chains), then apply the current file's
> overrides. Cyclic `extends` chains are detected and will emit a warning
> rather than infinite recursion.

## Common Object IDs and names

| Ground key       | Inventory key      | Object ID (TR1) | Object ID (TR2) | Object ID (TR3) |
|------------------|--------------------|-----------------|-----------------|-----------------|
| `key_item_1`     | `key_option_1`     | 129 and 133     | 193 and 197     | 224 and 228     |
| `key_item_2`     | `key_option_2`     | 130 and 134     | 194 and 198     | 225 and 229     |
| `key_item_3`     | `key_option_3`     | 131 and 135     | 195 and 199     | 226 and 230     |
| `key_item_4`     | `key_option_4`     | 132 and 136     | 196 and 200     | 227 and 231     |
| `pickup_item_1`  | `pickup_option_1`  | 141 and 148     | 205 and 207     | 236 and 238     |
| `pickup_item_2`  | `pickup_option_2`  | 142 and 149     | 206 and 208     | 237 and 239     |
| `puzzle_item_1`  | `puzzle_option_1`  | 110 and 114     | 174 and 178     | 205 and 209     |
| `puzzle_item_2`  | `puzzle_option_2`  | 111 and 115     | 175 and 179     | 206 and 210     |
| `puzzle_item_3`  | `puzzle_option_3`  | 112 and 116     | 176 and 180     | 207 and 211     |
| `puzzle_item_4`  | `puzzle_option_4`  | 113 and 117     | 177 and 181     | 208 and 212     |
| `quest_item_1`   | `quest_option_1`   | -               | -               | 240 and 244     |
| `quest_item_2`   | `quest_option_2`   | -               | -               | 241 and 245     |
| `quest_item_3`   | `quest_option_3`   | -               | -               | 242 and 246     |
| `quest_item_4`   | `quest_option_4`   | -               | -               | 243 and 247     |
| `secret_1`       | -                  | -               | 190             | -               |
| `secret_2`       | -                  | -               | 191             | -               |
| `secret_3`       | -                  | -               | 192             | -               |

> [!NOTE]
> Nearly all pickup items exist in two forms, as early games differentiate
> between a sprite displayed on the ground and a 3D object depicted in the
> inventory ring. Each form has its own key, and the inventory one references
> the ground one, so renaming the ground key renames both. Secrets are a
> notable exception, as they never appear in the inventory ring in the
> original game.

## Translation Workflow

### Translating each layer <a name="translating-each-layer"></a>

To provide localized translations, place language-specific overrides alongside
each strings file using the naming pattern `strings-<lang>.txt`. Translation
files must live in the same directory as their base. For example, to add
French translations:

```text
cfg/strings-fr.txt                       # common strings
games/tr1/cfg/strings-fr.txt             # TR1 base game strings
games/tr1-demo-pc/cfg/strings-fr.txt     # TR1 demo overrides
games/tr1-level/cfg/strings-fr.txt       # TR1 custom-level pack overrides
games/tr1-ub/cfg/strings-fr.txt          # TR1: Unfinished Business overrides
games/tr2/cfg/strings-fr.txt             # TR2 base game strings
games/tr2-level/cfg/strings-fr.txt       # TR2 custom-level pack overrides
games/tr2-gm/cfg/strings-fr.txt          # TR2: Golden Mask overrides
```

When the game starts, TRX will detect these files and load them in place of the
default layer for that language code (`fr` in this example). Omit any
translation file for a layer you do not need; the game will fall back to the
English base for that layer by default.

### Live reloading (`/strings`)

To apply changes to string files without restarting the game, use the `/strings`
console command. It reloads all string layers for the current language (common,
base, and game-specific), making it easy to test translation or custom overrides
on the fly.

In addition, languages can be switched at runtime without the need to use the
UI with the `/set language <code>` console command (e.g. `/set language fr`).

New language files are only detected at the game launch. If you create a new
layer file, you'll need to relaunch the game to see the effects.

### Review system

The development team uses AI-assisted tools to create initial translations.
Automated translations are tagged with a special marker `\{review}` indicating
that the text needs human review. By default, review markers are hidden in-game.
To enable review mode and display markers, run:

```
/set review 1
```

Translators should remove the `\{review}` tags once the translation has been
reviewed and finalized.

### `language_name`

Only supported in the common strings file (`cfg/strings.txt` and its
translations), the `language_name` key sets the display name of the language in
the options menu. For example:

```ini
language_name = Français
```

## Custom levels

### General tips

- **Zero-indexed levels**: Levels are zero-indexed and match the order in the
  game flow file.
- **Minimal overrides**: Only define the strings you need; the game will fall
  back to built-in defaults for any missing entries. For example:
  ```ini
  levels/2/title = City of Vilcabamba
  levels/2/objects/key_item_1/name = Gold Key
  ```
- **Renaming any object**: You can rename puzzle items, keys, enemies, or any
  other in-game object. For example, TR2 object #&NoBreak;39 (tiger) can be
  renamed to "Snow Leopard" in a winter-themed level.

### Console and object IDs

All objects have names, even if they are not shown in the UI. Use these names
with console commands such as `/tp` or `/give`. For example, `/tp tiger`
teleports Lara to object #&NoBreak;39. Console commands accept partial,
case-insensitive names, and will match unique substrings to objects (powered by
fuzzy matching). In case the player uses languages other than English, the
commands also accept builtin English names (so even though wolf is called a
wilk in Polish, on top of `/tp wilk` the players can still `/tp wolf`).

For a complete list of object IDs for a specific engine, refer to the game
strings files shipped with the relevant TRX builds.
