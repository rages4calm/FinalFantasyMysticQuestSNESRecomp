# Changelog

Every release of the Final Fantasy Mystic Quest PC port, newest first. Downloads are on the
[Releases page](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/releases); the Companion's
**Update** button installs the newest one in place and keeps your saves, settings and music.

## [0.8.3](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/releases/tag/v0.8.3) — 2026-12-29 — faster on Windows, cleaner exits

- **Faster on Windows.** The game is now optimized from recorded play: about 14% less processor time in the rooms, battles and world map we timed, with exactly the same picture. Linux and randomizer seeds build as before.
- **Fixed: in widescreen, the floor or sea at the sides turned black for a moment when leaving some rooms.** The middle of the picture was never affected.
- **RecompLauncher now opens this game's own launcher,** with every setting, your saves and the ROM you picked there. Big Picture mode still goes straight into the game.

## [0.8.2](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/releases/tag/v0.8.2) — 2026-12-27 — CRT Easymode shader

- **New shader: CRT Easymode,** by EasyMode ([#13](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/issues/13)). Sharp pixels with scanlines and a fine colour mask, made for 1080p screens and up. Pick it under Shader in the launcher or the in-game settings menu.

## [0.8.1](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/releases/tag/v0.8.1) — 2026-12-27 — no more blinking

- **Fixed: the screen blinked while walking** ([#12](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/issues/12)). It was worst in the first forest: in widescreen the picture kept dropping to 4:3 for a moment, and in 4:3 the top line blinked. The engine sometimes woke the game one line late, just when it turns the screen on. A pass through all 101 rooms in widescreen counted 1,257 blinks in 0.8.0 and none now.

## [0.8.0](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/releases/tag/v0.8.0) — 2026-12-26 — newer engine, Controls page

- **Controls page in the in-game settings menu:** see and change every key and button without leaving the game. Changes are saved at once.
- **Save-state keys changed:** F1 to F4 load, Shift+F1 to F4 save, F7 opens the save-state panel and F8 rewinds. If you still use the old default keys they are switched once; keys you chose yourself stay.
- **Your save is safer:** the game's own save is written to disk about a second after you save in the game, so a crash or power cut no longer loses it.
- **Rewind** uses about a quarter of the memory it did.
- **Controllers** keep working after the PC sleeps, and an unknown controller no longer takes the place of a known one. The game also plays on, silently, when there is no sound device.
- **Newer engine** (snesrecomp), with interrupts timed as on the console. Many of its fixes are by [g8x0](https://github.com/g8x0).
- **Companion Launcher 0.20.4,** also with fixes by g8x0: a save restore that fails halfway puts your saves back, number-pad keys can be assigned, and a damaged controller file no longer stops the launcher from opening. Play and backups are faster.
- **Moving the game folder,** fixed by [g8x0](https://github.com/g8x0):
  - Game setup works again after the folder was moved or copied. It used to fail every time it had to build ([#8](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/pull/8)).
  - The launcher finds the game at its new place, and a ROM kept in that folder ([#10](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/pull/10)).
- **Randomizer,** also by g8x0:
  - A seed's file name works without `.sfc`, which Windows hides ([#9](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/pull/9)).
  - With the Oops preset, a pasted seed now picks the same flags as a typed one ([#11](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/pull/11)).
- **Import Music Pack,** also by g8x0 ([#9](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/pull/9)): it keeps the tracks you have when nothing can be imported, and keeps your mod settings in folders with `[ ]` in the path.
- **Linux: Randomizer presets work.** Picking a preset jumped straight to "custom flags", so Oops never followed the seed.

## [0.7.1](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/releases/tag/v0.7.1) — 2026-12-24 — launcher fixes

The game itself is unchanged.

- **Fixed: Enemy HP could only be changed by typing.** The arrows and the D-pad moved it by 1, and the launcher only takes steps of 25. They now move by 25.
- **Companion Launcher 0.20.2,** with fixes contributed by [g8x0](https://github.com/g8x0):
  - Picking a stick direction for a button closed the launcher. It is now refused with a message, and the button keeps its setting.
  - Starting the game from a shortcut, Steam or Big Picture skipped the automatic save backup.
  - Save backups can be restored after the game folder was moved, or on another PC.
- **Linux:** Play stays on screen in short windows.
- **Linux AppImage:** it can now be updated with AppImageUpdate and similar tools, which download only what changed. The file is now called `FinalFantasyMysticQuest-<version>-x86_64.AppImage`. Update by hand once to get this: 0.7.0 does not know where to look.

## [0.7.0](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/releases/tag/v0.7.0) — 2026-12-23 — Enemy HP

- **Enemy HP** (Gameplay, off by default): monster HP on its own, from 25% to 400% in steps of 25, bosses included ([#7](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/issues/7)). Difficulty always changed HP and attack together. With both on, Enemy HP sets the HP and Difficulty sets attack and magic. Like Difficulty, it turns RetroAchievements off while it is on, and race seeds leave it off.
- **Companion Launcher 0.20.0:** a line under an option when another one affects it, and fixes for the last row of a page being cut off on Windows and for the names of rear controller buttons.
- **Linux: an AppImage** beside the zip and the tar.gz. Each Linux release is now started on Debian, Ubuntu, Fedora, Arch and openSUSE on GitHub, without a ROM. The launcher now opens on distributions that only have OpenSSL 4 (new Arch and Fedora). Still not played on a real Linux PC or Steam Deck by us.

## [0.6.0](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/releases/tag/v0.6.0) — 2026-12-22 — Linux, and a launcher that needs nothing installed

- **Linux (new, needs testers):** a native Linux download, with the same launcher, Randomizer, music packs, RetroAchievements page and in-place updates. It builds the game from your ROM on your own PC, like the Windows one, and needs no Wine or Proton.
- **The launcher builds the game itself.** The separate setup program is gone, and with it the need for Windows' own `curl` and `tar`.
- **No .NET to install.** The Windows launcher is now one file with everything it needs inside.
- **Companion Launcher 0.17.1:** the newer launcher design, with the ROM chosen on the Play page.
- Updating from an older release works as before; press Run setup once afterwards.

## [0.5.4](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/releases/tag/v0.5.4) — 2026-12-15 — music player

- **Music player** ([#6](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/issues/6)). In the in-game settings menu (Esc, or Select+L on a controller), MUSIC → MUSIC PLAYER opens a screen modelled on the Final Fantasy Pixel Remasters' music player: all 26 songs with their numbers and lengths, the one playing marked with its time, and a strip of the live game around the hero. A plays a song (A again stops it), Y turns Play All on, which plays every song in order, the intro and two passes of each loop, and B goes back to the game. With a music pack installed you hear the pack's tracks. Closing the player puts the game back exactly where it was, the area's song included, so it can be opened anywhere, even in a battle.
- **AREA SONG:** 0.5.3's JUKEBOX row, which changes the song playing in the game itself, is now called AREA SONG so the two are not confused.
- **Widescreen: straight top edge at 16:9** ([#6](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/issues/6)). With World zoom out off, the top row of the picture started one pixel higher in the middle than in the two side areas. The game turns the screen on partway through that row, and the side areas are only drawn from the next one; the middle's partial row is now left dark like the side areas, so the top edge is straight across. At 125% and 150% zoom it already was.

## [0.5.3](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/releases/tag/v0.5.3) — 2026-12-14 — jukebox

- **Jukebox** ([#5](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/issues/5)). The in-game settings menu (Esc, or Select+L on a controller) has a new MUSIC section. Its JUKEBOX row shows the song that is playing; pick any of the game's 26 songs and it plays when you close the menu. It goes through the game's own music player, so with a music pack installed you hear the pack's version, and without one the original. The song plays until the game changes the music itself, in a new area or a battle.
- **Controller shortcuts listed in the README:** Select+L for settings, Select+R for the save state menu, hold R2 to run.
- **MUSIC.md:** the zeldix.net link to the music packs points at the thread's current address.

## [0.5.2](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/releases/tag/v0.5.2) — 2026-12-13 — running through Doom Castle's doors

- **No more band across the room after running through a door** ([#4](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/issues/4)). Some doors, such as the ones into Doom Castle 4F's small rooms, redraw the screen one row per frame while you step through them. A running step was too short for every row to be drawn, so a band of the previous view stayed across the room. It happened at every aspect ratio, not only widescreen. Steps through those doors now go at walking speed, and running picks up again on the next step. All fourteen doors on 4F were walked running at 16:9 and 4:3 to check.

## [0.5.1](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/releases/tag/v0.5.1) — 2026-12-12 — fixes for the Randomizer flags window and Doom Castle widescreen

- **Randomizer flags window: the last flags can be reached again.** The flag list scrolled underneath the OK / Cancel bar, so the bottom rows (such as Mystery Flags) were cut off, worst with Windows display scaling at 125% or 150%. Every Randomizer window, and the Update window, now scales with the screen, fits on it, and scrolls all the way to its last row.
- **Widescreen: no wall floating in the margin in Doom Castle 7F** ([#3](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/issues/3)). At 16:9 the room's own east wall was drawn again as a slab in the west margin, with black between. The black around Doom Castle's floors now stays black.
- **Doom Castle 4F** ([#4](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/issues/4)): rechecked door by door at 16:9 from a real save. The bar left after a door was already fixed in 0.5.0 and stays fixed.

## [0.5.0](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/releases/tag/v0.5.0) — 2026-12-12 — the Randomizer, smarter allies, smooth songs

#### The Randomizer is built in

The official **[Final Fantasy Mystic Quest Randomizer](https://www.ffmqrando.net/)** (version 1.7.3, by wildham and contributors) now runs inside the Companion:

1. Press **Randomizer** beside **Play**.
2. Paste a link from ffmqrando.net (or a flag string), pick a preset, or set every flag yourself.
3. Press **Make seed and build its game**. After a minute or two, press **Play**.

- **Seeds are byte for byte the website's.** Your title screen shows the same hash as the website and as every other player of that seed, so you can race and share them with players on the website, on emulators or on this port.
- **Each seed is its own game**, with its own saves and spoiler log. Seeds keep working after updates.
- **It plays natively**, with widescreen, zoom out, shaders, run-ahead, controllers and MSU-1 music packs. Music packs play through the randomizer's own music player.
- **No clashing settings.** The Companion keeps away anything that would fight the randomizer: it already has the Life and companion fixes, brings its own music player and faster walking, and has no achievements.
- **Race seed** turns off every mod that changes the game's rules, for that seed only.

Full instructions: [docs/RANDOMIZER.md](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/blob/main/docs/RANDOMIZER.md).

#### Also new

- **Smarter allies** (on by default). Companions on AUTO hit weaknesses from the first fight and use their strongest spell for the situation; Kaeli casts Aero on the undead instead of Cure. They finish off weakened enemies, and never cast a spell an enemy resists or a Cure that would heal it.
- **Smooth song changes** (on by default). The original freezes for a moment whenever it loads a new song, most noticeably on a battle's killing blow. That freeze is gone, and the game itself runs exactly the same.
- **Fix: new companions keep their own resistances** (on by default). In the original, a companion who joins borrows the previous partner's resistances until you save and reload.
- **Shaders work at 4:3 and with blurred borders.** Choosing a shader starts the game with the OpenGL renderer, and blurred sides stay blurred under every shader.
- **Widescreen fixes:**
  - The Spencer's Place zoom-in and other mosaic zooms no longer show a bar at the right edge.
  - The frozen Aquaria cave entry no longer wraps a copy of the town into the margin.
  - Doom Castle 4F no longer leaves strips of neighbouring rooms at the sides after a door.

**Update:** press **Update** in the Companion, or unzip into a new folder and run `final-fantasy-mystic-quest.Companion.exe`. Game setup rebuilds the game once from your ROM. Your saves, settings and music stay.

## [0.4.9](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/releases/tag/v0.4.9) — 2026-12-09 — RecompLauncher support

**RecompLauncher support.** Final Fantasy Mystic Quest can now be added in [RecompLauncher](https://recomplauncher.com):

- It asks for your **Final Fantasy - Mystic Quest (USA) (Rev 1)** ROM and checks it (a copier header is fine). A wrong ROM is sent back with the reason.
- It builds the game once in the background, in about a minute. The first time it also fetches the free build tools, unless another RetComM recomp already has them. After that, Play starts the game directly.
- On the game's page you can set window mode, VSync, widescreen, volume and RetroAchievements. Saves and settings are backed up with the game.
- Big Picture mode starts the game full screen.
- The Companion's own updater is off inside RecompLauncher installs, because RecompLauncher brings each release.

For everyone else, nothing changes: unzip and run `final-fantasy-mystic-quest.Companion.exe`, or press **Update** in the launcher. The game itself is the same as 0.4.8, so see 0.4.8 for the widescreen fixes and known issues.

The README now has the Discord tag (`chrono.trigger`) and the [R.A.I.D. — Retro AI Development](https://discord.gg/Ad9BwSzctP) Discord.

## [0.4.8](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/releases/tag/v0.4.8) — 2026-12-09

Widescreen fixes from a full playthrough at 16:9 / zoom 1.5x, each checked by walking the area:

- Focus Tower: black all the way round every floor, no stray tiles.
- Hill of Destiny: no black band or misplaced pieces at the edges, including the crumbling scene.
- Mount Gale: sky, clouds and distant mountains reach the screen edges instead of a slab of rock.
- Windia: the water continues all the way round the town.
- Ice Pyramid: small rooms float on their own; the neighbouring room no longer shows at the side.
- Zoom out: door and battle transitions keep their box shape and cover the whole screen instead of flattening into a strip.
- Green strips and black gaps fixed in some dungeon rooms.

Known issues: widescreen edges are rebuilt from the game's map data (the original never drew them), so some rooms or scenes may still show wrong tiles or strips at the sides; 4:3 is unaffected. With zoom out, the last two frames of a door transition can leave a thin sharp strip. Please report anything odd with a screenshot and where you were.

## [0.4.7](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/releases/tag/v0.4.7) — 2026-12-09

Widescreen fixes from playtest 3, checked by walking every mark for 15-20 tiles at 16:9 / zoom 150 / 8:7:

- No more 4:3 boxes in the ending: the final scene, the credits and "The End" fill the screen, and the second "The End" is gone.
- Windia and the ship no longer mirror their houses at the screen edges; Windia's black strip at the bottom is gone.
- Pazuzu's tower: the floating piece of the next floor in the clouds is gone.
- Aquaria: the stripes at the edges are gone.
- Lava Dome: the orange line at the top is gone.
- Playtest marks: the copy-for-agent key moved from P to M (P is pause).

## [0.4.6](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/releases/tag/v0.4.6) — 2026-12-09

Playtest marks: pressing B now also saves the 3 seconds before the mark; N adds a one-line note; P copies a ready-made bug report for the latest mark to the clipboard. (Diagnostics mode only; normal play is unchanged.)

## [0.4.5](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/releases/tag/v0.4.5) — 2026-12-08

Widescreen: the mountain path before Windia no longer shows patches of other paths in the margins (half a plateau, a stray monster, holes of forest). The rest of the game from Mount Gale to the end was swept at 21:9 with nothing else found.

## [0.4.4](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/releases/tag/v0.4.4) — 2026-12-08 — a deleted test copy no longer blocks Play

##### A deleted test copy no longer blocks Play
Every copy of the Companion on a PC shares its settings. If you set up a second copy (for example to try a fresh unzip) and then deleted it, your main copy kept pointing at that deleted copy's ROM and Play stayed disabled. Now, when the saved ROM no longer exists, the Companion uses the ROM that this copy last played with.

Launcher-only update: the game is the same as 0.3.9.

## [0.4.3](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/releases/tag/v0.4.3) — 2026-12-08 — fixes the Companion restart loop

##### Fixes the Companion opening and closing in a loop
After the game was built, the Companion could keep closing and reopening itself without stopping. That happened if the Game page had been applied with the unzipped folder as Game folder, which the **Browse…** button in 0.4.1 and 0.4.2 does. Fixed: that folder now always means the built game, and the Companion never restarts itself twice in a row.

**If you're stuck in the loop:** it can't reach the Updates page, so download this zip and unzip it over your current folder (your saves and settings stay), or unzip it into a new folder. Then open the Companion as usual.

Launcher-only update: the game is the same as 0.3.9.

## [0.4.2](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/releases/tag/v0.4.2) — 2026-12-08 — Run setup beside Play

##### Run setup right beside Play
After unzipping (or after an update), the Play page now shows a **Run setup** button next to Play. Press it once: it builds the game from your ROM with a progress bar, and then Play works. You no longer have to find the Game setup page at the bottom of the list.

Also, the Game page's **Game folder** description no longer names `FinalFantasyMysticQuestSNESRecomp.exe` (that small file is removed on first start and isn't the game). The folder is already set to where you unzipped it, and you normally never change it.

Setup in short: unzip to a new folder, open `final-fantasy-mystic-quest.Companion.exe`, Game → **Browse…** for your (USA) (Rev 1) ROM, **Run setup**, **Play**.

Launcher-only update: the game is the same as 0.3.9 (including the MSU-1 music fix).

## [0.4.1](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/releases/tag/v0.4.1) — 2026-12-08 — Browse button for your ROM

##### Browse for your ROM
The Game page now has a **Browse…** button under the ROM box. Pick your `Final Fantasy - Mystic Quest (USA) (Rev 1).sfc` and it's filled in and applied, so there's no path to type. (This replaces the "Choose your ROM" tool that 0.4.0 put on the Tools page.)

Then **Game setup → Run setup** once, and **Play**.

Launcher-only update: the game is the same as 0.3.9 (including the MSU-1 music fix).

## [0.4.0](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/releases/tag/v0.4.0) — 2026-12-08 — choose your ROM with a file browser

##### Choose your ROM with a file browser
The Companion's **Tools** page has a new **Choose your ROM** button. It opens a file browser, checks that the file is the (USA) (Rev 1) ROM, and saves it as your ROM, so you no longer have to type or paste the path on the Game page.

Launcher-only update: the game is the same as 0.3.9 (including the MSU-1 music fix).

**Reminder:** Play stays greyed out until **Game setup → Run setup** has built the game, and while the Game page has changes you haven't applied. The text next to Play says which.

## [0.3.9](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/releases/tag/v0.3.9) — 2026-12-08 — replacement music plays

##### Replacement music (MSU-1) plays again
With a music pack imported, the game started each song from the pack and then stopped it on the same frame, so you only heard sound effects. Fixed. The recorded game audio now matches the pack's tracks, and the music keeps playing.

If you already imported a pack, you don't need to import it again. Update, run **Game setup** once (the Companion asks for it), then Play.

**Setting up music from scratch:**
1. Download the PCM pack `FinalFantasyMq-Shianski-PresentedByPeV.rar` (about 185 MB), listed under "PCM Packs" in the first post of the zeldix.net thread "Final Fantasy - Mystic Quest". The small `ffmq_msu1.zip` from that thread is only a ROM patch kit with no music in it, and you don't need it.
2. In the Companion, open **Tools** and choose **Import a music pack**. Pick the `.rar`, or the `ffmq_msu1-1.pcm` … `ffmq_msu1-26.pcm` files.
3. Play.

##### Also
- The music importer's "the game is not built yet" message pointed at the old setup window. It now says to press Run setup in the Companion.

## [0.3.8](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/releases/tag/v0.3.8) — 2026-12-08 — one launcher

##### One launcher
Until now the zip had two programs: the Companion launcher and a setup program with its own launcher window. After every update, the Companion's Play opened that second window. Pressing its Play without rebuilding kept the game from *before* the update, which is why fixes like Direct3D blurred borders seemed not to work.

From 0.3.8, **the Companion is the only launcher**:
1. **Game** page: pick your ROM, Apply.
2. **Game setup** page: press **Run setup**. It builds the game from your ROM with a progress bar in the Companion (about a minute on a fast PC; the first time it also downloads the build tools). Nothing else opens.
3. **Play**. From then on, Play just starts the game.

After an update the Companion says to run setup once more, and Play waits until you do. Your saves and settings stay.

**If you're updating from 0.3.7:** press Update in the Companion as usual, then run Game setup once. If you were still playing an older build, the 0.3.7 fixes (blurred borders on Direct3D, Rewind on Backspace) take effect here.

##### Details
- The setup program moved into `setup\`. A small `FinalFantasyMysticQuestSNESRecomp.exe` stays at the top only because older launchers' Update needs it. It just opens the Companion, and the Companion removes it the first time it starts.
- The build no longer breaks on non-English Windows locales, when the Companion is started from PowerShell 7, or with a ROM in a folder whose name has non-English characters. If your game folder's path is very long, the error message says to move it somewhere short, such as `C:\Games\FFMQ`.

## [0.3.7](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/releases/tag/v0.3.7) — 2026-12-08

##### Fixes
- **Updater**: after updating, the launcher said "Updated to 0.3.2" and offered the same update again. Releases 0.3.3 to 0.3.6 shipped an old copy of the launcher (the game itself did update). This release carries the current launcher, so updating to 0.3.7 ends the loop.
- **Blurred borders now work with Direct3D** (and the software renderer), not only OpenGL.
- **Rewind is now Backspace instead of F12**, because F12 is Steam's screenshot key. If your config still says `Rewind = F12` it is moved to Backspace automatically; a key you picked yourself is kept.

##### Running
Hold **R2** (or Select / Right Shift) to run, unless you picked another button in the launcher's "Hold to run" option. If only Y runs for you, check that option, or delete `run_button.txt` in the game folder to go back to R2.

Includes everything from 0.3.5 and 0.3.6 (the 36-mark widescreen batch).

## [0.3.6](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/releases/tag/v0.3.6) — 2026-12-08

##### Fix
- **Monsters and objects at the sides of the screen**: 0.3.5 could hide some real objects in the widescreen margins (things standing in water, behind counters, or on another floor level of the room). They show again, as in 0.3.4. Pazuzu's Tower stays fixed.

Everything from 0.3.5 is included (the 36-mark widescreen batch: houses, backgrounds above and below the picture, room edges, separate areas, volcano haze, wrapping halls, world map, Ice Pyramid corner, exit wipes, Pazuzu's Tower stairs).

## [0.3.5](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/releases/tag/v0.3.5) — 2026-12-08

##### Widescreen fixes (playtest of 2026-12-08, 36 marks)
- **No neighbouring houses at the sides.** Inside a house or inn you see only that room; the other interiors kept on the same map stay hidden again (Windia and others).
- **Backgrounds carry on above and below the picture when zoomed out.** Mountains and sky, cave ceilings, the rope bridge's backdrop and the giant tree no longer repeat a strip of sky under the status bar or stop short. The giant tree's trunk now reaches the bottom of the screen.
- **No phantom ledges past a room's edge.** Beyond the edge of a room the sides and the zoomed rows continue the room's own border (rock, cliff, wall) instead of showing the far side of the map: no more stairs that seem to lead to a platform you can't reach, and no gap of sky down the side of a cliff.
- **Separate areas stay out of the sides.** Parts of the same map you can't walk to from where you stand are hidden once they are past what the normal picture could show: the second half of the lava maze, the frozen copy of Aquaria beside the thawed one, the other pools of Falls Basin.
- **Volcano haze room**: no more bright "water in the wall" patches at the sides.
- **Volcano halls that wrap around** stay put as you walk instead of popping in a column at a time.
- **World map**: the top edge continues the terrain instead of a black slab.
- **Ice Pyramid corner**: no stray piece of ice floor in the top corner.
- **Room exits**: no piece of the next room flashing at the sides during the exit and teleport wipes.
- **Pazuzu's Tower stairs**: the floor you are on stays drawn at the sides until the picture changes, and no monster floats in the black beside the tower.

## [0.3.4](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/releases/tag/v0.3.4) — 2026-12-08

##### New in 0.3.4
- **Switch weapons while walking.** L and R now change weapons while you hold a direction, mid-step included. It's on by default; turn it off under Gameplay, Controls ("Switch weapons while walking"). Achievements stay on with it.

##### Widescreen fixes
- **The floor sign (1F, 2F, B1) sits at the bottom right of the picture**, zoomed in or not, instead of floating at its old 4:3 spot.
- **No drop to 4:3 when a battle starts or when you enter or leave a town or dungeon.** The picture stays wide; the battle wipe closes in black from the edges.
- **World map buildings show up at the sides and in the zoomed rows**, not only once they're near the middle.
- **No people or monsters standing in the water or the void** at the sides: anything past the edge of the map, or on an empty cell, is hidden (Aquaria, Pazuzu's Tower and others).
- **Ice cave and Ice Pyramid**: the sides continue the ice instead of showing black or repeated pieces, and a strip of ice the game leaves across the screen after a level change now carries on into the sides too, as it does in 4:3.

Some things that look odd are the original game: the Focus Tower statue going back to its start when you leave halfway (push it all the way into the pit and it stays), and rooms in a dungeon showing their neighbours around them.

## [0.3.3](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/releases/tag/v0.3.3) — 2026-12-08 — Aquaria playtest fixes

<p align="center"><img src="https://raw.githubusercontent.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/main/docs/images/logo.png" alt="Final Fantasy Mystic Quest" width="480"></p>

**Already on 0.2.0 or later?** Press **Update** in the launcher. The next Play rebuilds once, and your saves, settings and music stay where they are.

> [!IMPORTANT]
> **You need the USA *Rev 1* ROM, not the original USA 1.0.** The setup program refuses 1.0.
>
> | | Rev 1: use this | 1.0: will not work |
> |---|---|---|
> | Usual file name | `Final Fantasy - Mystic Quest (USA) (Rev 1).sfc` | `Final Fantasy - Mystic Quest (USA).sfc` |
> | CRC32 | `2c52c792` | `6b19a2c6` |
> | MD5 | `f7faeae5a847c098d677070920769ca2` | `da08f0559fade06f37d5fdf1b6a6d92e` |
>
> Check yours in PowerShell: `Get-FileHash -Algorithm MD5 "C:\Games\Mystic Quest.sfc"` (use the path to your ROM).

##### Fixed in 0.3.3
- **Running no longer shifts the map.** On stairs, ice and hops (Bone Dungeon, Aquaria and elsewhere) running moved Benjamin a few pixels further than the game counted, so walls, paths, NPCs and the tiles drifted off until the next room. Each step now lands exactly where walking would.
- **Widescreen stays on when you talk, jump or start a battle.** The picture no longer drops back to 4:3 for a moment, or gets stuck there, after those. Turtle and stepping-stone jumps, rooms with two levels (Aquaria's ice, Bone Dungeon) and Bone Dungeon's sand room now stay wide.
- **No mirrored town at the map edge.** At the west side of Foresta (and the edges of other towns and dungeons), the sides of the screen showed the far side of the town wrapped around. They now continue the border (trees, walls) instead.

Some things that look odd are the original game: the white snow strip by Aquaria's frozen pond, a row of furniture at the very top of some houses, and the black frame when a battle ends.

##### Changed in 0.3.2
- **Hold to run is now on R2 (or Right Shift on the keyboard), not Y.** Y is the game's own button for switching your ally between Auto and Manual, so every run flipped them. SNES games never use the L2/R2 triggers, so running no longer clashes with anything. Select also works, since the game ignores it in towns and dungeons.
- **New Buttons page in the launcher** to pick the run button: R2, L2, Select only, any SNES button, or Off. The choices the game also uses say what else they do.
- If you set the run button by hand in `run_button.txt`, that setting is kept; pick R2 on the Buttons page to switch.

##### Fixed in 0.3.1
- **The game no longer closes when you change a setting.** In 0.3.0, changing anything in the settings menu (Esc / Select+L) and going back to the game showed "WriteConfigFile: no kvs row for the requested key" and quit. Settings now save normally.

##### New in 0.3.0
- **World zoom out: 1.25x or 1.5x.** With widescreen on, towns, dungeons and the world map show more of the map around you. Battles and menus stay their normal size. The status bar sits in its own black strip under the field instead of on top of the game. Set it under VIEW in the settings menu (Esc / Select+L) or in the launcher.
- **Houses and inns show only the room you're in.** Several interiors share one map in this game. In widescreen and zoom, the neighbouring rooms used to show at the edges; now they don't.
- **No more repeated rooms or black holes at the edges.** A room smaller than the screen stops at its edge instead of repeating. The black patches under the tavern barrels and in the Bone Dungeon are filled with the real floor.
- **Blurred borders (optional).** The black bars beside the picture can show a soft, darkened blur of the game, so they take on the scene's colours. Needs OpenGL output. In the settings menu and the launcher; off by default.

##### What you need
- Windows 10 or 11, 64-bit, and about 2 GB free while it builds.
- Microsoft's free [.NET 8 Desktop Runtime](https://dotnet.microsoft.com/download/dotnet/8.0) for the launcher.
- Your own **USA Rev 1** ROM (see above).

##### New install
1. Unzip `finalfantasymysticquest-0.3.2-windows-x64.zip` anywhere you can write to.
2. Run the launcher, `final-fantasy-mystic-quest.Companion.exe`, and pick your ROM on the Game page.
3. Press **Play**. The first time, the setup screen opens: let it fetch its build tools (once per PC), then choose **Generate & rebuild**. The game is built from your ROM and starts.
4. After that, Play starts the game. When a new version is out, press **Update**.

No ROM data is in this download; the game is built on your PC from your copy.

##### Also in this build
- Widescreen (16:9, 21:9, 32:9) in the field, on the world map and in battle
- Optional shaders and square pixels; run-ahead, hold-to-run (R2 / Right Shift), save states, rewind, turbo
- Erase save files, delete save states and quit to desktop from the settings menu
- Optional bug fixes, gameplay settings and cheats (all off by default)
- MSU-1 replacement music: drop a pack onto `Import Music Pack.cmd`
- RetroAchievements (Casual): sign in once with `RetroAchievements Sign-In.cmd`

Found a bug? [Open an issue](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/issues) with where you were and what you saw; a save file or screenshot helps a lot.

## [0.3.2](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/releases/tag/v0.3.2) — 2026-12-08 — hold to run on R2

<p align="center"><img src="https://raw.githubusercontent.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/main/docs/images/logo.png" alt="Final Fantasy Mystic Quest" width="480"></p>

**Already on 0.2.0 or later?** Press **Update** in the launcher. The next Play rebuilds once, and your saves, settings and music stay where they are.

> [!IMPORTANT]
> **You need the USA *Rev 1* ROM, not the original USA 1.0.** The setup program refuses 1.0.
>
> | | Rev 1: use this | 1.0: will not work |
> |---|---|---|
> | Usual file name | `Final Fantasy - Mystic Quest (USA) (Rev 1).sfc` | `Final Fantasy - Mystic Quest (USA).sfc` |
> | CRC32 | `2c52c792` | `6b19a2c6` |
> | MD5 | `f7faeae5a847c098d677070920769ca2` | `da08f0559fade06f37d5fdf1b6a6d92e` |
>
> Check yours in PowerShell: `Get-FileHash -Algorithm MD5 "C:\Games\Mystic Quest.sfc"` (use the path to your ROM).

##### Changed in 0.3.2
- **Hold to run is now on R2 (or Right Shift on the keyboard), not Y.** Y is the game's own button for switching your ally between Auto and Manual, so every run flipped them. SNES games never use the L2/R2 triggers, so running no longer clashes with anything. Select also works, since the game ignores it in towns and dungeons.
- **New Buttons page in the launcher** to pick the run button: R2, L2, Select only, any SNES button, or Off. The choices the game also uses say what else they do.
- If you set the run button by hand in `run_button.txt`, that setting is kept; pick R2 on the Buttons page to switch.

##### Fixed in 0.3.1
- **The game no longer closes when you change a setting.** In 0.3.0, changing anything in the settings menu (Esc / Select+L) and going back to the game showed "WriteConfigFile: no kvs row for the requested key" and quit. Settings now save normally.

##### New in 0.3.0
- **World zoom out: 1.25x or 1.5x.** With widescreen on, towns, dungeons and the world map show more of the map around you. Battles and menus stay their normal size. The status bar sits in its own black strip under the field instead of on top of the game. Set it under VIEW in the settings menu (Esc / Select+L) or in the launcher.
- **Houses and inns show only the room you're in.** Several interiors share one map in this game. In widescreen and zoom, the neighbouring rooms used to show at the edges; now they don't.
- **No more repeated rooms or black holes at the edges.** A room smaller than the screen stops at its edge instead of repeating. The black patches under the tavern barrels and in the Bone Dungeon are filled with the real floor.
- **Blurred borders (optional).** The black bars beside the picture can show a soft, darkened blur of the game, so they take on the scene's colours. Needs OpenGL output. In the settings menu and the launcher; off by default.

##### What you need
- Windows 10 or 11, 64-bit, and about 2 GB free while it builds.
- Microsoft's free [.NET 8 Desktop Runtime](https://dotnet.microsoft.com/download/dotnet/8.0) for the launcher.
- Your own **USA Rev 1** ROM (see above).

##### New install
1. Unzip `finalfantasymysticquest-0.3.2-windows-x64.zip` anywhere you can write to.
2. Run the launcher, `final-fantasy-mystic-quest.Companion.exe`, and pick your ROM on the Game page.
3. Press **Play**. The first time, the setup screen opens: let it fetch its build tools (once per PC), then choose **Generate & rebuild**. The game is built from your ROM and starts.
4. After that, Play starts the game. When a new version is out, press **Update**.

No ROM data is in this download; the game is built on your PC from your copy.

##### Also in this build
- Widescreen (16:9, 21:9, 32:9) in the field, on the world map and in battle
- Optional shaders and square pixels; run-ahead, hold-to-run (R2 / Right Shift), save states, rewind, turbo
- Erase save files, delete save states and quit to desktop from the settings menu
- Optional bug fixes, gameplay settings and cheats (all off by default)
- MSU-1 replacement music: drop a pack onto `Import Music Pack.cmd`
- RetroAchievements (Casual): sign in once with `RetroAchievements Sign-In.cmd`

Found a bug? [Open an issue](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/issues) with where you were and what you saw; a save file or screenshot helps a lot.

## [0.3.1](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/releases/tag/v0.3.1) — 2026-12-08

<p align="center"><img src="https://raw.githubusercontent.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/main/docs/images/logo.png" alt="Final Fantasy Mystic Quest" width="480"></p>

**Already on 0.2.0 or 0.3.0?** Press **Update** in the launcher. The next Play rebuilds once, and your saves, settings and music stay where they are.

> [!IMPORTANT]
> **You need the USA *Rev 1* ROM, not the original USA 1.0.** The setup program refuses 1.0.
>
> | | Rev 1: use this | 1.0: will not work |
> |---|---|---|
> | Usual file name | `Final Fantasy - Mystic Quest (USA) (Rev 1).sfc` | `Final Fantasy - Mystic Quest (USA).sfc` |
> | CRC32 | `2c52c792` | `6b19a2c6` |
> | MD5 | `f7faeae5a847c098d677070920769ca2` | `da08f0559fade06f37d5fdf1b6a6d92e` |
>
> Check yours in PowerShell: `Get-FileHash -Algorithm MD5 "C:\Games\Mystic Quest.sfc"` (use the path to your ROM).

##### Fixed in 0.3.1
- **The game no longer closes when you change a setting.** In 0.3.0, changing anything in the settings menu (Esc / Select+L) and going back to the game showed "WriteConfigFile: no kvs row for the requested key" and quit. Settings now save normally.

##### New in 0.3.0
- **World zoom out: 1.25x or 1.5x.** With widescreen on, towns, dungeons and the world map show more of the map around you. Battles and menus stay their normal size. The status bar sits in its own black strip under the field instead of on top of the game. Set it under VIEW in the settings menu (Esc / Select+L) or in the launcher.
- **Houses and inns show only the room you're in.** Several interiors share one map in this game. In widescreen and zoom, the neighbouring rooms used to show at the edges; now they don't.
- **No more repeated rooms or black holes at the edges.** A room smaller than the screen stops at its edge instead of repeating. The black patches under the tavern barrels and in the Bone Dungeon are filled with the real floor.
- **Blurred borders (optional).** The black bars beside the picture can show a soft, darkened blur of the game, so they take on the scene's colours. Needs OpenGL output. In the settings menu and the launcher; off by default.

##### What you need
- Windows 10 or 11, 64-bit, and about 2 GB free while it builds.
- Microsoft's free [.NET 8 Desktop Runtime](https://dotnet.microsoft.com/download/dotnet/8.0) for the launcher.
- Your own **USA Rev 1** ROM (see above).

##### New install
1. Unzip `finalfantasymysticquest-0.3.1-windows-x64.zip` anywhere you can write to.
2. Run the launcher, `final-fantasy-mystic-quest.Companion.exe`, and pick your ROM on the Game page.
3. Press **Play**. The first time, the setup screen opens: let it fetch its build tools (once per PC), then choose **Generate & rebuild**. The game is built from your ROM and starts.
4. After that, Play starts the game. When a new version is out, press **Update**.

No ROM data is in this download; the game is built on your PC from your copy.

##### Also in this build
- Widescreen (16:9, 21:9, 32:9) in the field, on the world map and in battle
- Optional shaders and square pixels; run-ahead, hold-to-run (Y), save states, rewind, turbo
- Erase save files, delete save states and quit to desktop from the settings menu
- Optional bug fixes, gameplay settings and cheats (all off by default)
- MSU-1 replacement music: drop a pack onto `Import Music Pack.cmd`
- RetroAchievements (Casual): sign in once with `RetroAchievements Sign-In.cmd`

Found a bug? [Open an issue](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/issues) with where you were and what you saw; a save file or screenshot helps a lot.

## [0.3.0](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/releases/tag/v0.3.0) — 2026-12-08

<p align="center"><img src="https://raw.githubusercontent.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/main/docs/images/logo.png" alt="Final Fantasy Mystic Quest" width="480"></p>

**Already on 0.2.0?** Press **Update** in the launcher. The next Play rebuilds once, and your saves, settings and music stay where they are.

> [!IMPORTANT]
> **You need the USA *Rev 1* ROM, not the original USA 1.0.** The setup program refuses 1.0.
>
> | | Rev 1: use this | 1.0: will not work |
> |---|---|---|
> | Usual file name | `Final Fantasy - Mystic Quest (USA) (Rev 1).sfc` | `Final Fantasy - Mystic Quest (USA).sfc` |
> | CRC32 | `2c52c792` | `6b19a2c6` |
> | MD5 | `f7faeae5a847c098d677070920769ca2` | `da08f0559fade06f37d5fdf1b6a6d92e` |
>
> Check yours in PowerShell: `Get-FileHash -Algorithm MD5 "C:\Games\Mystic Quest.sfc"` (use the path to your ROM).

##### New in 0.3.0
- **World zoom out: 1.25x or 1.5x.** With widescreen on, towns, dungeons and the world map show more of the map around you. Battles and menus stay their normal size. The status bar sits in its own black strip under the field instead of on top of the game. Set it under VIEW in the settings menu (Esc / Select+L) or in the launcher.
- **Houses and inns show only the room you're in.** Several interiors share one map in this game. In widescreen and zoom, the neighbouring rooms used to show at the edges; now they don't.
- **No more repeated rooms or black holes at the edges.** A room smaller than the screen stops at its edge instead of repeating. The black patches under the tavern barrels and in the Bone Dungeon are filled with the real floor.
- **Blurred borders (optional).** The black bars beside the picture can show a soft, darkened blur of the game, so they take on the scene's colours. Needs OpenGL output. In the settings menu and the launcher; off by default.

##### What you need
- Windows 10 or 11, 64-bit, and about 2 GB free while it builds.
- Microsoft's free [.NET 8 Desktop Runtime](https://dotnet.microsoft.com/download/dotnet/8.0) for the launcher.
- Your own **USA Rev 1** ROM (see above).

##### New install
1. Unzip `finalfantasymysticquest-0.3.0-windows-x64.zip` anywhere you can write to.
2. Run the launcher, `final-fantasy-mystic-quest.Companion.exe`, and pick your ROM on the Game page.
3. Press **Play**. The first time, the setup screen opens: let it fetch its build tools (once per PC), then choose **Generate & rebuild**. The game is built from your ROM and starts.
4. After that, Play starts the game. When a new version is out, press **Update**.

No ROM data is in this download; the game is built on your PC from your copy.

##### Also in this build
- Widescreen (16:9, 21:9, 32:9) in the field, on the world map and in battle
- Optional shaders and square pixels; run-ahead, hold-to-run (Y), save states, rewind, turbo
- Erase save files, delete save states and quit to desktop from the settings menu
- Optional bug fixes, gameplay settings and cheats (all off by default)
- MSU-1 replacement music: drop a pack onto `Import Music Pack.cmd`
- RetroAchievements (Casual): sign in once with `RetroAchievements Sign-In.cmd`

Found a bug? [Open an issue](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/issues) with where you were and what you saw; a save file or screenshot helps a lot.

## [0.2.0](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/releases/tag/v0.2.0) — 2026-12-08

<p align="center"><img src="https://raw.githubusercontent.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/main/docs/images/logo.png" alt="Final Fantasy Mystic Quest" width="480"></p>

**From this release on, the launcher updates the game for you.** Download this zip once. After that, new versions install from the launcher's **Update** button, and your saves, settings and music stay where they are.

> [!IMPORTANT]
> **You need the USA *Rev 1* ROM, not the original USA 1.0.** The setup program refuses 1.0.
>
> | | Rev 1: use this | 1.0: will not work |
> |---|---|---|
> | Usual file name | `Final Fantasy - Mystic Quest (USA) (Rev 1).sfc` | `Final Fantasy - Mystic Quest (USA).sfc` |
> | CRC32 | `2c52c792` | `6b19a2c6` |
> | MD5 | `f7faeae5a847c098d677070920769ca2` | `da08f0559fade06f37d5fdf1b6a6d92e` |
>
> Check yours in PowerShell: `Get-FileHash -Algorithm MD5 "C:\Games\Mystic Quest.sfc"` (use the path to your ROM).

##### What you need
- Windows 10 or 11, 64-bit, and about 2 GB free while it builds.
- Microsoft's free [.NET 8 Desktop Runtime](https://dotnet.microsoft.com/download/dotnet/8.0) for the launcher.
- Your own **USA Rev 1** ROM (see above).

##### Install
1. Unzip `finalfantasymysticquest-0.2.0-windows-x64.zip` anywhere you can write to.
2. Run the launcher, `final-fantasy-mystic-quest.Companion.exe`, and pick your ROM on the Game page.
3. Press **Play**. The first time, the setup screen opens: let it fetch its build tools (once per PC), then choose **Generate & rebuild**. The game is built from your ROM and starts.
4. After that, Play starts the game. When a new version is out, press **Update**. The next Play rebuilds once.

Coming from the test build? Unzip this one into a new folder, then copy your old `build\saves` folder into the new one's `build\` after the first build.

No ROM data is in this download; the game is built on your PC from your copy.

##### New in 0.2.0
- **Launcher in the zip, with an updater.** It installs new releases into the same folder and never touches saves, settings, music or your build.
- **Widescreen fixes.** No more black bands sliding at the edges of rooms, forests and houses: the picture now continues the way the map does. With square pixels (8:7), 16:9 now fills the screen instead of leaving bars on both sides.
- **Optional shaders** (sharp pixels, CRT, LCD grid, xBRZ, HQx) and **square pixels**, in the settings menu (Esc / Select+L) and the launcher.
- **Erase save files and delete save states** from the settings menu (SAVES). Each asks you to press A twice.
- **Quit to desktop** from the settings menu (bottom row).

##### Also in this build
- Widescreen (16:9, 21:9, 32:9) in the field, on the world map and in battle
- Run-ahead, hold-to-run (Y), save states, rewind, turbo
- Optional bug fixes, gameplay settings and cheats (all off by default)
- MSU-1 replacement music: drop a pack onto `Import Music Pack.cmd`
- RetroAchievements (Casual): sign in once with `RetroAchievements Sign-In.cmd`

Found a bug? [Open an issue](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/issues) with where you were and what you saw; a save file or screenshot helps a lot.

## [0.1.0-test.1](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/releases/tag/v0.1.0-test.1) — 2026-12-07

<p align="center"><img src="https://raw.githubusercontent.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/main/docs/images/logo.png" alt="Final Fantasy Mystic Quest" width="480"></p>

**First public test build.** Please play it and tell me what breaks: [open an issue](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/issues) with where you were and what you saw. A save file or a screenshot helps a lot.

> [!IMPORTANT]
> **You need the USA *Rev 1* ROM, not the original USA 1.0.** The setup program refuses 1.0.
>
> | | Rev 1: use this | 1.0: will not work |
> |---|---|---|
> | Usual file name | `Final Fantasy - Mystic Quest (USA) (Rev 1).sfc` | `Final Fantasy - Mystic Quest (USA).sfc` |
> | CRC32 | `2c52c792` | `6b19a2c6` |
> | MD5 | `f7faeae5a847c098d677070920769ca2` | `da08f0559fade06f37d5fdf1b6a6d92e` |
>
> Check yours in PowerShell: `Get-FileHash -Algorithm MD5 "C:\Games\Mystic Quest.sfc"` (use the path to your ROM).

##### What you need
- Windows 10 or 11, 64-bit, and about 2 GB free while it builds.
- Your own **USA Rev 1** ROM (see above).

##### Install
1. Unzip `finalfantasymysticquest-0.1.0-windows-x64.zip` anywhere you can write to.
2. Run `FinalFantasyMysticQuestSNESRecomp.exe` and let it fetch its build tools (once per PC).
3. Pick your ROM, then **Generate & rebuild**. The game is built into `build\` and starts.
4. Play from `build\FinalFantasyMysticQuestSNESRecomp.exe` from then on.

No ROM data is in this download; the game is built on your PC from your copy.

##### In this build
- In-game settings menu: **Esc** or **Select+L**
- Widescreen (16:9, 21:9, 32:9) in the field, on the world map and in battle
- Optional shaders (sharp pixels, CRT, LCD grid, xBRZ, HQx) and square-pixel 8:7 picture, both in the settings menu
- Run-ahead, hold-to-run (Y), save states, rewind, turbo
- Optional bug fixes, gameplay settings and cheats (all off by default)
- MSU-1 replacement music: drop a pack onto `Import Music Pack.cmd`
- RetroAchievements (Casual): sign in once with `RetroAchievements Sign-In.cmd`

Full feature list: [README](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp#features).
