# Agent notes: Final Fantasy: Mystic Quest Recomp

A port of the US Rev 1 game built on snesrecomp, checked out as the
`snesrecomp/` submodule (our fork, branch `ffmq/linux`). The game-specific code
is in `src/` and `recomp/`, the launcher in `launcher/`, the shared engine in
`snesrecomp/`. [README.md](README.md) covers building and running.

## Before writing anything

- Check [What this fork adds](snesrecomp/README.md#what-this-fork-adds) and
  [WIDESCREEN_PATTERNS.md](snesrecomp/docs/WIDESCREEN_PATTERNS.md) first. A new
  pin does not turn on what is marked **Opt-in**; the game has to call it.
- [HANDOFF.md](HANDOFF.md) is the history, oldest first: what was tried, what
  was measured, and why the code is the way it is. Search it for the room, the
  address or the symptom before changing something. Add a dated section at the
  end after a change worth explaining.

## Rules

- Never edit `src/gen/` by hand. Change `recomp/` or the framework, then run
  `tools/regen.sh`.
- Never commit the ROM or anything made from it (`src/gen/`, `recomp/funcs.h`,
  sounds, PGO profiles). `.gitignore` blocks these.
- In per-frame hooks, skip host side effects (files, settings, recordings)
  while `RtlSpeculativeFrame()` is true: run-ahead runs extra frames.
- The launcher is the Companion Launcher in `launcher/`. Do not add recomp-ui.
- Release file names must not change: RecompLauncher looks for them.

## Widescreen: what fills the sides

1. The room's own map data (`RoomEntry` in `src/ffmq_widescreen.c`).
2. Battle backgrounds and other repeating pictures: their own tiles, repeated.
3. No real source: leave that side empty. Never show whatever is in VRAM.
4. Never mirror the picture, blur it or invent art.

Rooms here wrap at their edges on purpose, and one map often holds several
rooms. `RoomIsolate` hides the others; the comments beside each rule name the
place that needed it. Judge a change by walking through places, not from
stills, and include doors, wipes, and battle start and end. The middle 256
columns must stay the same as in 4:3.

## Testing

- Run the game headless: `SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy`, with
  `--no-launcher --unpaced`. See
  [HEADLESS_GATES.md](snesrecomp/docs/HEADLESS_GATES.md).
- Test what the change touches, once, and say what was not tested.
- For host speed, follow [PERFORMANCE.md](snesrecomp/docs/PERFORMANCE.md).
