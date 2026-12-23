# RetroAchievements

The game earns the official
[Final Fantasy Mystic Quest set on RetroAchievements](https://retroachievements.org/game/909)
while you play, in **Casual** mode.

## What you need

- **The USA Rev 1 ROM**, `Final Fantasy - Mystic Quest (USA) (Rev 1).sfc`
  (MD5 `f7faeae5a847c098d677070920769ca2`). It is the only dump RetroAchievements
  links to the set, and the one this port is built on. The first USA printing (1.0)
  is not accepted by the port at all; see [REV1.md](REV1.md).
- A [retroachievements.org](https://retroachievements.org) account. No account yet?
  Make one at <https://retroachievements.org/createaccount.php>.
- An internet connection while you play.

## Signing in

1. In the game folder, double-click **`RetroAchievements Sign-In.cmd`**. The
   release zip has one at its top level too, beside the launcher; it signs
   in the game the setup built in `build\` (build it first).
2. Type your RetroAchievements user name and password. The password is not shown
   while you type.
3. Start the game as usual. A message shows how many achievements you have when the
   game starts, and each unlock appears the same way.

Your password is sent once, over HTTPS, to retroachievements.org to get a sign-in
token. It is never stored, shown or logged. Only your user name and that token are
kept, in `retroachievements.token` beside the game. Treat that file like a password:
anyone who has it can earn achievements as you. Updates keep it, like your saves.

**Signing out:** run `RetroAchievements Sign-In.cmd` again and type `S`, or run
`"RetroAchievements Sign-In.cmd" /signout`. Either deletes `retroachievements.token`.
Deleting the file by hand does the same.

**Turning it off without signing out:** put `RetroAchievements = 0` under
`[General]` in `config.ini` beside the game. `RetroAchievements = 1`, or no line at
all, turns it back on. Without a token file the game never contacts
RetroAchievements, whatever `config.ini` says.

## What to expect

- **Casual mode only.** RetroAchievements does not accept Hardcore from PC ports like
  this one: they have save states, rewind and run-ahead. Your unlocks count as Casual
  (softcore). Loading a save state or rewinding restarts any achievement that was
  partway through, from that moment.
- **Internet needed.** Unlocks are sent as they happen. If the connection drops for a
  moment, the game says so and keeps retrying while you play. When you quit, it waits
  up to 3 seconds for unlocks still on their way; an unlock that could not be sent
  before you quit offline is not kept.
- **No connection, a server error or a wrong ROM never stops the game.** You just
  play without achievements.

## What turns it off

The achievement set was written for the original game. A mod that changes the
game's rules makes it a different game, so while any of these is on (the launcher's
**Mods** page), RetroAchievements is off for the whole session, and the game says
which one when it starts (`RetroAchievements off: Difficulty is on`). Turn the mod
off, close the game and start it again to earn achievements.

The in-game settings menu (Escape, or Select+L on a controller) lists the same mods.
A cheat turned on there acts at once, so achievements go off at once, for the rest
of that session; turning it off again does not bring them back until the next
launch. The other mods only change what the next launch does, so changing them in
game leaves this session's achievements alone.

| Mod | Feature | Achievements | Why |
|---|---|---|---|
| Gameplay | Battle rewards | **off** | Changes the experience and GP battles give |
| Gameplay | Difficulty | **off** | Changes monster HP, attack and magic |
| Gameplay | Enemy HP | **off** | Changes monster HP |
| Gameplay | No white magic on enemies | **off** | Changes what Cure, Heal and Life can target |
| Gameplay | Faster battle messages | on | Only message timing changes |
| Gameplay | Switch weapons while walking | on | Only when L/R work changes |
| Bug fixes | Life kills undead | **off** | Changes what the Life spell does |
| Bug fixes | Silence works | **off** | Enemies can now silence you |
| Bug fixes | Pazuzu stays on floor 6 | **off** | Changes Pazuzu's Tower |
| Cheats | Refill HP | **off** | A cheat |
| Cheats | Refill spell charges | **off** | A cheat |
| Cheats | Gold | **off** | A cheat |
| Music replacement | Replacement music (MSU-1 tracks) | on | Only the music changes |
| (display) | Widescreen | on | Only the picture changes |

Any other mod package you install, and any feature not in this table, also turns
achievements off until someone has checked it against the set.

For developers: the table is `kFfmqRaRules` at the top of `src/ffmq_ra.c`. Flip a
row's `blocks` to change a decision, and give every new feature a row (an unlisted
one blocks; the engine's developer-only Coverage Capture has an allowed row). Keep the reason under about 40 characters: it is shown on screen after
`RetroAchievements off: `. `SNESRECOMP_RA_DUMP_SET=<file>` writes the loaded set's
achievement definitions to that file after sign-in, for checking which memory each
achievement reads.

## How it works

The game runs as native code, not in an emulator, but its memory is the SNES memory
the set was written for. The official
[rcheevos](https://github.com/RetroAchievements/rcheevos) library (v12.5.0, MIT
licence, `snesrecomp/third_party/rcheevos/LICENSE`) checks the set's conditions
after every frame, exactly as an emulator would, reading the SNES work RAM and the
cartridge's save RAM. The game is recognised by your ROM file itself, not by the copy
in memory, so mods never change what it is recognised as.

Requests go out with the User-Agent
`FinalFantasyMysticQuestRecomp/<version> (Windows)` plus the rcheevos version (the
sign-in script sends `... SignIn` instead), and nothing about you or your computer.
A build made with `-DSNESRECOMP_DISABLE_RETROACHIEVEMENTS=ON` has no
RetroAchievements code at all.
