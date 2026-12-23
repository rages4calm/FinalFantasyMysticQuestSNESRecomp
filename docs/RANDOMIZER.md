# The Final Fantasy Mystic Quest Randomizer

The Companion includes the official **Final Fantasy Mystic Quest Randomizer**: the same one as
[www.ffmqrando.net](https://www.ffmqrando.net/), version **1.7.3**, by wildham and contributors. Your seed is
made on your own PC from your own ROM, and it is **the same seed the website would give you, byte for byte**. You
can race it or share it with players on the website, on emulators or on this port, and everyone sees the same
title-screen hash.

The game you play is then built for that seed: the shuffled items, enemies, maps and the randomizer's own changes
run as a native PC game, with widescreen, run-ahead, shaders, controllers and music packs, the same as the normal
port.

<p align="center">
  <img src="images/randomizer-window.png" alt="The Companion's Randomizer window: seed, preset, flags, title hash, and a list of seeds" width="70%">
</p>

## What you need

- **The Companion from a release** (the Windows zip from the
  [releases page](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/releases)), with **Run setup**
  done once for the normal game. Seeds are built the same way.
- **Your ROM**, the one the Companion already uses: *Final Fantasy - Mystic Quest (USA) (Rev 1)*. The randomizer
  also accepts the original USA 1.0 ROM and makes the same seeds from it.
- About **1-2 minutes** to build each new seed, and about 30 MB of disk space per seed.
- The game folder's path must use plain English letters, digits, spaces and the usual punctuation. A folder
  name with accented or non-Latin letters stops seed builds, and the Randomizer window says so: move the whole
  game folder (for example to `C:\Games\FFMQ`) and your saves move with it.

## Make a seed

1. In the Companion, press **Randomizer** (beside **Play**, and under **Tools**).
2. Choose where the seed comes from:
   - **Paste a link.** Got a link from a race or a friend, like
     `https://www.ffmqrando.net/?s=1A2B3C4D&f=OIwwGolut0gJ`? Paste the whole link into the box at the top. The
     seed and flags fill in by themselves. A flag string alone works, and so does a seed's file name from the
     website (`FFMQR_1.7.3_1A2B3C4D_OIwwGolut0gJ.sfc`) or its spoiler log's name.
   - **Pick a preset** under **Flags from**: the website's presets, from Beginner and Quick Play to the SGL and
     Season race settings. **SGL 2022** is what the website starts with. Some presets choose part of their
     flags from the seed, exactly as the website does, so the flags change when you change the seed.
   - **Set the flags yourself** with **Edit flags…**. Every option is there, with the website's names and help
     (hover over an option to read it).
3. **Seed:** keep the random one, press **Roll** for another, or type one (up to 8 characters, 0-9 and A-F).
4. Look at the **Title hash**, for example `NMMIOOON`. It is worked out from the seed and the flags. The game's
   title screen shows the same eight letters, and so does the website for the same link. **In a race, everyone's
   hash must match.**
5. Press **Make seed and build its game**. Making the seed takes a moment; building its game takes a minute or
   two the first time. The seed then appears under **Your seeds**.
6. Select it and press **Play**. Check the title screen shows your hash.

<p align="center">
  <img src="images/randomizer-seed.png" alt="A randomizer seed running in 16:9 widescreen: the old man in Level Forest asks Benjamin to shove a boulder aside" width="80%">
</p>

### Cosmetics

**Cosmetics…** sets what the website calls *Preferences*: Benjamin's sprite (149 to choose from) and palette,
the window colour, music shuffle or mute, the Dark King's true form, fewer flashes in battle, and turning the
randomizer's speed-ups off. Cosmetics **never change the seed, the flags or the hash**, so you can race with
any of them. With them all at the website's defaults, your ROM is byte for byte the website's file.

### Race seeds

Tick **Race seed** before making a seed to play it with only the mods that leave the game's rules alone. For
that seed it turns off:

- the cheats (refill HP, refill spell charges, gold),
- battle rewards, difficulty, enemy HP, no white magic on enemies, faster battle messages and **smarter allies**,
- the **Silence works** fix.

Widescreen, zoom out, shaders, run-ahead, controllers, music packs and every display setting stay as you set
them. **Rewind, save states and turbo stay available**, because they are part of the PC port, not of the game;
if your race bans them, simply don't use them. The window lists what it turns off before you build.

### Your seeds

Each seed is its own game, kept in `seeds\` inside the game folder, with:

| File | What it is |
|---|---|
| `rom.sfc` | the seed's ROM, the same as the website's download |
| `spoiler.txt` | where every item is (unless the flags turn spoilers off) |
| `gameinfo.txt` | the seed's settings, as the website shows them |
| `saves\` | this seed's own saves: they never mix with your normal game or other seeds |
| `seed.json` | the seed, flags, cosmetics, hash and when it was made and played |

The buttons under the list:

- **Play** plays the selected seed (double-click works too). If the game was updated since the seed was built,
  the button says **Build and play** and rebuilds the seed's game first; your saves stay.
- **Build again** rebuilds a seed's game.
- **Copy share link** copies the website link for the seed. Cosmetics are not part of a link.
- **Spoiler log…** opens the spoiler log, after asking, since it shows every key item.
- **Open folder** opens the seed's folder.
- **Delete…** removes the seed with its saves, after asking. You can make the same seed again from its link,
  but its saves are gone.

**Play** in the main Companion window always plays the normal, unrandomized game.

## How seeds and the port's features fit together

The Companion never lets a seed run with a setting that would fight the randomizer. These are applied for you,
every time a seed starts:

| Feature | In a seed | Why |
|---|---|---|
| Widescreen, zoom out, shaders, pixel shape, window, run-ahead, controllers, keys | **Yours**, copied from the Companion | display and input only |
| Music packs (MSU-1) | **Work**, through the randomizer's own music player | the randomizer brings its own MSU-1 support |
| Smarter allies, smooth song changes | **Yours** (off for race seeds: smarter allies) | they read the seed's own data, so they fit any seed |
| Battle rewards, difficulty, enemy HP, faster battle messages, no white magic on enemies, cheats, Silence works | **Yours** (off for race seeds) | |
| Life kills undead, new companions keep their resistances | **Always on**, from the randomizer itself | every seed already has the same fixes built in |
| Pazuzu stays on floor 6 | **Off** | the randomizer changes that tower, so the fix does not apply |
| Hold to run | **Off** | the randomizer's own faster walking replaces it |
| RetroAchievements | **Off** | the achievement set exists only for the original game |

Seed games use your Companion settings: change mods and display options in the Companion, not in the seed's
in-game menu, since the Companion writes them again each time a seed starts.

## Troubleshooting

- **"Randomizer seeds are built by the release's setup program…"**: open the Companion from the folder you
  unzipped the release into. A source checkout cannot make seeds (developers: see below).
- **The hash differs from a friend's.** Compare the flags as well as the seed: a link from another randomizer
  version can read as valid flags with a different meaning. This Companion makes **1.7.3** seeds; the window
  warns you when a pasted file name or link is from another version or from the beta site
  (dev.ffmqrando.net).
- **A seed's build failed.** The window shows the reason; the full log is `build-rando\build\snesrecomp_rebuild.log` in
  the game folder. **Build again** retries.
- **"Build and play" after every update.** That is expected: an update changes the port's code, so each seed's
  game is rebuilt once. Seeds, saves and hashes are unchanged.

## Credits

The randomizer is **Final Fantasy Mystic Quest Randomizer** by **wildham** and contributors, MIT licence:
[github.com/wildham0/FFMQRando](https://github.com/wildham0/FFMQRando) and
[www.ffmqrando.net](https://www.ffmqrando.net/). Its source is in `third_party/FFMQRando/` with its licences
(`LICENSE`, `LICENSE-THIRD-PARTY`: YamlDotNet MIT, RomUtilities and BigGustave Unlicense), unchanged except for
the build file. Please report problems with seed *logic* to the randomizer's own community, and problems with
how a seed *runs* on this port to this project's
[issues](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/issues).

---

## For developers

### How a seed is made and built

1. `launcher/Randomizer/RandoGenerator.cs` calls the vendored library (`third_party/FFMQRando`, built as
   `FFMQLib.dll`) exactly as the website does, on a thread with the invariant culture (the library parses numbers
   with the current culture, so a Turkish or German Windows would otherwise change seeds).
2. `RandoBuilder.Create` writes `seeds\<version>-<seed>-<flags hash>[-c<cosmetics hash>]\` with the ROM, logs
   and `seed.json`.
3. `RandoBuilder.BuildAsync` builds the seed's game in `build-rando\` with the launcher's own builder (`SetupBuild.cs`)
   (`SetupPack.BuildAsync` with a *variant*: `SNESRECOMP_ROM_IDENTITY_FILE`, `SNESRECOMP_CFG_DIR`,
   `SNESRECOMP_GEN_DIR`, `SNESRECOMP_CMAKE_ARGS`, read by `snesrecomp/host/snesrecomp_codegen_host.c`):
   - `build-rando\rom_identity.txt` names the seed ROM's digests;
   - `build-rando\cfg\` is `recomp\` with `recomp/randomizer/overlay.txt` applied: it comments out the few
     cfg lines that describe code the randomizer rewrites in every seed (two hooks, the music driver it
     replaces with its own MSU-1 driver, and an IRQ dispatch it patches);
   - `build-rando\mods\` is the mod catalog with each manifest's `rom_sha256` set to the seed's;
   - CMake gets `-DFFMQ_RANDOMIZER=ON` (no hold-to-run, no Pazuzu fix, no music mod, a seed-only ROM check) and
     `-DSNESRECOMP_DISABLE_RETROACHIEVEMENTS=ON`.
   The built exe and its runtime files are copied into the seed folder. The normal game's `build\` is never
   touched.
4. `RandoBuilder.Play` copies the Companion's `config.ini`, `keybinds.ini` and `widescreen.txt`, writes the
   seed's `mods\preloaded\state.toml` from the main one through `SeedRules` (the conflict rules in the table
   above), and starts the seed's exe with `--no-launcher --rom <seed rom>`.

### Updating the randomizer

1. `tools/update_randomizer.sh <commit>` replaces `third_party/FFMQRando` and updates `PIN.txt`.
2. Check `FFMQRandoLib.csproj`'s package versions against upstream's `FFMQLib.csproj`, then
   `powershell -File launcher/build.ps1` (update the lock files with `dotnet restore --force-evaluate`).
3. Make seeds of every website preset plus a heavy custom flag set, and run
   `python tools/rando_check.py <seeds…>`. Every `expect_bytes` line left after the overlay must match every
   seed. Fix the overlay until it does, and set `randomizer X.Y.Z` at its top to the new version.
4. Download two or three of the same seeds from the website and compare SHA-256 with the Companion's: they must
   be identical. Put the new hashes in `launcher/tests/RandoTests.cs`.
5. Run the launcher tests with `FFMQ_TEST_ROMS` (byte-for-byte seeds, also under a Turkish culture) and with
   `FFMQ_TEST_SETUP_PACK` + `FFMQ_TEST_ROM_FILE` (a real seed build), then play a seed from boot through a
   battle.
