# Final Fantasy Mystic Quest launcher

The launcher for this port, built on the Companion Launcher SDK 0.20.4. The window, the Controller page and the
RetroAchievements page come from the SDK packages; this folder only says what this game has and where its files are.

- `Game.Companion.csproj` is the Windows launcher. `desktop/` is the Linux one (Avalonia): it uses the same adapter,
  setup, updater, music and randomizer code and has only its own windows.
- `SetupBuild.cs` builds the game from the player's ROM on both systems: tools download, generate, CMake, Ninja.
- Releases publish both as one file with .NET inside (`scripts/package_release.py`).

## Build

You need the .NET 8 SDK, and the Companion Launcher checkout beside the FFMQ folder
(`Desktop\Projects\CompanionLauncher`) with its 0.20.4 packages built into `packages\`.

```powershell
.\launcher\build.ps1          # build
.\launcher\build.ps1 -Test    # build and run the tests
# another Companion Launcher checkout: -CompanionRoot C:\path\to\CompanionLauncher
```

`packages.lock.json` pins each package and its hash, and restore refuses anything else. Restored packages go into
`launcher\.packages\`, not the machine-wide NuGet cache. If the SDK's packages are rebuilt, delete the
`packages.lock.json` files and `.packages\`, then build again.

The tests open no window, play no sound, touch no controller and contact nothing online. Optional extras:
`FFMQ_TEST_ROMS=<folder with your ROMs>` checks your real Rev 1 and v1.0 ROMs (read only) and that randomizer seeds
are byte for byte the website's; `FFMQ_TEST_GAME_COPY=<a copy of a game folder>` reads that copy and changes it
(never point it at the real install); `FFMQ_TEST_SETUP_PACK=<an unzipped release>` with
`FFMQ_TEST_ROM_FILE=<Rev 1 ROM>` builds the game and a randomizer seed for real; `FFMQ_TEST_TOOLCHAIN_DOWNLOAD=<empty folder>` downloads the build tools into it (800 MB);
`FFMQ_TEST_ONLY=<words|words>` runs only the tests whose names hold them; `FFMQ_TEST_SCREENSHOTS=<folder>`
saves pictures of the Randomizer windows (drawn far off screen, transparent and never focused).

## Run

```powershell
.\launcher\bin\Release\net8.0-windows\final-fantasy-mystic-quest.Companion.exe
.\launcher\bin\Release\net8.0-windows\final-fantasy-mystic-quest.Companion.exe --game C:\path\to\game
.\launcher\bin\Release\net8.0-windows\final-fantasy-mystic-quest.Companion.exe --game C:\path\to\game --check
```

The game folder is the one holding `FinalFantasyMysticQuestSNESRecomp.exe`. Without `--game` the launcher uses the folder
you last chose, or the folder it sits in (or one above it). `--check` opens no window: it prints what the launcher
found and exits 0 if Play would work.

## Pages

- **Play** starts the game with `--no-launcher --rom <your ROM>`.
  If the game folder holds `FFMQ Playtest.cmd` (a developer's own copy; release builds never ship it), Play runs
  that wrapper with the same arguments, so every session is logged to `diagnostics\`.
- **Game**: the game folder, your ROM and what Play does. The ROM must be Final Fantasy - Mystic Quest (USA) (Rev 1).
  The first 1992 printing (v1.0) is named and refused. The ROM is only read, never copied.
- **Display** and **Audio**: the game's own `config.ini` keys, plus `widescreen.txt` for the widescreen shape. Only
  changed keys are written; comments, unknown keys, `[KeyMap]` and `[GamepadMap]` stay as they were. If the game has
  never run there is no `config.ini` yet: start it once first.
- **Buttons**: Hold to run, saved as one word in `run_button.txt` beside the game (read by `src\ffmq_run.c`). No file
  means R2: the controller's R2 trigger, plus Select (Right Shift on the keyboard). L2, Select only, any SNES button
  or Off can be chosen; the ones the game also uses (Y switches the ally Auto/Manual, L/R change weapon) say so.
- **Mods** and **Cheats**: every package in `mods\preloaded\packages`, read from its `manifest.toml` when the launcher
  opens. Each feature is an on/off switch and each of its options sits under it. Packages whose id ends in `.cheats`
  go on Cheats. Choices are saved in `mods\preloaded\state.toml`, the way the game saves them. A new package needs no
  launcher change; reopen the launcher to see it.
- **RetroAchievements**: sign in (only the token is kept, in `retroachievements.token` beside the game) and the
  on/off switch (`[General] RetroAchievements`). Mods and cheats that turn RetroAchievements off say so on their
  switch. The list of which ones do is `AchievementRules.cs`, a copy of `kFfmqRaRules` in `src\ffmq_ra.c`; change
  both together (a test compares them).
- **Controller**: the SDK's controller page. It starts from the game's `[GamepadMap] Controls` and writes back only
  that line, `GamepadDeadzone` and `[Controller] DeadzoneP1`.
- **Saves**: backs up the game's `saves` folder before each session.
- **Tools**: import a music pack or put the original music back (`MusicImport.cs`), and open
  `music\README.txt`.
- **Randomizer** (a button beside Play, and under Tools): the official FFMQ Randomizer (`third_party/FFMQRando`,
  version 1.7.3). It makes website-identical seeds into `seeds\`, builds each seed's game in `build-rando\` with
  `SetupBuild.cs`, and plays a seed with the mods `Randomizer\SeedRules.cs` allows (fixes the
  randomizer already has are always off; Race seed turns off every rule-changing mod). Code: `Randomizer\`. Player
  guide and maintainer notes: [docs/RANDOMIZER.md](../docs/RANDOMIZER.md).

The launcher does not change the game's files while the game is running. Its own settings and the controller and
save backups live in the shared Companion folder (`COMPANION_DATA_ROOT` moves it).

## Under RecompLauncher

`recomplauncher.json` starts the Companion with `--rom <the ROM picked there>`; Big Picture mode goes straight into the
game. Saves and settings are the ones in `build\`, where they always were. The Companion's own files are in
`recompdata` (`RECOMPLAUNCHER_DATA`): the kit copies them once from this computer's other Companion, so there the saved
game folder is ignored and the launcher uses the game it sits in. The updater is off: RecompLauncher brings each release. The program at the
top of the release stays, because RecompLauncher's setup step runs it.
