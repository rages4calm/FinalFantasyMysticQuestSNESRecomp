# Replacement music (MSU-1 packs)

The game can play CD-quality recordings in place of its original music, one
file per song. It uses the same files as the existing FFMQ MSU-1 packs, so any
pack made for the SNES MSU-1 patch works here unchanged. Sound effects are not
affected, and a song with no file plays the original music.

The feature is the **Music replacement** mod (`ffmq.music`). It is off until
you import a pack.

## 1. Get a pack

FFMQ packs are listed in the zeldix.net forum thread
**"Final Fantasy - Mystic Quest"** (<https://www.zeldix.net/t2045-final-fantasy-mystic-quest>), under
"PCM Packs" in the first post:

| Pack | Download | Notes |
|---|---|---|
| **Sean Shakianski** mastered soundtrack, presented by PepilloPeV | box.com, `FinalFantasyMq-Shianski-PresentedByPeV.rar`, about 185 MB (all 26 songs; about 285 MB once imported) | The one to get. |
| **Breath of Fire 3** interpretation by Oipo | `ffmq_bof3_msu.zip` | Host not answering (checked 2026-12-07). |
| **Lords of Thunder** interpretation by Oipo | `ffmq_lot_msu.zip` | Same host, same state. |

A PCM pack is a set of `.pcm` files named `ffmq_msu1-1.pcm` to
`ffmq_msu1-26.pcm`.

You do **not** need the small `ffmq_msu1.zip` patch kit (an `.ips`, `.asm`,
`.msu` and a readme). That kit patches a ROM for an MSU-1 console or emulator.
It has no music in it, and this port plays the tracks by itself, so the ROM
stays unpatched.

## 2. Import it

In the game folder (in an unpacked release zip, the copy at the top level,
beside the setup program, works too: it imports into the game the setup built
in `build\`, so build it first):

1. Drop the pack's `.rar`, `.zip` or `.7z` (or its extracted folder, or the
   `.pcm` files) onto **`Import Music Pack.cmd`**. There's no need to
   extract it first. You can also double-click it and pick the files.
2. It copies the tracks into `music\`, checks that each is MSU-1 audio,
   lists which of the 26 songs the pack covers, and turns the mod on.
3. Start the game.

`.rar` and `.7z` packs are unpacked with Windows' own `tar` (Windows 11
reads both), or with 7-Zip if that is installed. If neither can open the
archive, the importer says so; extract it yourself and drop the folder.

Importing another pack replaces the previous one.

### By hand

Copy the `.pcm` files into the `music` folder next to the game. Then, in the
launcher, open **Mods** and turn on **Music replacement > Replacement music
(MSU-1 tracks)**. The files may keep any name prefix, as long as they end in
`-<number>.pcm`. If the folder holds several packs, the one with the most
tracks is used.

To use a folder somewhere else, set the `SNESRECOMP_MSU1` environment
variable to it.

## 3. Go back to the original music

Run `Import Music Pack.cmd /remove`, which deletes the imported tracks and
turns the mod off. Turning the mod off alone also works, and keeps the files.

## Track list

Track numbers are the game's own song numbers (Conn's track map). Track 21
plays once; the others loop.

| # | Song | # | Song |
|---|---|---|---|
| 1 | Battle 1 | 14 | Phoebe's cutscene |
| 2 | Battle 2 | 15 | Foresta |
| 3 | Battle 3 | 16 | Foresta (2) |
| 4 | Victory | 17 | Faeria town |
| 5 | World map | 18 | Windaria town |
| 6 | Fossil Labyrinth | 19 | Rock 'n' Roll |
| 7 | Ice dungeon | 20 | Rock theme |
| 8 | Lava Dome | 21 | Party member joins |
| 9 | Pazuzu's Tower | 22 | Party defeated |
| 10 | Waterfall and dungeons | 23 | Hurry up |
| 11 | Middle tower | 24 | Title screen |
| 12 | Doom Castle | 25 | Ending |
| 13 | Forest | 26 | Crystal restored |

## Music player

To listen to the soundtrack, open the in-game settings menu (Esc, or Select+L on
a controller) and pick **MUSIC PLAYER** in the MUSIC section.

| Button | What it does |
|---|---|
| Up / Down | choose a song (Left / Right, L / R: a page) |
| A | play it (A again on the playing song stops it) |
| Y | Play All: every song in order, then round again |
| B | back to the game |

The list shows each song's length: what Play All plays of it, the intro and two
passes of its loop (one pass of the world map's long loop). The playing song is
marked in gold with its time. With a pack installed you hear its tracks; songs
without a file play the original.

Closing the player puts the game back exactly where it was, the area's song
included, so it is safe to open anywhere, even in a battle. (The game keeps
running underneath while it is open, because the game's own sound driver plays
the songs; that time is simply undone.)

**AREA SONG**, the row under it, changes the song playing in the game itself.
It plays when you close the settings menu, until the game changes the music in a
new area or a battle.

## Notes

- **Netplay:** give every player the same mod setting and the same music
  files.
- **Format:** standard MSU-1 audio: the `MSU1` header, a 32-bit loop point,
  then 44.1 kHz 16-bit stereo PCM.
- **How it works:** `src/ffmq_qol.c` hooks the sound driver where it starts a
  song (`$0D:81FC`). If that song has a track, the game's music is muted and
  the track plays; stop and fade commands stop it. The driver's state stays as
  it would be in the original, so saves and netplay are unaffected. Song ids
  are listed in `docs/GAME_FLAGS.md`.
