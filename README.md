<p align="center">
  <img src="docs/images/key-art.jpg" alt="Final Fantasy Mystic Quest key art: Benjamin raising his sword on a cliff under the gold Mystic Quest logo" width="100%">
</p>

# Final Fantasy Mystic Quest — native PC port

A native Windows and Linux port of **Final Fantasy Mystic Quest** (SNES, USA Rev 1). The game's
own 65816 code is recompiled ahead of time into C and built as a real program, so it
runs as a PC game rather than inside an emulator, with widescreen, run-ahead,
achievements, replacement music and a set of optional fixes on top. Built on the
[snesrecomp](https://github.com/rages4calm/snesrecomp) toolkit.

**Discord:** `chrono.trigger` (project author) · [**R.A.I.D. — Retro AI Development**](https://discord.gg/Ad9BwSzctP)

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

> **You need your own copy of the game.** No ROM data is in this repository or in any
> release. The launcher builds the game on your PC from the ROM you own.

> [!IMPORTANT]
> **It must be the USA Rev 1 ROM, not the original USA 1.0.** The two look the same in
> play, but this port is built on Rev 1's code and the launcher refuses 1.0.
> Rev 1 is the file named `Final Fantasy - Mystic Quest (USA) (Rev 1).sfc`
> (CRC32 `2c52c792`). See [Which ROM?](#which-rom) to check yours.

**Status: public test builds.** The whole game is meant to be playable start to
finish, and changes to the game itself are checked against 101 rooms, all 17 boss fights and
244 conversations, but this is still a test release. If something looks
or plays wrong, please [open an issue](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/issues)
and say where you were.

### What's new in 0.8.3

- **Faster on Windows:** about 14% less processor time, from recorded play. The picture is exactly the same.
- **Cleaner widescreen exits:** the sides no longer lose their floor or sea for a moment when you leave some rooms.
- **RecompLauncher** now opens this game's own launcher, with all its settings.

### What's new in 0.8.2

- **New shader: CRT Easymode,** with scanlines and sharp pixels, for 1080p screens and up.

### What's new in 0.8.1

- **No more blinking:** the picture no longer flashes while you walk, in widescreen or 4:3.

### What's new in 0.8.0

- **Controls page:** the in-game settings menu now shows and changes every key and button.
- **New save-state keys:** F1 to F4 load, Shift+F1 to F4 save, F7 opens the panel, F8 rewinds.
- **Safer saves:** the game's own save reaches the disk about a second after you save.
- **Fixes from [g8x0](https://github.com/g8x0):** setup works after the game folder was moved, and the Randomizer and music import are more reliable.
- **Linux:** Randomizer presets work.

### What's new in 0.7.1

- **Launcher fixes:** Enemy HP now moves in steps of 25 with the arrows and D-pad, choosing a stick direction for a button no longer closes the launcher, and starting from a shortcut or Steam backs up your saves first.
- **Linux AppImage:** can now be updated with AppImageUpdate and similar tools.

### What's new in 0.7.0

- **Enemy HP:** a new gameplay option sets monster HP on its own, from 25% to 400%, with or without Difficulty.
- **Launcher:** Companion Launcher 0.20.0.
- **Linux:** there is now an AppImage too: one file, handy on a Steam Deck.

### What's new in 0.6.0

- **Linux:** there is now a native Linux download. It is new and has not been played on a real Linux PC yet, so please [report](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/issues) how it goes.
- **Simpler Windows setup:** the launcher is one file, needs no .NET installed, and builds the game itself.
- **New launcher look,** with the ROM chosen on the Play page.

### What's new in 0.5.4

- **Music player:** settings menu → MUSIC → MUSIC PLAYER opens a screen with the whole soundtrack, like the Pixel Remasters' music player. Play any song, or all of them in order; close it and the game carries on exactly where it was.
- **Widescreen:** the one-pixel step at the top of both side areas at 16:9 (world zoom off) is gone.

### What's new in 0.5.3

- **Jukebox:** a new MUSIC row in the in-game settings menu (Esc, or Select+L on a controller) plays any of the game's 26 songs, from your music pack if one is installed.
- **Controller shortcuts** are now listed next to the keyboard keys below.

### What's new in 0.5.2

- **Running through doors:** the band of the previous view left across a room after running through some doors (Doom Castle 4F) is gone.

### What's new in 0.5.1

- **Randomizer flags window fixed:** every flag can be scrolled into view again, at any Windows display scaling.
- **Widescreen:** no more wall floating in the margin in Doom Castle 7F at 16:9.

### What's new in 0.5.0

- **The Randomizer is built in.** The official
  [FFMQ Randomizer](https://www.ffmqrando.net/) (version 1.7.3) now runs inside the Companion: paste a link or
  pick a preset, press one button, and play the seed natively, with widescreen and everything else. Seeds are
  **byte for byte the website's**, so you can race and share them with anyone.
  See [The Randomizer](#the-randomizer).
- **Smarter allies** (on by default): companions on AUTO hit weaknesses from the first fight, use their strongest
  spell for the situation (Kaeli casts Aero on the undead instead of Cure), finish off weakened enemies, and never
  cast a spell an enemy resists or a Cure that would heal it.
- **Smooth song changes** (on by default): the original game freezes for a moment whenever it loads a new song,
  most noticeably on the killing blow of a battle. That freeze is gone; the game itself runs exactly the same.
- **Fix: new companions keep their own resistances** (on by default): in the original, a companion who joins
  borrows the previous partner's resistances until you save and reload.
- **Shaders now work at 4:3 and with blurred borders.** Choosing a shader starts the game with the OpenGL
  renderer, and the blurred sides stay blurred under every shader.
- **Widescreen:** the Spencer's Place zoom-in (and other mosaic zooms) no longer show a bar at the right edge, the
  frozen Aquaria cave entry no longer wraps a copy of the town into the margin, and Doom Castle 4F no longer
  leaves strips of neighbouring rooms at the sides after a door.

Every earlier release is in the [changelog](CHANGELOG.md).

### Known issues

- **Widescreen edges are rebuilt from the game's map data, and the original game
  never drew them.** Most areas have been walked and checked, but some rooms or
  scripted scenes may still show wrong tiles, strips, or pieces of another room at
  the sides. Normal 4:3 is unaffected. If you see one, a screenshot and where you
  were in an [issue](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/issues)
  is the fastest way to get it fixed.
- With **zoom out**, the last two frames of a door transition can leave a thin
  sharp strip above or below the pixelated picture.

<p align="center">
  <img src="docs/images/battle-behemoth.png" alt="Battle with Behemoth in 16:9 widescreen, the command menu open" width="49%">
  <img src="docs/images/world-map.png" alt="The world map near Foresta in 16:9 widescreen" width="49%">
</p>
<p align="center">
  <img src="docs/images/field-tower.png" alt="A tower floor in 16:9 widescreen" width="32%">
  <img src="docs/images/field-interior.png" alt="An interior room in 16:9 widescreen" width="32%">
  <img src="docs/images/field-cliffs.png" alt="A cliffside floor in 16:9 widescreen" width="32%">
</p>

## Features

**Picture**
- **Widescreen** in the field, on the world map and in battle: 16:9, 21:9, 32:9, or
  fit to your screen. The extra width is drawn from the game's own map data, so the
  edges show the real room, not a stretched picture. Off by default.
- **World zoom out** (with widescreen on): 1.25x or 1.5x shows more of the map around
  you in towns, dungeons and on the world map. Battles and menus stay their normal
  size, and the status bar sits in its own black strip under the field. Off by default.
- **Pixel shape**: TV-shaped 4:3, or square 8:7 pixels.
- **Shaders** (optional, off by default): Sharp pixels, CRT (soft), CRT Easymode, LCD grid, warm composite,
  and the xBRZ / HQ2x-4x smooth upscalers. Switch them live from the settings menu.
- Window sizes, fullscreen, vsync, optional smoothing.
- High-resolution Mode 7 and no sprite-per-line limit.

**Playing**
- **Run-ahead** (0–4 frames) to take out the SNES's built-in input delay.
- **Hold to run** (R2 on a controller, Right Shift on the keyboard): Benjamin walks at double speed while you hold it. SNES games never use the L2/R2 triggers, so running clashes with nothing; pick another button (or Off) under Hold to run on the launcher's Buttons page.
- Save states (10 slots plus a menu), rewind, turbo and screenshots.
- Keyboard and up to two controllers, rebindable.

**Optional fixes and settings** — off by default unless marked *on*, so the stock game is
unchanged until you turn something on:

| Package | Option | What it does |
|---|---|---|
| Bug fixes | Life kills undead | Life on a monster destroys the undead, as in the Japanese and European releases, instead of the living. |
| Bug fixes | Silence works | Muffle and Silence Song actually silence, as intended. |
| Bug fixes | Pazuzu stays on floor 6 | No more chasing Pazuzu up and down his tower. |
| Bug fixes | New companions keep their resistances (*on*) | A companion who joins uses their own armor's resistances at once, instead of the previous partner's until you save and reload. |
| Gameplay | Battle rewards | Multiply experience and GP (0×–8×), including 0 for low-level runs. |
| Gameplay | Difficulty | Easy (monster HP 60%, attack 75%), Hard (HP 150%, attack 125%) or Expert (HP 200%, attack 150%). |
| Gameplay | Enemy HP | Monster HP on its own, 25% to 400%. With Difficulty on too, this sets the HP and Difficulty the attack. |
| Gameplay | No white magic on enemies | Removes the trick of curing undead monsters and the Dark King to death. |
| Gameplay | Faster battle messages | Battle text and damage numbers clear quicker. |
| Gameplay | Smarter allies (*on*) | Companions on AUTO play like an experienced player: weaknesses first, the right spell for the fight, never a spell the enemy resists. |
| Gameplay | Smooth song changes (*on*) | Skips the original's short freeze whenever a new song loads, such as on a battle's killing blow. |
| Cheats | Refill HP, Refill spell charges, Gold | Classic cheats, for a relaxed run. |

**Music** — play an MSU-1 replacement soundtrack in place of the SNES music. Drop the
pack's download onto `Import Music Pack.cmd` and it is set up for you
([docs/MUSIC.md](docs/MUSIC.md)).

**RetroAchievements** — earn the official
[Final Fantasy Mystic Quest set](https://retroachievements.org/game/909) in Casual
mode. Sign in once with `RetroAchievements Sign-In.cmd`; your password is never saved.
Anything that changes the game's rules (cheats, difficulty, rewards, the fixes) turns
achievements off for that session and tells you why
([docs/RETROACHIEVEMENTS.md](docs/RETROACHIEVEMENTS.md)).

**In-game settings menu** — press **Esc** on the keyboard or **Select+L** on a
controller, at any point in the game. The game pauses behind it. Change fullscreen, widescreen,
world zoom, pixel shape, shader and volume, turn cheats on and off as you play, set up the fixes and gameplay options
for your next launch, check RetroAchievements, open save states, erase save files or
delete save states, reset, or quit to the desktop.

<p align="center"><img src="docs/images/settings-menu.png" alt="The in-game settings menu, with display, audio, cheat and bug-fix rows" width="512"></p>

**Companion launcher** (Windows and Linux) — one window for the game folder, your ROM,
display, sound, controllers, mods and cheats, music packs and RetroAchievements
sign-in ([launcher/README.md](launcher/README.md)). It also **updates the game**: the
Update button installs a newer release into the same folder and keeps your saves,
settings and music; Game setup then rebuilds the game from your ROM once. It is the
only program you start: pick your ROM, Run setup, Play.

### The Randomizer

The Companion includes the official **Final Fantasy Mystic Quest Randomizer** by wildham
([ffmqrando.net](https://www.ffmqrando.net/), version 1.7.3). Shuffled items, enemies and maps, made on your PC from
your own ROM, and played natively with everything above.

1. Press **Randomizer** beside **Play**.
2. Paste a link from ffmqrando.net (or a flag string), or pick a preset, or set every flag yourself.
3. Press **Make seed and build its game**, wait a minute or two, then **Play**.

Seeds are byte for byte the website's: the title screen shows the same hash as the website and as every other
player of that seed, so you can race and share them. Each seed keeps its own saves and its spoiler log, and the
Companion keeps away anything that would clash with the randomizer (it already has the Life and companion fixes,
brings its own music player and its own faster walking, and has no achievements). **Race seed** turns off every
mod that changes the game's rules for that seed. Full instructions: [docs/RANDOMIZER.md](docs/RANDOMIZER.md).

<p align="center">
  <img src="docs/images/randomizer-window.png" alt="The Companion's Randomizer window" width="49%">
  <img src="docs/images/randomizer-seed.png" alt="A randomizer seed in 16:9: the old man in Level Forest asks Benjamin to shove a boulder" width="49%">
</p>
<p align="center">
  <img src="docs/images/randomizer-flags.png" alt="The Randomizer's flag editor: item placement, logic, consumables and enemy scaling, the same options as the website" width="70%">
</p>
<p align="center"><sub>The Randomizer window, a seed in 16:9, and the flag editor with every option from the website.</sub></p>

### Widescreen, side by side

<p align="center">
  <img src="docs/images/battle-behemoth-4x3.png" alt="The Behemoth battle in the original 4:3" height="260">
  <img src="docs/images/battle-behemoth.png" alt="The same moment in 16:9" height="260">
</p>
<p align="center"><img src="docs/images/battle-dark-king-32x9.png" alt="The Dark King battle at 32:9" width="100%"></p>
<p align="center"><sub>The same Behemoth fight in 4:3 and 16:9, and the Dark King at 32:9.</sub></p>

## Play it

1. Download the latest release for your system from [Releases](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/releases)
   and unpack it anywhere you can write to: the `windows-x64.zip`, or the `linux-x64.tar.gz`
   (or get the Linux `.AppImage`, which needs no unpacking: [docs/LINUX.md](docs/LINUX.md)).
2. Start the launcher, `final-fantasy-mystic-quest.Companion`. Nothing else has to be installed.
3. Choose your ROM on the Play page: **Final Fantasy - Mystic Quest (USA) (Rev 1)**, not the
   1.0 release ([which one do I have?](#which-rom)).
4. Press **Run setup**. It builds the game into `build` from your ROM in a few minutes; the first
   time it also downloads portable build tools (about 800 MB, one time per PC).
5. Press **Play**. From then on Play just starts the game.
6. New version out? Press **Update** in the launcher (on Linux: "Update the game" on the Tools page).
   It installs into the same folder; press Run setup once more after it.

**On Linux** use the Linux download, not the Windows one through Wine or Proton: Windows releases up to
0.5.4 could not finish setup there.

No launcher? `FinalFantasyMysticQuestSNESRecomp.exe --prepare --rom <your ROM>` in the zip folder
builds the game with no window, then `FinalFantasyMysticQuestSNESRecomp.exe --no-launcher --rom <your ROM>`
plays it (the game itself is `build\FinalFantasyMysticQuestSNESRecomp.exe`). Started with no
arguments it opens the launcher.

**Using [RecompLauncher](https://recomplauncher.com)?** Add the game there instead: it asks
for your Rev 1 ROM, checks it, builds the game once in the background, and Play opens this
game's own launcher, with every setting, your saves and your ROM already there. Big Picture mode
skips the launcher and starts the game full screen. The launcher's own updater stays off there:
RecompLauncher brings each release.

**Windows:** 10 or 11, 64-bit, about 4 GB of free space.
**Linux:** a 64-bit Intel or AMD PC with glibc 2.35 or newer (Ubuntu 22.04, Debian 12, Fedora 36, SteamOS 3.5 or
later), OpenGL 3.3, X11 or XWayland, about 5 GB of free space.

### Which ROM?

| | **USA Rev 1: use this one** | USA 1.0: will not work |
|---|---|---|
| Usual file name | `Final Fantasy - Mystic Quest (USA) (Rev 1).sfc` | `Final Fantasy - Mystic Quest (USA).sfc` |
| CRC32 | `2c52c792` | `6b19a2c6` |
| MD5 | `f7faeae5a847c098d677070920769ca2` | `da08f0559fade06f37d5fdf1b6a6d92e` |
| SHA-256 | `f71817f55febd32fd1dce617a326a77b6b062dd0d4058ecd289f64af1b7a1d05` | |

Not sure which you have? In PowerShell:

```powershell
Get-FileHash -Algorithm MD5 "C:\Games\Mystic Quest.sfc"
```

and compare the hash with the table. The launcher checks too, before it builds
anything, and tells you if it was given 1.0. Rev 1 is required because the port
follows Rev 1's code exactly, and RetroAchievements only accepts Rev 1. Details:
[docs/REV1.md](docs/REV1.md).

### Default keys

| Key | Controller | Action |
|---|---|---|
| Esc | Select+L | Settings menu (mods, cheats, view, music player) |
| Hold Right Shift | Hold R2 | Run |
| Alt+Enter | | Fullscreen |
| F1–F4 / Shift+F1–F4 | | Load / save state 1–4 |
| F7 | Select+R | Save state menu (every slot) |
| F8 | | Rewind |
| Tab | | Turbo |
| Ctrl+R | | Reset |
| Print Screen | | Screenshot |

## Build from source

You need the ROM, Git, CMake, Clang (or the toolkit's portable `cmake-clang-v1`
pack), Python 3 and Rust (the recompiler).

```sh
git clone --recursive https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp
cd FinalFantasyMysticQuestSNESRecomp
bash tools/regen.sh --rom "/path/to/Final Fantasy - Mystic Quest (USA) (Rev 1).sfc"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

`tools/regen.sh` verifies the ROM, generates `src/gen/*.c` and re-syncs
`recomp/funcs.h`; run it again after any change under `recomp/`. The ROM can live
anywhere: `--rom`, `SNESRECOMP_ROM`, a copy at the repo root or the path recorded in
`rom.cfg` all work, and `.gitignore` keeps every one of them out of commits.
`scripts/package_release.py windows-x64` (or `linux-x64`) builds the player downloads.

| Path | What lives there |
|---|---|
| `recomp/` | Analysis input: `bank*.cfg`, `symbols.toml`, generated `funcs.h` |
| `src/` | The port: frame driver, widescreen, hold-to-run, fixes, cheats, achievements |
| `src/gen/` | Generated C. Never committed; regenerate locally |
| `mods/preloaded/` | The optional packages (fixes, gameplay, cheats, music) |
| `launcher/` | The Companion launcher (C#, .NET 8) |
| `player/` | Player scripts shipped in the release (music import, RetroAchievements sign-in) |
| `snesrecomp/` | The toolkit, as a submodule |
| `docs/` | Music, RetroAchievements, Rev 1 and game-flag notes |

## How it works

snesrecomp reads the ROM, follows the game's code, and writes it out as C functions
that compile to native code. Code it has not proven safe to compile runs in a
built-in interpreter instead, so an unexplored corner never breaks the game, it only
runs a little slower. The port's own code (`src/`) drives the frame, widens the
picture and hooks the optional changes in at fixed addresses, each one checked
against the bytes it expects so a wrong ROM can never be patched blind.

## Community and contact

Discord: **chrono.trigger**

Join [**R.A.I.D. — Retro AI Development**](https://discord.gg/Ad9BwSzctP)
to follow development, share feedback and discuss retro ports, reverse-engineering
and recompilation. I post all my work there.

## Credits and license

- The [snesrecomp](https://github.com/rages4calm/snesrecomp) toolkit and its
  contributors.
- The [Final Fantasy Mystic Quest Randomizer](https://github.com/wildham0/FFMQRando) by wildham and
  contributors (MIT), built into the Companion; its source and licences are in `third_party/FFMQRando`.
- Key art and logo for this page made by a friend of the project.
- Final Fantasy Mystic Quest © Square Enix. This is an unofficial fan project, not
  affiliated with or endorsed by Square Enix.

This project's own source is under the PolyForm Noncommercial 1.0.0 license in [`LICENSE`](LICENSE). The toolkit
carries its own terms (`snesrecomp/LICENSE`, `snesrecomp/THIRD_PARTY_ATTRIBUTION.md`).
Neither covers the game itself, which is not distributed here.
The randomizer in `third_party/FFMQRando` keeps its MIT license (`third_party/FFMQRando/LICENSE`).
The shader presets in `assets/shaders` keep their own licenses, listed in `assets/shaders/_licenses`
(Sharp, CRT, LCD and warm composite are CC0; xBRZ is GPL-3; CRT Easymode, by EasyMode, is GPL; HQx is LGPL-2.1).

## Gaia Labs

Prefer your games the old-fashioned way, with disassemblies and ROM hacks? Check out
[**Gaia Labs**](https://discord.gg/kmcDSSrYXD), a friend's Discord.
