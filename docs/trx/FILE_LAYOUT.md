# File layout

TRX reads every game file from one tree. The tree joins several folders on
disk: the shipped files, the games, and the folders of the player. Game code
names a file by its tree path, such as `levels/level1.phd`, and does not know
which folder holds it.

For the default location of each folder and the environment variables that
move them, refer to [INSTALLING.md](INSTALLING.md#packages-and-custom-paths).

## Folders on disk

| Folder              | Holds                                                     | Written by TRX |
|---------------------|-----------------------------------------------------------|----------------|
| TRX directory       | the shipped `cfg/`, `lua/` and `games/`                   | no             |
| Configuration       | the settings, and files that replace shipped `cfg/` files | yes            |
| Games of the player | one folder for each game, such as the retail files        | no             |
| Saved games         | saved games                                               | yes            |
| Screenshots         | screenshots                                               | yes            |
| Cache               | the level cache                                           | yes            |
| Log                 | `TRX.log`                                                 | yes            |

The install is portable when TRX can write to `cfg/` in the TRX directory.
Then every folder is in the TRX directory. Otherwise, the folders of the
player go to the per-user directories of the system.

## The tree

| Tree path      | Comes from                                                |
|----------------|-----------------------------------------------------------|
| `cfg/`         | the shipped `cfg/`, with the configuration folder over it |
| `lua/`         | the shipped `lua/`                                        |
| `games/<id>/`  | the shipped game, with the game of the player over it     |
| `saves/`       | the saved games folder                                    |
| `screenshots/` | the screenshots folder                                    |
| `cache/`       | the cache folder                                          |
| the root       | the files of the current game and of each game it extends |

When two folders hold a file at the same tree path, TRX reads the file from
the higher layer. From the lowest to the highest:

1. The shipped `cfg/` and `lua/`.
2. The game that the current game extends, then the current game. For each
   game, the shipped folder goes first and the folder of the player goes over
   it.
3. The configuration folder, the saved games, screenshots and cache folders,
   `games/`, and the level that the command line names.

In a portable install, the configuration folder and the shipped `cfg/` are
the same folder. TRX mounts it once, writable, in layer 1.

TRX writes only to the configuration, saved games, screenshots and cache
folders.

## Use cases

- **Portable zip.** The player unpacks the zip and runs TRX. All folders stay
  in one directory, and TRX writes its settings into `cfg/` there.
- **System package.** A wrapper script sets `TRX_DIR=/usr/share/trx`. TRX
  cannot write there, so the files of the player go to the per-user
  directories.
- **Split game.** The package ships the TRX files of a game in
  `/usr/share/trx/games/tr1/`, and the player puts the retail files in
  `~/.local/share/trx/games/tr1/`. TRX reads both as one game.
- **Settings over shipped files.** The player puts `ui.json5` in the
  configuration folder. It replaces the shipped `cfg/ui.json5`.
- **Fixed game files.** The player puts a file in their game folder at the
  same path as a shipped file. TRX reads the file of the player.
- **AppImage.** The image holds the shipped files beside the executable. TRX
  cannot write to the image, so the files of the player go to the per-user
  directories.
- **Custom folders.** An environment variable moves each folder.
- **Game that extends a game.** A game reads the files of the game it extends
  and replaces some of them.
- **Level from the command line.** TRX puts the level file in the tree as the
  level `direct`. The level cache takes the name of the level file.
- **Windows installer.** The install is portable.
- **macOS.** The configuration folder is `cfg/` in the per-user directory of
  the system.
- **Two TRX versions.** Two installs can share one `TRX_GAMES_DIR`. TRX never
  deletes files in it. Files that a new version removed from its shipped
  games stay there for the old version.

## Known limits

- **Old files in a shared games folder.** The game folder of the player is
  above the shipped game. When it holds a copy of a shipped file, the copy
  replaces the newer shipped file.
- **Settings in a portable game.** In a portable install, the `cfg/` folder
  is in layer 1, below the games. A game or mod that ships
  `cfg/TR1X.json5` replaces the settings of the player, and changes that the
  player makes in the game do not stay.
