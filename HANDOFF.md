# Handoff: boot status (2026-12-02)

> **Status (end of day): it boots.** Native build: title, logo fly-in,
> crystals, Start, name entry, a new game on the Hill of Destiny, and the
> first story dialogue, with the TAS's own inputs. It goes off the rails
> around frame 3,000 (BRK at `$3A:7F83`). **Fixed (fix 5 below):** it now
> runs 12,000 frames with the TAS's inputs, through the first battle against
> the Behemoth, without a crash. The TAS drifts out of step there, which is
> expected on a port, so beyond that point it needs a played or re-recorded
> input.
> The fixes that got it there are below, under "Fixed".

## Testing anywhere in the game: the oracle-to-port bridge

`src/ffmq_bridge.c` installs a snapshot of the real machine, taken by the
bsnes v115 oracle at any TAS frame, into the running port. The movie then
continues from that frame. That lets the port be tested deep into the game
without anyone playing it there, and without the TAS staying in sync from
power-on.

```sh
# oracle (../.local/bsnes115-oracle): snapshot after N movie frames
ORACLE_SNAP_AT=20000 ORACLE_SNAP_OUT=f20000.ffqs bsnes115-oracle --rom ROM --bk2log "Input Log.txt" --out . --frames 20005
# the TAS input from frame N, placed at port frame P
python ../.local/tools/recording_to_script.py ffmq.recording.json from20000.txt --from 20000 --at 120
# port: install at frame P, then play on
FFMQ_BRIDGE=f20000.ffqs FFMQ_BRIDGE_AT=120 build/FinalFantasyMysticQuestSNESRecomp.exe --no-launcher --rom ROM   --input-script from20000.txt --capture-out DIR --capture-from 121 --capture-every 150 --exit-at-frame 1021
```

The snapshot is taken at the start of vblank, with bsnes's threads synced to
instruction boundaries. Usually that's in the middle of the line-216 IRQ
stage's per-frame work, whose interrupt frames live on the WRAM stack and so
cross with it. It carries:

- WRAM, VRAM, CGRAM, OAM and SRAM;
- APU RAM, the DSP registers, and the SPC700's registers, ports and timers;
- the 65816's registers;
- the last value written to every `$21xx/$42xx/$43xx` register, whether by
  the CPU, DMA or HDMA (a hook in bsnes's `Channel::writeB`). Writes are
  counted only in banks `$00-3F/$80-BF`: FFMQ keeps buffers at
  `$7E:21xx` that otherwise read as PPU writes.

The IRQ timers (`$4207-$420A`) and WRIO (`$4201`, which gates the `$2137`
latch) come from bsnes's decoded state, not from the last write.

Checked: from movie frame 20,000 the port's VRAM and CGRAM matched the real
game byte for byte 300 frames later, in the middle of a battle. From 20,000
and from 20,450 it plays the Bone Dungeon fights to "Defeated the enemy". Not
crossed: DSP voice envelopes (notes restart on the next key-on) and mid-frame
PPU latches. Expect a garbled frame or two right after the install.

## Whole-game sweep (bridge) and region-paced code

`../.local/tools/bridge_sweep.py` starts the port from oracle snapshots taken
every 10,000 TAS frames (31 points, 2:46 to 85:58) and plays 60 s of the TAS
from each. It flags guest BRK, watchdog, interpreter cap, timeout and freeze,
and writes `sweep/REPORT.md` plus a screenshot sheet per point. The oracle
takes all 31 snapshots in one run (`ORACLE_SNAP_EVERY=10000`). It saves its
whole memory around each snapshot's thread sync and restores it afterwards,
so the replay is unchanged: final hash `da46edaf`, and each snapshot is
byte-identical to a standalone one.

- **First sweep:** 22/31 clean. The 8 crashes were all in the raster-IRQ
  scanline trick (BRK at `$B862`/`$B8B4`/`$B8D0`). The IRQ landed more than
  about 10 lines late because a compiled routine (`$DC63`, `$DFFF`) ran past
  the comparator line before it could yield. The trick tolerates only a few
  lines of slack: `3V + $0F` must keep the M flag set.
- **Fix:** `recomp/generate.toml` now sets `instruction_blocks = true` and
  `region_paced = true` (snesrecomp `docs/REGION_PACED_TIMING.md`). Compiled
  code charges exact clocks and checks the IRQ deadline at every instruction
  boundary.
- **Second sweep:** **31/31 clean**, at 133-182 fps headless (165 on
  average, up from 72-150). Power-on boot still runs 12,000 frames of the
  TAS (title, opening, Behemoth) at 168 fps.
- `FFMQ_DEBUG_LATE=1` prints the interrupted address at every raster-IRQ
  entry: a late IRQ points straight at the compiled code that overran.

Two caveats:
- Run the sweep with `--jobs 1`. Parallel starts collide on the mods state
  file ("cannot publish mod state").
- The sweep proves "no crash, no freeze" over 60 s per point, not
  correctness. Correctness checks so far: VRAM and CGRAM byte-identical to
  bsnes 300 frames after a bridge, and the battles playing to "Defeated the
  enemy".

## Fidelity sweep (state, not just "no crash")

`../.local/tools/fidelity_sweep.py` bridges the port in at every 10,000th TAS
frame, plays 300 frames (5 s) of the TAS, dumps the port's state, and diffs
it against the oracle's snapshot 300 frames later. The oracle takes both sets
in one run: `ORACLE_SNAP_EVERY=10000 ORACLE_SNAP_OFFSET=300`.

- **23 of 31 points match:** VRAM, CGRAM and OAM identical, WRAM within
  0-77 of 128 KiB. That's mostly timers and counters, and 5 points are
  byte-perfect.
- **8 points diverge** (20k, 40k, 70k, 90k, 190k, 210k, 220k, 300k, 310k).
  The one inspected (40k) is input timing, not emulation: both machines play
  the same scene in step, then a TAS press that skips Phoebe's text lands a
  frame off on the port, so the text box stays open and play drifts. The rest
  sit in similar fast text and menu input. To separate real bugs from this,
  the next tool would feed the TAS by game input polls instead of by frames.
- **Oracle fix:** export OAM with `snes_read_oam()`. With the fast PPU,
  bsnes keeps sprites outside the generic OAM memory region, so the region
  read zeros.
- **Headless:** sweeps run with `SDL_AUDIODRIVER=dummy`, plus
  `SDL_VIDEODRIVER=dummy` for `--script` dump runs. Don't force dummy video
  for `--capture-out` runs: capture mode is already windowless and needs its
  own video driver.

## Poll-synced input and where the remaining divergence comes from

- **Poll-synced TAS input:** with `FFMQ_POLLS=polls.txt` the port gets the
  TAS input one entry per game controller read. The file is written by the
  oracle with `ORACLE_POLLS=...`: "movie_frame pad" for each of the 304,423
  frames whose input the real game read. FFMQ reads the pad in one routine,
  `$00:8BA0`, through `LDA $4218` at `$8BC2`/`$8BC7`/`$8BDF`. The bridge
  hooks those three and loads the next consumed value just before each read.
  It works from power-on (no `FFMQ_BRIDGE`) or from a snapshot (it starts at
  the snapshot's frame). `FFMQ_POLL_REPORT=1` prints reads per 60 frames.
- **Lag matches the console:** after a bridge at 40k and 50k the port makes
  59/119/179/239 controller reads per 60/120/180/240 frames, against 60/120/180/240
  on bsnes. That's read for read, one behind from the first frame.
- **The install is exact:** bisecting the 40k point, the port matches bsnes
  at +1, +2, +10, +50, +100, +110, +120 and +130 frames. VRAM is identical
  and WRAM is identical apart from 1-2 bytes in the unused stack page.
- **The first divergence is between +130 and +140:** the `$00DD` bit-6
  "work pending" flag (set by `$E65F`/`$F0B0` with `LDA #$40 / TSB $DD`,
  cleared by the per-frame task at `$83DF`) is still set on the port, and the
  `$19A6` counter (`INC` at `$01:852D`) is one behind. Same logic, finishing
  later in that frame. Once the line-216 IRQ's per-frame work catches the
  main thread at a different point, inputs land on different state and the
  scene drifts. Phoebe's dialogue at 40k is that.
- **It's sub-frame CPU timing, not a logic bug.** Over 140 frames, the main
  thread is busy at the line-7 IRQ 30x on bsnes and 31x on the port, and at
  line 216 6x on both. The `$01:852D` probe shows the same code reached at
  the same line in most frames, but 10-25 lines apart in some.
  `FFMQ_DEBUG_PC=hex24` only fires when the instruction is interpreted, so it
  sees too few compiled runs to say which routine is slow. The next tool
  would be a per-function cycle count on both sides.
- **For players this doesn't matter:** the game logic is right, as the
  23/31 identical points and the lag match show. It matters for frame-exact
  TAS sync and for the fidelity sweep.

## Status 2026-12-02 (late): player-facing checks

- **Cycle drift: fixed in snesrecomp** (fork `fix/ffmq-cycle-drift`
  0860c168, pinned here in f998288). Region-paced code now settles DRAM
  refresh and HDMA stalls before its IRQ deadline poll. Before, a stall paid
  late made the line-7 IRQ two instructions late, which pushed the nested
  H-IRQ between `CLI` and `WAI`. Fidelity sweep: **30/31 points
  state-identical**, and 40000 is now VRAM 0 / WRAM 22. 20000 still
  diverges, and identically with everything interpreted, so it's a separate
  bug.
- **Sound: works.** A 20 s headless capture of boot and title is silent for
  2 s (boot), then has steady audio (peaks 3,500-9,000).
- **Gaps:** a 15-minute `tas_explore` run against this build's
  `program_manifest.json` found 231 entry points that still run in the
  interpreter, out of 1,523 used. It was 1,474 before seeding. They're in
  `../.local/explore-manifest/gaps.json`.
- **Save screen: fixed in snesrecomp** (fork `f4ec17a0`, pinned here in
  96fc7c5). A 16-bit store to `$2118` took a word fast path,
  `WriteVramWord` in `common_rtl.c`, that ignored the VMAIN remap and
  increment mode and bypassed `ppu_write`. The fast path is gone. The save
  screen's VRAM now equals bsnes byte for byte, and its three "Empty!"
  slots draw. **Save/load round trip checked:** saving to slot 1 in Focus
  Tower gives "Save Completed" and writes `saves/save.srm`. After a fresh
  boot, the file screen lists it (Focus Tower 1F, Level 10, 00:34), and
  loading it resumes there. The fidelity sweep is still 30/31.
- **Superseded, the original report:** Save screen broken. Opening Save
  shows noise instead of three "Empty!" boxes. The font blitter `$00:8E54`
  writes VRAM through direct page `$2100` with VMAIN `$88` (remap mode 2).
  The port matches bsnes on every register and loaded word and on the VRAM
  pointer, but the bytes land in VRAM unremapped. The suspect is the
  runner's deferred PPU write journal resolving addresses after the game
  restores VMAIN to `$80`. The repro is in
  `../.local/savetest/` (`map.ffqs`, `in1.txt`, `dump2.txt`,
  `save-real.ffqs`). The TAS never saves (its SRAM stays at power-on
  contents), so the save and load round trip is untested until this is
  fixed.

## Fixed

1. **WAI inside an IRQ handler** (framework, fork branch
   `fix/wai-inside-irq-handler`, pinned here). FFMQ's raster handlers
   CLI/WAI for the same line's H-IRQ, which runs nested, then restore X.
   The bridge stepped over that WAI and the beam driver never halted after a
   handler, so the nested handler later fired over the main thread and
   clobbered its X. That froze the title fly-in (X never reached `$8B66`)
   and crashed the native build at `$B846`/`$B86F`.
2. **APU timeline:** `src/main.c` defaults `SNESRECOMP_APU_MASTER_CLOCK=1`.
   Without it the SPC stops answering the title's sound stream.
3. **The IRQ-to-main handover stays interpreted:** `tas_0092FC` and
   `tas_00C7D8` are `emit = false`. Start on the title runs `$92F0` from
   inside the per-frame IRQ, which re-enables IRQs, waits frames and
   `JMP $803A` without an RTI. Native code there hit the watchdog.
4. **RTI used as a jump stays interpreted:** `ffmq_rti_dispatch` ($00:97BE,
   `emit = false`). A `JSL` is followed by an inline table. The routine
   rewrites the stacked return to the chosen entry and dispatches with
   `RTI`. Compiled, the RTI ran as a plain return and left the stack a byte
   off, so the first battle crashed with a BRK at `$3A:7F83`. Found by
   bisecting the 139 native functions first used in frames 2800 to 3400
   (`.local/tools/bisect_native.py`). It's the only RTI in the game outside
   the four raster-IRQ stages.
5. `src/game_rtl.c` has env-gated probes: `FFMQ_DEBUG_FLYIN=1` prints
   registers at the fly-in loop and at each IRQ stage; `FFMQ_DEBUG_BRK=1`
   dumps registers, the stack and the `$0110-$013F` trampolines at the game's
   BRK vector.

The rest of this file is the diagnosis as it was written before the fixes.


## Where it stands

- Generate: 1,052 roots, giving 1,130 AOT variants and 232 LLE. The roots
  were seeded from a bsnes v115 TAS oracle, see `recomp/symbols.toml`.
- Build: Ninja plus the retcomm clang toolchain. Visual Studio isn't
  installed on this machine.

  ```sh
  T=~/.local/share/retcomm/toolchains/cmake-clang-v1/latest
  cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_COMPILER=$T/bin/clang.exe -DCMAKE_CXX_COMPILER=$T/bin/clang++.exe \
    -DCMAKE_PREFIX_PATH=$T/deps -DZLIB_ROOT=$T/deps
  cmake --build build --parallel
  ```

- Headless check:

  ```sh
  build/FinalFantasyMysticQuestSNESRecomp.exe --no-launcher --rom ROM \
    --capture-out DIR --capture-every 250 --input-script tas-script.txt --exit-at-frame 3000
  ```

  `tas-script.txt` is the TAS's input converted to the host's input-script
  format.

## Blocker 1: the raster IRQ is late in the AOT build

At frame 44 the game's IRQ handler (`$00:0117` JML to `$00:B82A`) latches the
V counter (`$2137`, `$213D`). It then turns the scanline into CPU flags:
`ASL; ADC $0118; ADC #$9A; PHA; PLP`. On real hardware (bsnes v115, traced
with the oracle's `ORACLE_TRACE_213D`) the latched lines are **7 and 216**
every frame, and the flags come out as M1X0. The port latches **v=225**
(`SNESRECOMP_HV_LOG=1`), so the flags come out wrong. `LDA #$40` then reads
three bytes, execution falls into a `00` at `$00:B846`, and the game takes the
BRK to its crash loop at `$00:8254`.

An all-LLE build, the bare scaffold symbols, does **not** BRK in 3,000
frames. So the late IRQ comes from AOT code that runs past the comparator
line without yielding.

Next step: the Illusion of Gaia port's own `src/game_rtl.c`, which runs
sliced guest execution and services a raster IRQ on the comparator line
during rasterization. Alternatively, find which AOT function is running
across line 216 and make it yield.

## Blocker 2: the all-LLE build shows a black screen

With no crash, the LLE build still shows only a small sprite on black at
frames 1 to 2,500. On bsnes v115 with the same input, the game is in Hill of
Destiny gameplay by frame 1,000. Not investigated yet. Candidates are
brightness or HDMA setup, and the input-script frame alignment, since the TAS
presses A from frame 1.

## Update (same day): what the two blockers really are

Both come down to **FFMQ's raster-interrupt chain**. The game's frame is
driven by IRQs, not NMI. `$0112` holds `$21`: V-IRQ plus auto-joypad, with
NMI off. The IRQ trampoline `$0117: JML $00:xxxx` gets its target rewritten
at `$0118` by each handler, so one frame runs a chain of stages:

| Stage | Line (bsnes) | Does |
|---|---|---|
| `$B82A` | 216 | latches V, turns the line into flags (`PHA/PLP`), busy-waits on the line |
| `$B86C` | (vblank) | force blank, sets VTIME 7, runs the per-frame work (`JSR $8B69`), sets the frame flag `$D8` bit 6 |
| `$B898` | 7 | latches V, the same flag trick |
| `$B8DA` | 7+ | restores INIDISP from `$0110`, screen on |

The main thread parks in `$0C:8000` (wait for `$D8` bit 6) between frames.
The handlers rely on that: `$B86C` begins with `LDA #$80`, which only
decodes correctly in 8-bit A, which the parked main thread guarantees.

- **AOT build:** the IRQs land late or while the main thread is still in
  16-bit code. The result is a BRK at `$00:B846` (v=225 instead of 216) or,
  with RetroRecomp's bridge patches, at `$00:B86F` (M=0 on entry to `$B86C`).
- **LLE build with `SNESRECOMP_APU_MASTER_CLOCK=1`:** the APU upload now
  matches bsnes write for write, and the title logo draws, but the fly-in
  never finishes. The loop at `$0C:89E8` (`JSL $0C8000; JSR $8A76;
  CPX #$8B66; BNE`) never sees X wrap to `$8B66` (`$0C:8A93` is never
  reached), and the same frame repeats. Without the master-clock APU it
  hangs earlier, in the SPC upload handshake at `$0D:84C4`.
- Ruled out: snesrecomp's per-game fast-forwards (`SNESRECOMP_NO_VBLANK_FF`,
  `SNESRECOMP_NO_D9FF`: no change). FFMQ never uses the `PEA $C2AE` hack.

### The fix to build next

An FFMQ frame driver in `src/game_rtl.c`, modelled on the Illusion of Gaia
port's (`Illusion of Gaia/src/game_rtl.c`). It services each raster IRQ on
its comparator line while the guest runs in slices, so every stage lands
where the hardware puts it: main thread parked, the right line latched.
Check it against the oracle: `ORACLE_TRACE_213D` gives the latched lines,
`ORACLE_TRACE_APU` the port traffic, `ORACLE_WRAM_AT` a WRAM snapshot, and
`oracle_insns.csv` from a 600-frame idle run is the code the title must
reach.

## Oracle data

`../.local` (outside this repo) holds the bsnes v115 oracle, the 15-minute
`tas_explore` output (landings, edges, RAM code, codemap) and the converter
scripts.

## Playtest logging and the gap sweep (2026-12-02, after Illusion of Gaia)

- `src/ffmq_playtest.c`: on when `diagnostics/on.txt` sits beside the exe, or
  `FFMQ_DIAG_DIR=<dir>`. **B** = bug mark: `mark-<id>.sav` (save state),
  `mark-<id>.bmp` (screen) and a MARK line with map `$0E88`, x `$0E89`, y
  `$0E8A`, facing `$0E8B` in `session-<t>.txt` (which also logs every map
  change). `gaps-<t>.txt` lists every opcode the interpreter ran (pc, m, x,
  count, first frame, map, entry kind, predecessor pc), via
  `g_interp_bridge_pc_hook`. Rewritten every 30 s and at exit.
  `FFMQ_DIAG_MARK_AT=N` fakes a mark at frame N for headless tests.
- `tools/playtest_gaps.py LOG|DIR ...`: classifies each opcode against
  `src/gen/program_manifest.json` as uncovered (real gap), tier-down (compiled
  node ran interpreted) or expected (lle_only node), groups uncovered code into
  regions with how each is reached, writes REPORT.md and a tas_explore-style
  gaps.json for `.local/tools/gaps_to_symbols.py`.
- `.local/tools/gap_sweep.py`: Gaia's sweep for FFMQ. Each oracle snapshot:
  bridge in, TAS input for `--tas` s, then a fixed explore pattern for
  `--explore` s, headless, logger on; then the analyzer over all points.
- Playtest: `FFMQ\play\FFMQ Playtest.cmd` (desktop shortcut "FFMQ Playtest")
  runs the game with logging and writes `diagnostics\report\REPORT.md` on exit.
- First finding: most uncovered code is entered by the `$00:97D9` RTI of the
  inline-table dispatcher (`$97BE`, kept LLE): its targets in bank 02 (battle)
  are never compiled because tas_explore saw them only as goto landings.

## 2026-12-03: title-screen crash from the exit-width directives (fixed)

Carl's first playtest of ae7a695: Start on the title froze the game (music
kept going) and looked like a dead controller. His B marks + the gap log
showed `$8BCF` (Start) -> `$92F0` -> `$92FC` -> `JSL $C7D8` -> BRK at
`$00:930D` (the JSL's return-1). The pad was fine. Every earlier test
started from bridge snapshots past the title, so boot was never exercised.

- Cause: several observed exit directives (bisected first to
  `exit_mx_variant 009BC4 0 0 0 0`) let `$0C:8000` (frame wait) compile at
  M1X1, and the IRQ-to-main-thread handover ($92FC -> $C7D8 -> $0C:8000)
  breaks when it is native. Fix: `$0C:8000` emit=false in symbols.toml.
- Declaring `$0C:8000`'s exit widths (it is PHP..PLP, provably preserving)
  lets its callers compile and crashes inside the raster IRQ at `$00:B8D0`;
  left out. So code around the frame wait must stay interpreted for now --
  a framework-level issue worth handing to the snesrecomp session.
- Interim result: 1314 AOT / 131 LLE (superseded, see below).
- New gate before any build goes to Carl: `.local/tools/boot_test.sh`
  (power-on, Start, name entry, onto the Hill of Destiny; PASS = no BRK and
  the hero moved off the title position) plus a Continue-from-save check.

**Final decision (same night):** with the frame wait pinned the build booted
and loaded saves, but the full 31-point sweep crashed at 27 points (raster IRQ
$B846/$B862/$B8D0 and $0C:D0C1). Observed exit widths are not safe as compile
facts here: they move code next to the IRQ chain into native code. All 176
directives were removed (kept in `.local/exit_directives.kept.txt` for
reference); the 67 seeded entries stay. Result: 1179 AOT / 244 LLE, boot test
PASS, Continue PASS, sweep 31/31 clean, uncovered opcodes 2108 -> 1029.
Next step for coverage is the framework side (why native code near the
IRQ-to-main handover breaks), not more observed directives.

## 2026-12-03 evening: turbo speed and hold-to-run

**Turbo was slow** because `_interp_run_core` called `getenv("SNESRECOMP_WLOG_STATE")` on every interpreter entry. That one call took about 42% of all frame time (ucrtbase), and it made battles choppy at normal speed too.
- Found with the env-gated sampler `FFMQ_PROF=<file>` in `src/ffmq_playtest.c`, reported by `tools/prof_report.py EXE FILE` (needs `LLVM_NM`).
- Caching it: uncapped fps went from 120 to 211 on f100000. The worst frame across four sweep points is now about 8 ms.
- Upstream on the fork as 27f33ad2 (plus three other hot-path getenv caches); the port is pinned there now.

**Hold-to-run** lives in `src/ffmq_run.c`. Y by default at the time (R2 since 2026-12-07, see the end of this file); `run_button.txt` beside the exe can name B/Y/X/A/L/R/SELECT or OFF.
- How walking works: `$1928` is the walk speed and `$1926` is the step counter. The counter is set to $0F at each step and has the speed subtracted every frame (`$01:93AD`). The per-frame delta is `$1928 * dir` via the PPU multiplier (`$01:8C83`).
- Running sets speed 2 only when the counter is odd or idle, which keeps the hero on the grid.
- It only applies while speed is 1 and a direction is held, so scripted movement is left alone.
- Verified: 4 tiles take 32 frames instead of 56, and the hero stays aligned.

**Gate on this build:** boot PASS, Continue PASS, sweep 31/31, and sweep with `--run` (Y held on every walk) 31/31.

Research aid: `FFMQ_RAMDUMP="first last path"` dumps WRAM $0000-$1FFF for each frame.

## 2026-12-03 night: first routine lifted to C (hle_func pilot)

`$01:8C83` (the per-frame walk delta) is now readable C: `HleWalkDelta` in `src/ffmq_field.c`, declared at the bottom of `recomp/bank01.cfg`, outside the generated block. Regen rewrites that block from `recomp/symbols.toml`, so hand-written `func`/`hle_func` lines must go below it.
- The helper replays the original's bus accesses, open bus, PPU multiplier writes, stack byte and clock charges instruction by instruction, so it is exact, not approximate.
- It needed snesrecomp d74d7d75. FFMQ's walk loop `$01:946B` yields at the frame wait and resumes in the interpreter, which reaches `$8C83` by `JMP` at `$01:94C4`. Before that commit the interpreter only intercepted calls, so the ROM bytes always ran. Regen now also emits `src/gen/hle_funcs_v2.c` listing every hle_func PC for the interpreter.
- Also since d74d7d75, the per-frame oracle (`SNESRECOMP_ORACLE_FRAMES=1`) runs the ROM bytes for hle_func PCs in its interpreted pass, so it compares helper against ROM.

**How to verify a lifted routine:**
1. A/B the WRAM dumps against the plain build. Copy `.local/conttest/saves` over the test folder before every run: Continue runs write `save.srm`, and a stale save makes identical builds differ from about frame 607.
2. Run the frame oracle.
3. Run a negative control: a deliberately broken helper must show up in both checks.

**Results:**
| Check | Correct helper | Broken (delta ×2) |
|---|---|---|
| Calls reached (3,300-frame Continue + walk/run script) | 17+ | 17+ |
| WRAM vs plain build | identical, all 3,300 frames | diverges at frame ~1518 |
| Frame oracle | 0 differing | 26 frame_diff |

`tools/dis65.py ROM BB:AAAA [count m x]` is a linear 65816 disassembler built on snesrecomp's decoder, for lifting.

**Gate on this build (d74d7d75):** boot PASS, Continue PASS, sweep 31/31, and sweep with `--run` 31/31.

## 2026-12-05: repin to snesrecomp 8f911c2b, game flags lifted but parked

**Repin.** The port is now on snesrecomp 8f911c2b. That commit makes compiled code inside interrupt handlers yield at the scheduler deadline, and makes nested interpreted runs under compiled callers check the deadline and the IRQ line. As snesrecomp asked, `tas_0092FC` and `tas_00C7D8` are now `emit = true` in `recomp/symbols.toml`. The 176 kept directives are not restored yet.

**Game flags.** These are lifted to C in `src/ffmq_flags.c`:
- `SetGameFlag` ($00:9760)
- `ClearGameFlag` ($00:976B)
- `TestGameFlag` ($00:9776)

The flag array is at $0EA8: flag n is byte $0EA8 + n/8, mask 0x80 >> (n % 8). Shared helpers (`FfmqClock`, push/pull) live in `src/ffmq_hle.h`, which `ffmq_field.c` uses too.

On the d74d7d75 engine the helpers were exact: identical WRAM and 0 oracle frames at the walk script, the boot script and 7 sweep points, and broken controls were caught. **On 8f911c2b their `hle_func` lines are parked** (commented out at the bottom of `recomp/bank00.cfg`) for this reason:
- Generated code checks the LLE deadline (an IRQ or the frame end) before every instruction. A helper runs straight through, so an IRQ that falls inside it is taken late. These routines run about 230,000 times in the TAS run, so that happens. Unguarded: drift at 5 of 7 points, and up to 161 differing oracle frames.
- A guard inside the helper does not work. The guard runs the ROM via `interp_tier_run_call_frame` when the deadline is near. The ROM run returns a scheduler yield, and an hle PC that the interpreter resumes onto after a yield accepts only a normal return. The oracle aborts with "hle_func $009776 reached by a jump: the helper returned 1073741824". Even outside the oracle, a build that always runs the ROM from the helper drifts from pure compiled code at 130k, 140k and 260k, exactly as the guarded build does. So the nested ROM run is itself not timing-identical to the compiled routine.
- The fix belongs in the engine. Before calling a helper, it should check whether the deadline falls within the helper's declared worst-case cost (for example a `max_master` field on `hle_func`), and if so run the ROM in its own context. Once it does that, un-comment the three lines.

`HleWalkDelta` stays enabled with no guard. On 8f911c2b, WRAM matches a build with no hle_func at all at the walk script, the boot script and all 7 points, and the oracle shows 0 differing and 0 timing frames at all 8 runs.

**Verify against pure compiled, not the previous build.** Build once with every `hle_func` line removed (that build has 0 oracle frames) and A/B against it. Comparing two hle builds hid the flag drift for a while.

**Gate on this build (8f911c2b, WalkDelta only):** boot PASS, Continue PASS (map 16, no BRK), sweep 31/31, and sweep with `--run` 31/31.

## 2026-12-05 later: game flags live (snesrecomp 7b888281, `max_master`)

snesrecomp 7b888281 adds `hle_func <pc> <name> max_master:N`. Before calling the helper, the generated stub checks whether a stop falls within the next N master clocks: the master deadline, a raster IRQ that will latch with I clear, or an IRQ line that is already asserted. If one does, the stub runs the ROM bytes instead. The same commit passes yields through at interpreted hle_func arrivals, so the "reached by a jump" abort above is gone. It also fixes the first-instruction stop in nested interpreter runs.

The three flag lines in `recomp/bank00.cfg` are on, with `max_master:2048`. Each routine costs about 135 CPU cycles at most, at up to 12 master clocks each. `ffmq_flags.c` does no deadline check of its own. Its `RunRom` only handles entry modes the game never uses (X=1, emulation mode, decimal mode).

**Verified against a build with no hle_func on 7b888281:**
- WRAM is identical at the walk script, the boot script and all 7 sweep points.
- Oracle: 0 differing and 0 timing frames at all 7 points and on the walk script. Before the fix, 130k, 140k and 260k gave 4, 161 and 130 differing.
- The no-hle build on 7b888281 is identical to the no-hle build on 8f911c2b, so the engine change does not touch plain code.

**Rule for future lifts:** any helper that runs often needs `max_master` set to its slowest whole path, RTS/RTL included. A larger N only costs speed. `WalkDelta` has none and still matches at every run, because it is called once per walking frame. Add one if it ever drifts.

**Gate on this build (7b888281, flags + WalkDelta):** boot PASS, Continue PASS (map 16, no BRK), sweep 31/31, sweep `--run` 31/31.

## 2026-12-05 evening: correction, helpers now really run (snesrecomp 05c67679), RNG lifted

**Correction to the section above.** On 7b888281 the flag helpers never ran. A call counter showed 0 calls in a 3,300-frame walk. The beam frame driver ends every LLE slice at the line's DRAM refresh point, which leaves at most 1,364 master clocks and usually under 256. `max_master:2048` therefore always sent the call to the ROM bytes. That build was exact, but only because the ROM ran. I had not repeated a broken-helper control on that config.

**snesrecomp 05c67679** makes the driver also publish the first stop that is a real event (`interp_bridge_set_event_deadline`; for those slices, the field end). `max_master` now checks against that. An IRQ latch or an asserted IRQ line still runs the ROM bytes. Two new rules from docs/HLE_FUNC.md "Deadlines":
- N must also cover 40 clocks per refresh point the helper can cross.
- A routine that writes $4200 cannot use `max_master`.

**Random number generator lifted:** `$00:9783` is now `Random`, in `src/ffmq_random.c`, with `max_master:2048`. It has 49 callers, mostly battle code in bank $02.
- Callers put a range in $00A8.
- seed = seed*5 + $3711 + [$0E96]. The seed is in SRAM at $70:1FFE. There is no CLC, so the carries chain.
- $00A9 = (seed >> 8) % range, computed on the hardware divider through $00:9726. A range of 0 gives seed >> 8.
- It writes only $4204/$4205/$4206. The plain build interpreted it from $97A5 on (those stores are MMIO), so the C version also takes it off the interpreter.

**Verified on 05c67679, with counters and a control this time:**
- Helper calls: flags 514 and RNG 7 in the walk script; flags 276–11,562 and RNG 12–652 at each of the 7 sweep points.
- WRAM is identical to a no-hle build at the walk script, the boot script and all 7 points.
- Broken control: every helper charging 6 extra master clocks differs from no-hle on all 9 runs.
- Oracle: 0 differing and 0 timing frames at all 7 points and on the walk script.

**Test tools hardened** (both live in `.local/tools/` or the scratchpad, outside this repo):
- `gap_sweep.py` now gives each worker its own copy of the exe folder. Before, one point per sweep could quit on "cannot write mod state" and still count as clean.
- It copies the manifest when it starts, so a regen during the sweep cannot relabel the logs.
- It flags crashes, mods refusals and short runs, and exits 1 on any issue. It takes `--exe`, `--manifest` and `--out`.
- Re-checked with it, 925ff4c was 31/31 complete runs on both sweeps.

**Gate on this build (05c67679, flags + RNG + WalkDelta):** boot PASS, Continue PASS (4,000 frames, map 16, no BRK), sweep 31/31 and sweep `--run` 31/31, every point a complete run.

## 2026-12-05 night: battle combatant selector lifted

**`$02:8F22` / `$02:8F2F` are now `SelectCombatantA` / `SelectCombatantB`**, in `src/ffmq_battle.c`, with `max_master:1024` (about 80 CPU cycles, under 600 master clocks). They have 128 JSR call sites in bank $02.
- They load a slot from $048B (A) or $048D (B) and point D at that combatant's $80-byte record. The record comes from the word table at $02:8F4A: slots 0–4 give $1000, $1080, $1100, $1180 and $1200.
- The index is (slot * 2) & $FF, because TAX runs with an 8-bit X. The slot and the table are read through DB.
- X, Y and P come back unchanged. A is pushed and pulled while 8-bit, so B is left holding the high byte of the new D, as on hardware.
- It is exact for any slot, including the abs,X page-cross cycle at slot ≥ $5B, which no real caller uses.

**Verified on 05c67679:**
- The helper runs at 22 of the 31 sweep points, the ones in battle: 35–292 calls each, about 4,000 in all.
- WRAM is identical to the no-hle build at 5 of 8 battle points.
- At the other 3, the differences match those between two runs of the same baseline exe. The `FFMQ_RAMDUMP` capture point drifted run to run with 10–16 parallel runs (see below); run one at a time, all 3 match exactly.
- Oracle: 0 differing and 0 timing frames at 5 battle points.
- Broken control (wrong record, D ^ $80): differs from the no-hle build at all 8 points. Under the oracle it shows 17 and 24 differing frames.

**Test-method finding: WRAM dumps are only comparable with low parallelism.** Two runs of the same exe (no hle_func) from the same snapshot and saves differed by 151, 2.27M and 671 bytes, first at frame 122–126. That was with 10–16 game processes running at once. The oracle shows 0 differing frames on both runs, so the emulated frames look exact and only the dump's capture moment moves. Confirmed: run one at a time, two runs of the same exe at 250000 are identical (0 bytes), and the shipped build matches the no-hle build exactly (0 bytes) at 210000, 250000 and 280000. Use the oracle as the deciding check, and run dump A/Bs at 4 jobs or fewer (1 for a final check).

**Gate on this build (05c67679, flags + RNG + WalkDelta + combatant selector):** boot PASS, Continue PASS (4,000 frames, map 16, no BRK), sweep 31/31 and sweep `--run` 31/31, every point a complete run.

## 2026-12-05 evening: the "unplayable" playtest was the run button

**Symptom (Carl's first playtest, Bone Dungeon and back):** walls you pass through, chests that open a tile off, paths that don't match the picture, edge tiles that change, all different again after every room change.

**Cause: `src/ffmq_run.c` (hold Y to run) switched to speed 2 on odd step counters.** Traced frame by frame:
- The frame a step starts, the game sets `$1926 = $0F`, writes `$1928 = 1` and moves 1 pixel.
- Every later frame subtracts `$1928` and moves that many pixels while the result stays ≥ 0.
- So a counter of c means exactly c pixels are left. Switching to 2 at c = 15 gives 13, 11, ... 1: 14 pixels, not 15.
- Each running step therefore moved 15 pixels while the tile position (`$0E89/$0E8A`, what collision uses) still counted 16. The camera and the hero's sprite slid a pixel off the map per running step, and map streaming followed the camera.
- A room change rebuilds the camera from the tile position, which is why it "changed every time".
- Carl moved with Y held 44% of the time.

**Fix:** speed 2 only at even counters `$0E`..`$02`, and back to 1 at counter 0, so the step ends on `$FF` as walking leaves it (0 − 2 left `$FE`). A run step is now 9 frames: 1 + 1 at speed 1, then 7 at speed 2, exactly 16 pixels.

**How it was found, and what was ruled out against bsnes v115 (the real reference, not the in-emulator oracle):**
- Carl's marked screens match bsnes at the same map positions (`.local/bone/carl_vs_bsnes.png`). The maps were right; the camera was off.
- Power-on + Continue from his SRAM with session 1's inputs: same screens as bsnes through title, file select and world map. From the first battle (~frame 1200) VRAM and CGRAM differ and stay different, although the world-map screen afterwards matches. Not chased yet; candidates are the one-frame lag difference below and power-on WRAM (bsnes fills a pattern, the port zeroes it). The screenshot comparison in that run was one frame off (oracle labelling, below). `bsnes115-oracle` now takes `ORACLE_SRAM=path`, and `ORACLE_POSLOG=path` logs map/x/y every frame.
- His save state and in-game save are consistent, so no stale state was involved.
- **6,000 frames of Carl's own button presses** (wall bumps, menus, talking) from TAS 30000 in Bone Dungeon, run button off: WRAM, VRAM, CGRAM and OAM byte-identical to bsnes at all 60 checkpoints (`.local/fuzz30`). With the run button on, it is a tile off by +1300 frames.
- Walk vs run over the same 10-leg route from his mark: before the fix, `$1902` and the sprite table were 2–3 px off after leg 1, and VRAM differed from leg 6. After the fix, VRAM and OAM are identical on every leg; WRAM differs only in scratch bytes `$0001` and `$0009`.
- The `--run` sweep had only checked for crashes. A walk-vs-run state comparison is the test for any future movement change.

**Smaller differences found on the way (not fixed, not what Carl saw):**
- ~~The port draws BG layers 1 px left of bsnes~~ — not real. The oracle's `--shots N` and `frameN.ppm` used the 0-based loop index, so its "frame N" was the picture after N+1 frames (its `fN.ffqs` snapshots count frames run). Fixed in `oracle.cpp`; the port's picture after N frames now matches bsnes pixel for pixel, scrolling included (`.local/fuzz30`, frames 31225–31226: 0 pixels differ).
- A one-frame lag difference about 100–150 frames after TAS 20000 (`$0AED`, `$0E97`, `$19A6` one ahead). It desyncs frame-fed TAS input at 20300 and is the 247-byte VRAM difference in the fidelity report.
- bsnes fills WRAM at power-on with a pattern (`91 91 91 91 e9 e9 e9 e9`, `6e…16…`); the port zeroes it. Only uninitialised regions differ.

**Recorder now survives state loads, rewinds and resets.** At the first normal frame after a jump it saves `resume-<t>-<frame>.sav` and starts `inputs-<t>-from-<frame>.txt`, counted from that load. Replay: script `loadstate N` (the .sav copied to `saves/saveN.sav`), with the segment file as `--input-script`. After `loadstate`, `wait K` lands on frame `resume + K + 2` (measured: resume 1001, wait 1499, dump at 2502). Checked: replaying a recorded mid-session load from its resume file is byte-identical in WRAM, VRAM, CGRAM and OAM.

## 2026-12-05 night: first-battle difference explained; playtests now replay on bsnes

**The session-1 difference is a replay desync, not a game bug.** Port vs bsnes, power-on + Continue from Carl's SRAM with his session-1 buttons:
- **Power-on WRAM is ruled out.** `ORACLE_WRAM_FILL=00` (bsnes starts zeroed like the port) still diverges the same way.
- **Sound traffic is ruled out.** No APU port traffic in the frames around the first difference.
- **The first difference is frame 462:** one byte, `$0208`, a counter that steps once a frame with an occasional +2. Both machines have the same sequence (08 09/0A 0A 0B 0C/0D 0D), but the +2 lands one frame apart. That is a counter updated right at the frame boundary, nudged across it by sub-frame CPU timing: the same thing as the TAS-20000 lag difference above.
- **Frame 491:** a scene change happens one frame earlier on the port. From then on frame-fed buttons land on different game state, and the session drifts (2,223 WRAM bytes by frame 2000).
- **Fed by game reads instead of frames, it doesn't drift.** bsnes writes the pad value of every read the game makes (`ORACLE_POLLS`), and the port takes those (`FFMQ_POLLS`). That way VRAM and CGRAM are identical from frame 2000 to 4500, with WRAM within 12–49 bytes (timers).
- The sub-frame timing difference itself is still open. Finding it means a per-instruction cycle trace on both sides; it doesn't change what a player sees.

**New playtest logging** (`src/ffmq_playtest.c`; header comment has the details):
- **Marks are numbered** from 1 per session. The banner reads `MARK 3`, the window title says `MARK 3`, and the session log line ends in `#3`.
- **Session header:** start time, build version, exe size, write time and MD5, the run button, the start SRAM, and every `config.ini` and `run_button.txt` setting.
- **`start-<t>.srm`:** `saves/save.srm` as it was at launch. Restore it before any replay: FFMQ keeps its random seed in SRAM (`$70:1FFE`), and a run writes its final SRAM back on exit. That cost one false alarm while testing this.
- **`polls-<t>.txt`:** "frame pad" for every pad read, hooked on `$00:8BC2`/`$8BC7`/`$8BDF`, the only `LDA $4218` in the ROM.
- **`hashes-<t>.txt`:** FNV-1a of all 128 KiB of WRAM, once a second, so a replay shows the first second it went elsewhere.
- **`check-<t>-<frame>.sav`:** a checkpoint every 10 minutes (`FFMQ_DIAG_CHECK_EVERY` overrides this for tests).

**Oracle** (`.local/bsnes115-oracle`):
- `ORACLE_POLLS_IN=path` feeds input by game reads. Each frame offers the next unread value; a frame the game read consumes it.
- `ORACLE_RUN=2` applies the port's hold-Y-to-run to WRAM before each frame, using that frame's pad. The port's hook runs after `RtlRunFrame` latches the buttons, so it is this frame's pad, not the last.

**Port:** under `FFMQ_POLLS` the run hook takes the next recorded read (`FfmqBridgePollNext`), because the host's own pad is empty in a replay.

**Checks, from one headless recording of session 1 with marks and checkpoints:**

| Replay | Result |
|---|---|
| Port, the recorded `inputs` | identical hashes, 74/74 s |
| Port, the recorded `polls` | identical hashes and identical reads |
| bsnes, the recorded `polls` | VRAM identical from frame 1000; WRAM 10–30 timer bytes |
| Port vs bsnes, TAS to Level Forest with Y held from frame 5661 (`ORACLE_RUN=2`, port poll-fed) | same tile, speed and step counter at every sample; at 6500 VRAM identical, WRAM 41 |

The SRAM used for the TAS must be filled with 0xFF, as bsnes does. With zeros the TAS goes elsewhere on both machines, although the two still agree with each other.

**Verifying a power-on playtest against bsnes:**

```
ORACLE_POLLS_IN=polls-<t>.txt ORACLE_SRAM=start-<t>.srm ORACLE_WRAM_FILL=00 ORACLE_RUN=2 ORACLE_SNAP_EVERY=600 \
  bsnes115-oracle --bk2log <any log at least as long> --frames N ...
```

Then compare against port dumps or `hashes-<t>.txt` positions. Expect WRAM timer bytes to differ.

Reads after a `# JUMP` line (state load, rewind, reset) follow that load, not power-on, so a bsnes replay stops there. The port's `FFMQ_POLLS` loader stops at the first `#` line anyway.

Caveat: in live play the run hook sees the buttons of every frame, lag frames included, but the replay knows only the frames the game read. While walking the game reads every frame (checked 5800–5830).

## 2026-12-05 late: the sub-frame gap vs bsnes was IRQ timing, plus a dropped frame on long DMAs

Session 1 fed by frames now matches bsnes v115. Map and position agree at every check to frame 4550. WRAM is byte-identical at 75 of 81 checkpoints (every 50 frames); the other 6 differ in one scratch byte caught mid-update at the frame boundary. Before this, every checkpoint differed and `$0110` split at frame 477.

**Cause 1: IRQ timing.** The engine latched an H-IRQ at `H = HTIME*4` (V-only at H=0) and charged a flat 60 clocks for the interrupt. bsnes (`sfc/cpu/irq.cpp`, `wdc65816`) differs in four ways:
- its IRQ unit sees the counters 10 clocks late, compares against `(HTIME+1)*4`, and only polls every 4 clocks; the next poll turns the match into a transition, so the latch lands at `H = (HTIME+1)*4 + 14`, or H = 14 for V-only;
- it tests at the start of an instruction's last cycle, so the IRQ follows the first instruction whose last cycle starts at or after the transition;
- in WAI it tests at the start of each 6-clock idle cycle, then runs one more idle;
- the sequence is a dummy read at PC, an idle cycle, 4 pushes and 2 vector reads: the PC region's speed + 54 clocks (62 in SlowROM).

FFMQ's line-7 handler B898 WAIs for an H-IRQ, so the nested B8DA started 35 clocks early. In frame 475 a held B makes B8DA's pad read (8BC7) jump to 92F0, which does `CLI; JSL $C7D8` and runs the next fade step and frame wait from inside the IRQ. At the next frame's line-7 IRQ the wait loop was half a cycle (35 clocks) out of phase. B8DA doesn't save A, so the port exited the wait a frame early: `$0110` 0C vs 0D at frame 477.

**Fix 1** (snesrecomp fork, opt-in): `snes_set_irq_rule_bsnes(true)` in `snes.h`. The comparator column, the last-cycle recognition (`finish_irq_approach`), the WAI wake on the idle grid with DRAM refresh (`bsnes_wai_wake`), and the speed+54 sequence are all in the exact driver. Default off; the MesenCE rules are unchanged for other ports. FFMQ turns it on in `GameInitialize`; `FFMQ_IRQ_BSNES=0` turns it off. After the fix, every IRQ chain event in frames 474–477 lands within 2 clocks of bsnes (B8D3 WAI 888/888, nested IRQ 1024/1024, the fade step's C7E6 at v222 h324 in both).

**Cause 2: a dropped host frame.** The map-load VRAM clear at `$00:8050` is one 64 KiB general DMA (about 384 lines). It starts at v120 and crosses two V=225 boundaries while the CPU is halted, and the driver took the next boundary from the beam, so one `run_frame` covered 2.11 fields. From there port frame N was bsnes field N+1: frame-fed input landed a field late, and dumps showed `$0E97`, `$19A6` and `$010D` one step off. (This was taken for the "TAS 20000" lag difference noted above. It is not; see the fidelity results below.)

**Fix 2** (fork, opt-in): `snes_beam_frame_driver_set_frame_per_field(true)`. When the beam already passed the field after the last boundary, that frame runs empty: no CPU and no NMI; the pending NMI follows the DMA in the next frame, as on hardware. FFMQ turns it on; `FFMQ_FRAME_PER_FIELD=0` turns it off. New helper: `snes_next_field_end()`.

**What it isn't:** compiled-code cycle counting. With everything interpreted (`SNESRECOMP_EXECUTION_MODE=lle SNESRECOMP_LLE_BOUNCE=0`) the load timed the same, and the time between load milestones matched bsnes to within 40 clocks.

**Still different:** a line-7 or 216 IRQ that lands while the main thread runs compiled code is taken at a block boundary, not an instruction boundary. That costs ±20 clocks, which can push B82A's nested H-IRQ to the next line, as at frame 510. It hasn't changed game state in session 1.

**Tools:** the oracle's `ORACLE_TRACEX=lo-hi` traces every instruction (beam in dots; ×4 for clocks), and `ORACLE_WATCHX=addr:lo-hi` finds who writes a byte. Port: `FFMQ_DEBUG_PC=a,b,c` (comma list). Its h is the beam, which lags mc inside interrupt entry, so use `h + (mc - beam)`. Frame labels differ between the tools around vblank, so align event sequences rather than labels.

**Fidelity points after both fixes** (`fidelity_sweep.py --only 20000,30000,40000,70000,90000`; the script has no `--help`, so any call runs a sweep): 30000 is now byte-perfect, 40000 has 22 WRAM bytes, 70000 has 15 and 90000 has 1. 20000 is unchanged (VRAM 247, WRAM 2400).

**TAS 20000 is a different lag difference.** The per-frame update INC `$0E97` (`00896C`) stops in both after movie frame 20108. bsnes resumes at 20126 and the port at 20125, so the port's no-update stretch is one field shorter. A load or transition ends one field early. The next step is to bracket 20109–20126 with `ORACLE_TRACEX` against `FFMQ_DEBUG_PC` and find the event that crosses a field end in one and not the other, as was done for the DMA above.

**Gates and install:** exe md5 b3545fe36b3a52521bf4e884515cf640. Boot PASS, Continue clean, gap_sweep 0/31 plain and 0/31 `--run`. Installed in `play/`; the previous exe is `FinalFantasyMysticQuestSNESRecomp.exe.before-irqtiming`.

## 2026-12-05 late night: TAS scrapped, Gaia-style room sweep, aot_resume on

Carl's call: no more TAS/oracle-fidelity work. This port follows the Illusion
of Gaia method from now on (teleport, cheats, flags, sweep, owner playtests).

**Toolkit.** The snesrecomp submodule moved to `fork/main-sync` d70dc67d.
`src/game_rtl.c` no longer calls `snes_set_irq_rule_bsnes` /
`snes_beam_frame_driver_set_frame_per_field`: they were TAS-sync aids and
don't exist on main-sync. The interpreter-only build must now be configured
with `-DSNESRECOMP_ENGINE_PATH=lle` (the runtime override was retired).

**aot_resume.** `recomp/generate.toml` now sets `aot_resume = true`, which the
toolkit's frame-model docs require for compiled continuations. Without it,
every compiled caller above the interpreted frame wait ($0C:8000) finished
its body interpreted (`native_resumes: 0`). With it, each sweep run does about
1.07M native resumes and runs about 29% fewer interpreted instructions
(about 24M down to 17M). WRAM still matches the interpreter.

**Sweep tooling** (`.local/tools`, local only):
- `ffmq_sweep.py`: stages a room by editing a copy of the owner's save, then
  Continue + EXPLORE on native and on build-lle, compares WRAM and collects
  gap logs.
  - Room staging: block +0xAA..0xAD = $0E88 (world-map location), x, y,
    facing; **block +0xB3 = $0E91 = the room** (header from 07:AF3B).
    $0E88 alone gives the wrong room.
  - Entrance list: 05:F4A0/F72B/F79A (room, y, x|facing<<6) and 05:F89C
    (location, room, y, x|f<<6). That gives 101 rooms.
  - Every job copies the exe into its own folder: the exe chdir's to its own
    directory. Gamepads are disabled in each job's config.
- `ffmq_refshot.py`: the same inputs and the same staged save on
  bsnes115-oracle, compared frame by frame. The run button is set OFF for
  this comparison, because Y is the port's run and it outruns bsnes.
- `ffmq_frames.py`: frame-by-frame port vs bsnes for one action.
  `--pin 0e97:00` forcepokes the RNG frame counter on both sides. This
  needs the oracle's new `ORACLE_FORCEPOKE`.

**Carl's 2026-12-05 playtest list, checked against bsnes:**
- **Movement, collision, chests, stairs, camera.** Fixed by the run-button
  fix. The Bone Dungeon floors (rooms 12/13/14) are now pixel-identical to
  bsnes with identical inputs.
- **Enemies "not in the right place".** Enemy positions match bsnes. The port
  finishes loading a save about 2 frames sooner than bsnes ($010D/$19A6 lead
  by 2 from frame ~540). That shifts enemy idle-animation phase and the RNG
  stream (LCG at $00:9783, seed in SRAM $70:1FFE + frame counter $0E97), so
  random battle formations differ (Toad/Toad/Toad vs Toad/Toad/Mad Plant).
  Not a placement bug, and invisible in play.
- **Weapon swing.** Benjamin's battle attack is frame-identical to bsnes, and
  Kaeli's axe swing looks the same (it hits a different target because of
  the RNG). No difference reproduced. A field swing needs an object to act
  on and was not tested.

**Full sweep with aot_resume (101 rooms, run button on).** Every room
arrived, and native WRAM equals the interpreter at the end of every room.

**bsnes check (run button off).**
- 65 of 101 rooms are pixel-identical at both checkpoints.
- 28 differ by under 2k pixels: enemy idle-animation phase.
- 8 are battles where the RNG picked a different formation; the battle
  scenes themselves render identically.
- No layout, collision, placement or rendering difference anywhere.

The new build is installed in `play/` (backups `.exe.before-gaia-resume`,
`manifest.json.before-gaia-resume`).

**Still open:**
- Story-flag staging for boss rooms and cutscenes (Gaia's `flag-presets`
  step). The current points all use the owner's early save (Kaeli, level 3).
- Structural interpreter residue:
  - The field main loop $01:8271 is entered by a JMP from the Start IRQ
    handler, and the toolkit never jumps from an interpreted PC into
    compiled code.
  - RAM code at $00:0030 / $011F / $0918.
  - The $0C:8000 frame wait is pinned LLE.

## 2026-12-06: boss and talk sweeps, TableCall lifted, toolkit 4f36031e

**Toolkit.** The submodule points at `fork/main-sync` 4f36031e (bumped in cccc53a; the fork
tip). The new commits are interrupt-poll timing fixes (CLI/SEI/REP/SEP/PLP
poll delay, I-flag sampling, interrupt sequence pricing) plus
`tools/compile_list` and `tools/build_rom`. Codegen now emits
`interp_bridge_irq_poll_sampled` calls. **Native and interpreter builds must
come from the same toolkit commit:** a native build on 4f36031e against an
LLE build on d70dc67d shows 1-byte dead-stack differences (interrupt frames
land on different cycles). It looked like an HLE bug and wasn't.

**$00:97BE TableCall lifted** (`src/ffmq_dispatch.c`, `hle_func 97be` in
`recomp/bank00.cfg`). Battle code in banks $02/$0B calls through it:
`PEA table / JSL $0097BE`, which the ROM turns into `JSR (table,A)` in the
caller's bank with stack surgery and an RTI. The compiler cannot follow the
RTI, so all 24 callers stayed interpreted. Lifted, they compile:
- 1196 AOT / 232 LLE nodes, up from 1184 / 244.
- Nodes now AOT: 02DF3E, 02EEE7, 02F1B7, 02F31B, 02F5C3, 02F90C, 02FDAA,
  02FDBD, 0B8E91, 0B9046, 0B90F9, 0B91B6.
- `exit_mx_set 0097BE M1X1 M1X1,M1X0`: entry $02:AE30 returns M1X0. Any other
  width change is printed to stderr as
  `[ffmq] TableCall entry ... returned ...`.
- `FFMQ_TABLECALL_ROM=1` runs the ROM bytes instead, for A/B checks.
- The per-frame oracle on room 06 shows 0 differing frames out of 1915.

**Boss sweep** (`.local/sweep/boss`). Staging method:
- Stand in room 13, then forcepoke `$0513` = battle id and `$0A9C` = arena
  on the first frame. Battle init (02:8C1A) takes the formation from the id.
- The kill phase gives Benjamin HP/status cheats (`1014`, `1021`, `102f`)
  and sets enemy HP to 1 (HP 0 does not kill).
- Ids/arenas: Behemoth 14/02, Minotaur 17/14, Flamerus Rex 21/0C,
  Squidite 31/10, Snow Crab 34/03, Ice Golem 4F/13, Jinn 52/0D,
  Medusa 5E/04, Hydra 7D/06, Gidrah 91/07, Dullahan 96/04, Pazuzu 99/08,
  Skullrus C1/0E, Stone Golem C5/13, Wyvern C9/06, Zuh CD/08,
  Dark King CE/00.
- All 17 bosses load, are fought, are won, and return to the field, with
  native WRAM equal to the interpreter.

**Talk sweep** (`.local/sweep/talk`). Covers all 244 talk objects from the
room object lists (07:AF3B → 07:B013+ptr; 8 attribute bytes, then 7-byte
objects). For each one:
- the object's show flag is set in the save (flags at $0EA8, block +0xCA);
- Benjamin is placed below it facing up;
- A is pressed until the end.

**Gate run** (build-next and build-lle, both on 4f36031e):
- Rooms: 101 of 101 arrive, and native WRAM equals the interpreter at the
  end of every room.
- Bosses: 17 of 17 are won and return to the field, with WRAM equal.
- Talk: 244 of 244 have WRAM equal to the interpreter. Two points arrive
  somewhere else: `r60_m34_0f06_o02_v73` ends in room 61, and
  `r61_m34_102b_o00_v74` on the world map. The tile below those NPCs is an
  exit, so this is staging, not the port.
- No TableCall width warnings anywhere.
- bsnes check (rooms, run button off): 65 pixel-identical, 28 differ by
  under 2k px (idle-animation phase), and 8 battles have a different RNG
  formation. These are the same counts as c69e908.
- Power-on boot test passes.
- Gap report: the residue is unchanged in kind.
  - $02:F120 is still interpreted, because it cannot prove the exit of
    $02:F5C3 (entered M1X1). Most of the 12 newly compiled nodes are called
    from it, so they still run interpreted (tier-down).
  - Boss fights run about 1-2% fewer interpreted instructions than the
    c69e908 build (Hydra 36.3M to 35.6M, Pazuzu 38.0M to 37.6M).
  - The next win in battle code is proving 02F5C3's exit, or declaring it.

**Still open:**
- Step-triggered (tile) cutscenes are not staged yet; their trigger
  positions are not mapped.
- Field weapon swing on objects: untested.
- Structural interpreter residue: unchanged from the list above.

## 2026-12-06 later: $02:F120 compiles (`stack_args`), and why it barely helps

**Cause.** Battle code calls the table dispatcher as `PEA table / JSL $0097BE`,
and the dispatcher removes the PEA'd word itself. The analyzer's stack count
did not know that. In every routine that makes the call and then returns
(02F5C3 is `PHP / ... / PEA / JSL $97BE / PLP / RTS`), the RTS looked two
bytes deep, so it read as a return through a pushed address. The exit width
was never proven, and the callers stayed interpreted.

**Fix (toolkit).** snesrecomp branch `ffmq/callee-stack-bytes`, based on
4f36031e; analyzer only, runtime unchanged:
- `func ... stack_args:N` names the caller stack bytes a callee removes on
  return.
- The decoder tags direct JSR/JSL sites to that callee.
- The stack count subtracts N across the call.
- A unit test covers it (`callee_stack_args_balance_a_pushed_argument`).

FFMQ declares it once: `func TableCall 97be entry_mx:1,1 stack_args:2`.

**Result:**
- 1200 AOT / 229 LLE, up from 1196 / 232.
- 02F120, 02DA98 (267 opcodes), 02DCDD and a new 02E4EB variant now compile.

**Gate:** clean on all of it.
- 101/101 rooms and 17/17 bosses, WRAM equal.
- Talk: 244/244 WRAM equal; the same 2 points stage onto an exit as before.
- bsnes check: the same 65 identical rooms and the same 8 RNG battles.
- Boot test passes.

**Why it barely helps.** Boss fights run only about 0.15% fewer interpreted
instructions (Hydra 35.64M to 35.58M). 02F120 now shows as tier-down, meaning
compiled code that ran interpreted (8.4M executions in the boss sweep). Its
only caller is RAM code:
- WRAM $011F-$015B holds four copies of a stub chain, `JSL $00969F /
  JSL ... / JSL ... / JML $00xxxx`, copied from ROM $00:965F-$969E.
- The $014F copy calls $02F120. The others call $02D0FE, $02EEE7 and $02F0F5.
- $00:8B69 and $00:8B88 call into it.

Code run from RAM is interpreted, and the toolkit does not enter compiled
code from interpreted code, so everything these stubs call stays
interpreted. The toolkit's `ram_routine` directive compiles a WRAM routine
from captured bytes, but it only accepts banks $7E/$7F. FFMQ reaches the
stubs through the $00:01xx low-RAM mirror, so making it work there is the
next toolkit step.

The larger interpreted costs in battle are elsewhere:
- $00:9998, 270M executions in the boss sweep;
- $02:A633, 58M;
- $01:82F1, 74M;
- the $0C:8000 frame wait (tier-down, 179M).

## 2026-12-06 night: low-RAM `ram_routine`, and the $00:9D75 recursive cycle compiles

Nothing here is committed yet. The toolkit work is uncommitted on snesrecomp
branch `ffmq/low-ram-routines` (worktree `Projects/snesrecomp-ffmq`, based on
65135abd). The port's cfg changes are uncommitted here too.

**Low-RAM `ram_routine`.** `ram_routine` now accepts a WRAM routine keyed at
the low-RAM mirror ($00-$3F/$80-$BF:0000-$1FFF), not only $7E/$7F. The guard
reads the bytes through the mirror. bank00.cfg declares the three stub chains
at $00:011F (M1X0), $00:012F (M0X0) and $00:014F (M0X0). A probe fix came with
it: the analyzer no longer enqueues a callee that `target_is_code` rejects (a
RAM target is a root only through its own declaration). That is why the count
went from 1524 to 1522 AOT: two RAM entries at undeclared widths dropped out,
as the ram_routine design says they should.

**The recursive cycle.** The field/menu engine around $00:9D75 / $9BC4 /
$9998 / $BDB9 stayed interpreted because the analyzer could not prove any of
its exits. Three toolkit changes and some hand-owned cfg made it provable:
- **RTS through a pushed continuation is a goto.** `PEA <cont-1>` (or a PHA of
  a cfg `rtsstack` value set) followed by an RTS in the same function is a
  local jump to the popped value + 1, not a return. The decoder runs a
  value-set analysis over abstract stack slots (Balakrishnan & Reps, CC 2004).
  It routes each stack state only to the target its own top word names,
  re-decodes, and repeats until settled (at most 16 rounds; if it never
  settles it gives up and leaves the RTS a return). The C pops the word, adds
  1 and switches on the proven targets; any other value goes to the
  interpreter. Rust and Python decoders mirror each other. 14 such gotos
  compile: bank00 x10, bank02 x1, bank0b x3.
- **Saved-stack restores.** `TSC; STA slot ... LDA slot; TCS` now restores
  the saved height when the TSC has one height. If PLB/MVN/MVP sit in between,
  a DB dataflow must prove DB still equals its value at the save; otherwise
  the restore is refused.
- **`longjmp_slot <abs16>`** (new cfg directive). A TCS whose only feed is
  `LDA slot` jumps back to an enclosing frame's saved stack, so its returns
  belong to that frame. FFMQ declares `longjmp_slot 0105`.
- **Region pacing.** An RTS goto costs a plain RTS's 2-byte stack pull, so it
  stays compiled under `region_paced` (it used to go to LLE as an unmodeled
  dispatch).
- **Hand-owned cfg** (all commented in the files): the `rtsstack` sets at
  $BE6C/$BE68/$BE45/$BE41, ptrtail tables at $DC83/$DEC9/$AC13/$BE6D, ptrcall
  tables at $E016/$E72C and $8B82/$8B85/$8B9D, bank01 jump-table bounds that
  stop the analyzer reading data as code ($01:FCA2, $01:AA0A),
  `FieldMainLoop` ($01:8271, no return) in symbols.toml, and exit widths for
  $00:985D, $00:CA83, $00:0030 and $0B:0918/$091E (MVN copies in WRAM).

**Result:** 1122 roots, 1571 variants, 1522 AOT / 49 LLE.

**Tests:**
- Rust: 7 new decoder tests (PEA goto, unknown word stays a return,
  rtsstack, per-target routing, saved-stack restore with and without a DB
  change, longjmp slot).
- Python: `tests/v2/test_rts_continuation_goto.py` (10 tests, including
  region pacing and a two-PEA synthetic call), plus updated exit-mode tests.
- Full Python suite: 1217 passed. The 4 failures also fail on untouched HEAD
  (snapshot_guard layout/transaction, rom_identity emitters_agree,
  mod_operand); they are toolchain/linker issues.

**Gate (g4, build-next vs build-lle):**
- Rooms: 0 of 101 points with issues.
- Bosses: 0 of 17.
- Talk: 2 of 244, the same two exit-tile staging points as before.
- bsnes check: the same rooms as the previous gate, room for room: 74
  pixel-identical, 19 under 2k px (idle-animation phase), 8 battles with a
  different RNG formation.
- Power-on boot test passes (maps 00 15 00 15 15).

**Why bosses barely moved.** Interpreted instructions per boss fight fell
1.3% against the low-RAM build (Hydra 35.57M to 35.14M, Pazuzu 37.54M to
37.21M; native share of S-CPU cycles rose about a point, e.g. Hydra 34.7% to
35.6%). The cycle code is compiled now, but the gap report files most of it
as tier-down: compiled code that still ran interpreted. About 70% of all
interpreted executions in the boss sweep are four NMI wait loops:
- $00:96A0: `TRB $D8 / LDA #$20 / AND $D8 / BEQ`, 245M;
- $0C:8000: the same on bit $40, 179M;
- $01:8271 / $01:82D8: the field/battle loop's `LDA $19F7 / BNE` handshake,
  264M together.

These are not a compiler problem. The snesrecomp session found the same
pattern in its scratch copy of this port: while NMI is off and RDNMI is still
set, the exact beam driver runs one instruction per slice, so compiled code
yields after every instruction. Its fix is the late-NMI event stop (fork
3a150622, opt-in). With it plus `aot_resume` (already on here), it measured
native S-CPU share going from 33.8% to 68.3%, with WRAM identical every
frame. To try it: rebase `ffmq/low-ram-routines` onto fork main (71f2a4b9 or
later), then set `SNESRECOMP_LATE_NMI_EVENT=1` or call
`snes_beam_frame_driver_set_late_nmi_event(true)` in setup, and re-run the
full gate.

## 2026-12-06 late: the late-NMI event stop is on

The toolkit pin moves to `ffmq/low-ram-routines` b676a9ff, which merges fork
main (8f14bcf6, then 910ea374) over dcbc37a9. It's a merge rather than a rebase
because dcbc37a9 is already pushed and pinned. `GameInitialize` now calls
`snes_beam_frame_driver_set_late_nmi_event(true)`;
`SNESRECOMP_LATE_NMI_EVENT=0` turns it off.

Gate g5 (native with the event stop vs the plain interpreter): rooms 0/101,
bosses 0/17, talk 2/244 (the same `r60`/`r61` NPC tiles as before), and the
bsnes stills match g4 room for room. At the 17 boss points:

| run | interpreted instructions | native S-CPU share |
|---|---|---|
| g4 (dcbc37a9) | 586.64M | 37.4% |
| b676a9ff, event stop off | 586.64M | 37.4% |
| b676a9ff, event stop on | 377.48M | 59.4% |

So the merge itself changes nothing and the event stop is the whole gain.
After the default went in, the boss pass gave the same 377.48M with no
variable set. The sweep tool now gives its lle tier
`SNESRECOMP_LATE_NMI_EVENT=0` (override with `SWEEP_LLE_ENV`), so the reference
stays the plain interpreter. It also runs unpaced (`DisableFrameDelay = 1` in
each job's config): the boss pass dropped from 8 minutes to under 2, with
identical counts.

## 2026-12-06 night: LTO build, and gates in 15 minutes

The toolkit pin moves to `ffmq/low-ram-routines` 03a5ff66, which merges fork
main again. That brings in the opt-in `SNESRECOMP_LTO` switch (5b172969),
rollback snapshots sized to the game (a4233d63), `--unpaced` (4e6d0278) and
the no-UI build fix (4896b7f7). None of them touches the generator, and the
default build gives the same boss counts (377.48M).

The playtest build in `play\` is now the LTO build:

    cmake -S . -B build-lto -G Ninja -DCMAKE_BUILD_TYPE=Release ^
      -DCMAKE_C_COMPILER=<retcomm>/bin/clang.exe -DCMAKE_CXX_COMPILER=<retcomm>/bin/clang++.exe ^
      -DCMAKE_LINKER=<retcomm>/bin/ld.lld.exe -DCMAKE_RC_COMPILER=<retcomm>/bin/windres.exe ^
      -DCMAKE_PREFIX_PATH=<retcomm>/deps -DZLIB_ROOT=<retcomm>/deps ^
      -DSNESRECOMP_ENGINE_PATH=hle -DSNESRECOMP_LTO=ON

Gate g8 on it: boot and Continue pass, bosses 0/17 (377.48M), rooms 0/101,
talk 2/244 (the known `r60`/`r61`), and bsnes stills identical to g5. On a
serial boss-point A/B it used about 8% less CPU than the default build, with
identical WRAM.

The sweep tools now run unpaced (`DisableFrameDelay = 1`), with 12 jobs, and
cache the interpreter results in `.local/sweep/lle-cache`. The cache is keyed
on the lle exe's hash plus the save, script, config and frame count, and
`SWEEP_LLE_CACHE=0` turns it off. The whole gate took 15 minutes; the paced
gates took 1-2 hours.

Later the same night the pin moved to 52db331f, which adds fork main's
run-ahead fix (72a04619: beam-driver snapshots keep the last instruction and
the DMA clocks, so a rollback no longer moves the next NMI). Run-ahead is
still off by default. Rebuilt LTO gate: boot passes, bosses 0/17 (377.48M),
rooms 0/101, talk 2/244 (known). The lle cache now keeps one folder per
interpreter build and deletes the others.

## 2026-12-06 night: run-ahead

Run-ahead is on in `play\config.ini` (`RunAhead = 1`); the port default stays
0. Its speculative frames call `GameRunOneFrame` and are rewound afterwards,
but C state is not rewound, so:
- the bridge and the playtest recorder skip speculative frames
  (`RtlSpeculativeFrame()`); their poll hooks don't log or consume there;
- hold-to-run (`ffmq_run.c`) runs in them, so the picture shows the run, on a
  copy of `s_ours` taken at the first speculative frame;
- a B-mark screenshot comes from the picture actually shown.

Without this, one 30 s run wrote 1,914 `resume-*.sav` files, and a room ended
one WRAM byte off. With it, every real frame's low 8 KiB of WRAM matches
run-ahead 0 at run-ahead 1 and 2 (two rooms while running, two boss fights).
Gate at run-ahead 1 (`SWEEP_NATIVE_ENV=SNESRECOMP_RUNAHEAD=1`): rooms 0/101,
bosses 0/17 (also at 2), talk 2/244 (known). A session recorded with run-ahead
1 replays with it off, 31/31 hashes. Run-ahead off is unchanged (377.48M).

Cost: each rollback drops the bridge's suspended compiled frames, so with
run-ahead the native S-CPU share falls from 59% to about 1% (boss sweep:
974M interpreted instructions at 1, 1,397M at 2). It is still real time here
(about 6 ms a frame at 1, 2.6 ms off). Reported to the snesrecomp session.

Pin moved to 321e8638: fork main 615b0ee1 (`SNESRECOMP_LTO` defaults to AUTO,
on for optimized Clang + ld.lld builds, ThinLTO cache in
`<build>/thinlto-cache` capped at 1 GB), 5e156c1d (this branch's recompiler
work, now on fork main) and 41622157 (`--data-dir`; without it nothing
changes). No generator change. Existing build folders keep their cached
`SNESRECOMP_LTO`: build-next and build-lle stay OFF, build-lto stays ON.
Quick gate on build-lto: boot passes, bosses 0/17 at run-ahead 0 (377.48M)
and 1 (973.86M).

Pin moved to 9518a182: fork main 8bb413ec (run-ahead keeps the bridge's
compiled-resume records with its snapshot and restores them after the load,
and restores the execution-share counters) and 74359fd0 (the raster journal is
streamed into snapshots). Run-ahead no longer costs the compiled share: boss
sweep 377.48M interpreted / 59.4% native at run-ahead 0, 1 and 2 (it was
0.9% at 1). Full gate on build-lto, run-ahead off and on: rooms 0/101,
bosses 0/17, talk 2/244 (known), and every real frame's low WRAM matches
run-ahead 0 on two rooms and two boss fights.

Pin moved to 682ae9d1: fork main 58ebe395 (scripted headless runs under the
dummy/offscreen video driver skip the SDL clear, scale and present; frame
dumps and capture still get every frame; `SNESRECOMP_HEADLESS_PRESENT=1`
restores it). The native-only boss pass went from about 26.5 s to 20.3 s with
identical end WRAM; bosses 0/17 at run-ahead 0 and 1 (377.48M / 59.4%).

## 2026-12-07: idle-loop fast-forward is on

`GameInitialize` calls `interp_bridge_set_idle_ff(true)` (docs/IDLE_POLL.md).
The recompiler already emits the ROM's wait loops (`g_idle_loops`, 339
entries: $0C:8009, $00:96A9, $01:82E5, ...). With the switch on, the
interpreter charges their iterations up to the next event instead of running
them. `SNESRECOMP_IDLE_FF=0` turns it off. The lle reference runs keep it off
(`ffmq_sweep.py`'s default `SWEEP_LLE_ENV`), so every gate compares it
against plain interpretation.

The skip first stopped at the slice's master deadline. Under the exact beam
driver that is every line's DRAM refresh point, so each line still spun a
few iterations interpreted. Toolkit 234c860e (pinned here) lets the skip run
to the slice's event deadline instead, the same pair
`interp_bridge_hle_deadline_within` already reads. The refresh stalls are
charged step by step inside the skip anyway (bridge_test S30: sliced runs
equal spinning, and about 11 interpreted steps in all instead of about 10 per
slice).

Interpreted instructions and native share at run-ahead 0:

| | before | skip to slice end | skip to event | + walk HDMA |
|---|---|---|---|
| 17 bosses | 377.48M / 59.4% | 211.75M / 71.7% | 161.26M / 76.5% | 126.07M / 80.2% |
| 101 rooms | | 709.84M / 60.0% | 540.49M / 66.1% | 417.65M / 71.4% |
| 244 talk points | | 1313.81M / 71.5% | | 954.65M / 77.4% |

The field runs HDMA on every visible line, and a skip also stopped at each
HDMA point, so after the first toolkit change a room still made about 260K
one-line skips. Toolkit 6ac12fd3 walks the beam at each HDMA point inside the
skip (the stall lands at the boundary the interpreter puts it) and keeps 1024
clocks of extra room when a point falls just before the limit. The same room
now makes 2,377 skips.

Full gate on build-lto at all three steps: boot passes at run-ahead 0 and 1;
bosses 0/17 at 0, 1 and 2; rooms 0/101 at 0 and 1; talk 2/244 (known r60/r61)
at 0 and 1; ref 36/101 (the usual set). No model mismatches. The full gate
now runs in 12.5 minutes.

What the gap report left after the first step:
- **Uncovered** code is 3.0M executions, against 2.58G of tier-down. The top
  three uncovered regions are RAM code:
  - `$00:0030` and `$0B:0918/$091E` are `MVN` trampolines whose bank bytes
    the caller patches before each call. `ram_routine`'s byte guard can't
    match them, and the cost is the move itself.
  - `$00:013F` is the third entry of the `$012F` stub chain, entered by the
    IRQ vector's patched JML.
- **Tier-down** is led by wait loops ($0C:8000 871M, $00:96A0 462M, $01:8271
  276M, $01:82D8 209M) and $0D:8004 (222M, the APU handshake, which polls a
  port and is never skipped).

### Correction: the gap report counted compiled code

The tier-down numbers above are wrong. Region-paced compiled code calls the
bridge's pc hook at every instruction (`cpu_aot_insn_begin`), so the playtest
gap log counted compiled instructions as interpreted. Example: `$0C:8009`
(the compiled frame wait) logged 1.77M executions per rooms run, but a trace
with `FFMQ_DEBUG_PC` saw the interpreter run it only during boot.

The toolkit now sets `g_interp_bridge_pc_hook_aot` while it makes that call,
and `GapHook` in src/ffmq_playtest.c skips those calls. The gap total now
equals the exit lines' `interpreted_instructions`: 1.498G across the 362 gate
runs, the sum of 126M (bosses), 418M (rooms) and 955M (talk).

Corrected ranking (362 gate runs, idle skip and HDMA walk on):

| Class | Executions |
|---|---|
| tier-down (compiled code run interpreted) | 1,244M |
| expected (lle_only nodes, mainly `$00:8BA0`, the IRQ chain) | 242M |
| uncovered | 12M |

`$0D:8004` alone accounts for 617M, 41% of everything. It is the sound
driver's upload: `STA $2140 / CMP $2140 / BNE` handshakes with the SPC700
(`$0D:83C4`, `$0D:80CA`, `$0D:8289`). It runs interpreted because of a
toolkit policy, not a gap. In region-paced code any instruction that touches
MMIO (`$2000-$5FFF`) tiers down to the interpreter for the rest of that call
(`mmio_guard` in recompiler/v2/region_pacing.py, emitted as "MMIO remains
authoritative LLE"), so after the first `CPX $2140` at `$0D:8044` the whole
upload is interpreted. The idle skip can't help either: a port the SPC can
change at any time is not a stable read.

It costs nothing a player sees. The handshake waits on the SPC700, so it
takes the same game time compiled or not, and a native talk run does 1,753
frames in 3.6 s of host time (483 fps unpaced, about 8x real time). Making it
native would mean letting compiled code read the APU ports with the
interpreter's per-byte timing, then re-entering compiled code after a single
interpreted instruction. That is a toolkit timing change worth its own
session, not a gap to seed.

## 2026-12-07 day: hold-to-run checked and hardened, BRK flag, 13 roots seeded

**Does running speed up the rest of the game? No, measured.** The field step
loop (`$01:939F-93B7`) runs once per frame whether Benjamin walks or runs;
running only shortens his step from 16 frames to 9. WRAM `$0000-$1FFF` was
dumped every frame in three towns (rooms $06, $31, $52) standing still,
walking and holding Y over the same pattern. Every byte that ticks on its own
(NPCs, animation, timers) changes at the same rate walking or running; the
only bytes that change faster are Benjamin's position and sprite, the camera
and the map columns streamed in as he covers more ground. The step-end
routine `$01:8B82` only sets two bits in `$8E`.

**What could go wrong, and the fix (src/ffmq_run.c).** An interpreter trace of
`$01:93AD` over all 244 talk points (`FFMQ_DEBUG_STACK`, new in game_rtl.c:
prints the stack when an address runs, interpreter only) showed the player's
step loop is also used by event scripts:
- Script walks called from `$01:C064` (`$1929 = $40`), `$01:CDAD`
  (`$1929 = $90`) and the command returning to `$01:F551` (`$1929 = $04`):
  already excluded by the `$1929 == 0` test.
- `$01:CD0E` and `$01:CDFD`: NPC commands that push Benjamin a step with
  `$1929 = 0` (room $32).
- Other field code borrows `$1926` as a plain counter (`$01:D7AD`, `$DE64`,
  `$EDBB`).
Run is now armed per step: only when it sees a step begin (`$1926` `$0F` ->
`$0E` at speed 1 across one frame boundary) with `$1929` clear and the pad,
on that frame or the one before (the frame the game read it), held the way
Benjamin faces (`$0E8B`: 0 up, 1 right, 2 down, 3 left). The step stays armed
while the counter keeps falling by 1 or 2 a frame; inside an armed step any
held direction keeps running, so a turn or a one-frame release mid-step picks
the run back up at the next even counter exactly as before. (The first
version armed on the current frame's pad only and walked the rest of a step
after a release: the play-config Continue test then split from the old exe at frame
949/1010 and ended 12 steps elsewhere. Using the step-start frame's pad fixed
it.)
A/B against the previous exe: idle/walk/run in three towns and the Continue
test from play\saves with play\config.ini (run-ahead 1, Y held): every
frame's WRAM identical. Running is active (231-483 frames at speed 2 per
town).

**BRK flag in the sweep.** `ffmq_sweep.py` records the first `[brk]` line of
each tier's log and counts a point as an issue when either tier reaches BRK,
even if native and lle agree. `KNOWN_BRK` lists the two talk points whose BRK
is a staging artifact: `r06_m16_1011_o04_vb0` and `r06_m16_1013_o08_vb4`.
bsnes shows the same garbled dialogue from the same staged save and inputs
(o04 identical frames to the end; o08 then derails into `$01:2000` I/O space
and the port's open bus reaches BRK `$2C:9D04` while bsnes keeps drawing junk).

**13 roots seeded** (`gap_*` in recomp/symbols.toml): functions that compiled
code calls through pointers it cannot see, each starting right after a
compiled function's RTS: `$00:E664`, `$00:E98A`, `$00:EB83`, `$00:F051`,
`$02:F270`, `$02:FB50`, `$02:FE0F`, `$0B:8F33`, `$0C:81EF`, `$0C:8929`,
`$0C:8B0C`, `$0C:9075`, `$0C:90D7`. Entry widths come from gap logs of a
native rooms+bosses pass (`$00:F051` only runs in talk scenes; M0X0 from its
code and neighbours). Regenerate: 1135 roots, 1537 AOT / 49 LLE; 15 new
nodes (the 13 plus `$00:E9CE`, `$02:EACA`), no existing node changed. Not
compilable by design: `$00:0030` and `$0B:0918` (MVN trampolines the caller
patches) and `$00:013F` (the IRQ stub chain in RAM).

**Gate on this build** (build-lto md5 dc45eb72, installed in play\ with
backups `.exe.before-runarm` and `manifest.json.before-runarm`; play\manifest.json
is now this build's program_manifest.json): boot passes at run-ahead 0 and 1;
bosses 0/17 at 0/1/2 (125.85M interpreted, 80.3% native); rooms 0/101 at 0
and 1; talk 2/244 at 0 and 1 (the known r60/r61); bsnes stills: the same 36
rooms as gate13; the BRK flag fired on exactly the two known room-6 points.
Gap report (362 runs): uncovered 12.4M -> 7.2M, of which 5.9M is the RAM
trampolines and IRQ stub; what is left that could compile is `$00:EBD1-ECA4`
(1.3M; the `$00:EB83` root decodes only 7 instructions). Tier-down 1,244M ->
1,249M and the interpreted total is unchanged at 1.498G: most callers of the
new roots run interpreted themselves (the MMIO tier-down rule), so the seeds
matter only once that rule changes.

## 2026-12-07 evening: widescreen step 0, the field measured

Measurements for the widescreen plan (the snesrecomp session's
`FFMQ-WIDESCREEN-RECOMMENDATION.md`, step 0). Nothing in the port changed.
Headless walks with per-frame WRAM, VRAM and PPU dumps
(`--framedump`, `SNESRECOMP_FRAMEDUMP_PIXELS=1 SNESRECOMP_FRAMEDUMP_VIDEO=1`);
scripts in `.local/tools/ws/` (`scroll.py` stages and dumps, `resolve.py` is
the resolver, `acc2.py` checks it against VRAM).

**The ring does not hold the margins.** BG1/BG2 are 64x32 maps (`BGSC $41/$49`),
a 512 px ring, but the streamer (`$01:FA0E` columns, `$01:FAB1` rows) writes
only what the native view needs:
- a new column one metatile past the leading edge as each step starts, so
  8-24 px ahead of the view are valid; behind the camera about 240 px stay
  valid until the ring wraps over them;
- a new row is exactly 17 metatiles (the visible width), so after any
  vertical step the columns outside the native view are stale.
Rendering the ring wider would show stale or wrong-room columns at the
leading edge at once. The margins need a resolver.

**The decoded room is all in WRAM, and the game's own builder is simple**
(`$01:FC8E`):
- map: `$7F:8000`, one byte per metatile, row stride = room width `$1924`,
  height `$1925` (sizes seen 32..64 each way); coordinates wrap at the room
  size (`$01:FD50`). Layer 2 (`$1A4C` = 1) reads the same map at
  `$7F:8000 + $1A4A`, at map offset (`$1A56`, `$1A57`) metatiles.
- byte b: if `(b ^ flag) & $80` the metatile is 0, else `b & $7F`; flag is
  `($19B4 << 4) & $80` for BG1, 0 for BG2.
- tiles: `$7F:CEF4 + 4*id` = tile numbers TL, TR, BL, BR (8 bit).
- property: `$7F:D0F4 + id`; bits 0-3 = H-flip per corner; if bit 7 is set
  the palette is `(prop & $70) >> 2` for all four, else per tile from
  `$7F:F274 + tile` (`<< 2`).
- high byte = flip `$40` | palette | `$1A52` (BG1) or `$1A53` (BG2), the
  priority bit.
- ring placement: column = `($1900 & $1F0) >> 4`, row = `(($1902 & $F0) >> 4) + 1`.

**Camera.** `$1900`/`$1902` are the BG1 H/V scroll mirrors (BG2 the same in
these rooms; `$1904`/`$1906` are not BG2). There is no world-pixel camera
word; the camera follows Benjamin. Exact world pixel of screen (0,0), from
WRAM of the same frame:
`X = ($0E89 - 8)*16 + 8 - dx*c`, `Y = ($0E8A - 6)*16 + 8 - dy*c`
(c = `$1926` if 0..15 else 0; dx, dy = the step direction from `$0E8B`),
then snap to the scroll's phase: `X += (($1900 - X + 8) & 15) - 8`, same for Y
with `$1902`. A 1 px jitter at step boundaries vanishes in the snap.

**Result.** Resolver vs VRAM on every visible cell above the status window,
every frame: rooms $0E (64x64), $21 (32x32), $14 (BG1 flag set), $1E and $62
(two layers, BG2 at a map offset): 100% in steady state, walking both ways and
vertically, mid-step frames and ring wraps included. The only misses are room
fades (room id, `$1924`/`$1925` and `$1A4C` change mid-fade), battles (BG1
becomes `BGSC $42`, 32x64), and room `$00` (the world map, a different path:
not covered yet).

**Screen bands.** The IRQ chain forces blank on lines 0-7 (`$00:B86C`) and
from line 216 (`VTIME $D8`), so the field shows lines 8-215. The status
window is BG3 (HDMA ch4 indirect from `$7E:3000`, BG3VOFS per line), and
under it the window system (`$00:AA84`/`$AAA9`) fills BG1 with black tile
`$2CFE`, rewritten as the camera moves. BG1 matches the resolver on lines
8-183, partly on 184-199, never on 200-215. So: validate on lines 8-183, and
treat 184-215 as the HUD band (clamp BG1/BG2 there, or extend the black).

**Still open for step 0:** the world map (room `$00`), and the field
object-to-OAM cull site.

## 2026-12-07 night: widescreen in the field (not committed yet)

`src/ffmq_widescreen.c`, hooked from `src/main.c` (`native_widescreen`,
`widescreen_mod`, `prepare_frame`, `after_config`) and `GameDrawPpuFrame`.
Off by default (`config.ini` `Widescreen`); aspect in `widescreen.txt` beside
the exe (fit / 16:9 / 21:9 / 32:9). Test overrides `FFMQ_WS=1`,
`FFMQ_WS_ASPECT=16:9`, `FFMQ_WS_LOG=1|2`. Headless walks:
`.local/tools/ws/wstest.py <out> <exe> 0x0e,0x21,0x14,0x1e,0x62 16:9`.

**Model.** The engine's `WsShadow` world provider fills the margins from the
step-0 resolver (above), and `PpuSetExtraSideSpace(left, right)` sizes them to
the room: margins stop at the room edge (black bars beyond), the zelda3/Gaia
room-bounds model. The policy is decided at line 8 of the frame being drawn
(`snes_beam_frame_driver_draw_ppu_frame_observed`): the beam driver renders
from the last completed field's snapshot, so the policy must read that, not
the live PPU.

**Proof gate.** Widened only when 16 resolver samples match VRAM (at most one
miss, and not a uniform screen) two frames running, on mode 1, BGSC `$41`/`$49`,
room 32..64 each way. WRAM can run a metatile ahead of the drawn frame, so the
camera candidates (0,0), (+-16,0), (0,+-16) are tried. BG2 is widened only when
`$1A4C` = 1 and its own proof passes. Battles (BGSC `$42`), mosaics, fades and
forced blank fail the gate and stay 4:3 (pillarboxed). Lines 184-223 (the
status window band) clamp BG1/BG2 to the native view. The world map (64x48,
two layers) passes the same gate and widens; its window reveal widens with it.

**Field objects.** `$01:A08A` draws the 22 field objects through `$01:A0D6`
(object n at DP `$1A62 + $1A*n`; OAM slot from the `$01:A639` table: `$80`,
`$90`, `$A0`, `$B0`, then `$E0`..`$1F0`, high-table byte `$0E00 + offset/16`).
Tiles outside [-8, 256) are parked at X `$80` / Y `$E0`. A `mod_hook` at
`$01:A0D4` (the PLD after the loop; hand-owned in `recomp/bank01.cfg`, pinned
with `expect_bytes`) writes the parked tiles that fall inside the current
margins. It must run there: patching after the frame is too late, the game
rebuilds the buffer before its NMI copies it. Armed only while widescreen is
on. Note: `bank01.cfg` lines inside the `symbols.toml` block are rewritten by
regen; hand-owned directives go below it.

Margin tiles that would reach line 184 stay parked: natively the status
window hides them, and the margins have no window.

**OAM decode.** OAM X is nine bits, so once the margins are wide a parked
sprite (X `$180`, or anything pushed off one side) reads as a margin position:
21:9 and 32:9 showed such ghosts. While widened, the policy publishes strict
left/right OAM hints (`PpuWsSetOamLeftHints`/`RightHints`) built at line 8 from
the OAM being drawn: a field-object slot holding anything but the parked
`$80`/`$E0` is hinted, every other slot decodes like hardware. The motion
grace heuristic is off while widened (the hints are exact).

**Backdrops.** Maps `$1F`, `$26`, `$28`, `$2F` (towers, mountains) use BG2 at
BGSC `$4B` (64x64, also on the subscreen) as a resident backdrop (the sky
behind Mount Gale's cliffs). The gate accepts `$49` or `$4B`; a `$4B` BG2 that
is not the room's second map layer renders unclamped from VRAM.

**Checks.** 16:9, 21:9 and 32:9 walks on rooms $0E, $21, $14, $1E, $62, $26,
$34, $49, $50: seamless margins, chests, monsters and NPCs in the margins (the
room-$62 alcove guards), sky backdrops through the margins, no ghosts.
Widescreen-on room sweep (101 points, native vs lle): 100 widen (r05 is
force-blanked throughout), no BRKs, every run arrives, and the only WRAM
differences are in the OAM buffer `$0C00-$0E1F` (18 points). 4:3 gate with the
hook in the build (gate16): identical to gate14 (boot RA0/RA1 pass, bosses
0/17 at RA0/1/2, rooms 0/101 at RA0/RA1, ref 36/101, talk 2/244 the known
two, the two known BRKs, 5 gap entries).

Run-ahead: its hidden frames draw no pixels. They must leave the proof
streak alone, or the field never widens with `RunAhead = 1` (the first
play/ install showed it; the sweeps run at run-ahead 0). Checked at
run-ahead 1: Continue from play/ widens Foresta, room $62 keeps its margin
guards.

**Full X (2026-12-07 night, later).** Nine-bit OAM X cannot tell a
left-margin tile (raw 512 + x) from a right-margin one (raw x) once the
margins total more than 248 px (21:9 is 192, 32:9 is 426). The first build
capped object reach at 120 px a side and still drew far-left tiles on the
right edge at 32:9 (room $1E). Now the policy gives every margin tile its full
X with `PpuWsSetOamFullX` at line 8, for the OAM being drawn: the side comes
from the object's WRAM position (at most a frame ahead, a few px, while the
two candidates are 512 apart). Set at draw time rather than from the OAM
upload hook (`dma_set_oam_xy_notify_hook`) because the raster snapshot
restores OAM per field but not the full-X table: an upload-time value would
belong to the next field. Nothing extra needs saving for rollback; the PPU
still checks the low nine bits. Objects now reach the whole margin.
Checked at 32:9 (RA0 and RA1): r0e/r50 gain the far-margin monster and sign,
r1e's right-edge ghosts move to their left-margin places; 16:9 frames are
byte-identical to the previous build.

Limits at the time: battles and the world-map markers (`$01:E633`) were not
widened (done since; see "battles and world-map markers" below).

## 2026-12-07 night: snesrecomp 5f40329a (timing horizon on)

Repinned from aa7fd521 to 5f40329a (35889507 cheaper interpreted opcodes and
instruction hooks; 5f40329a compiles the timing horizon in by default).
Existing build dirs keep a cached `SNESRECOMP_TIMING_HORIZON=OFF` from the
opt-in era, which beats the new default: build-lto and build-lle were
reconfigured with `-DSNESRECOMP_TIMING_HORIZON=ON` (a fresh configure gets
ON). Regen: program manifest identical.

Gate17 (build-lto vs build-lle, both with the horizon) is identical to
gate16: boot RA0/RA1 pass, bosses 0/17 at RA0/1/2 (125.85M interpreted,
80.3% native), rooms 0/101 at RA0/RA1, ref 36/101, talk 2/244 (r60/r61),
the two known r06 BRKs, 5 gap entries. Wall time 981 s (gate16: 1107 s).
Widescreen-on room sweeps on the same exe: 16:9 RA0 and 32:9 RA1 both widen
100 of 101 rooms, no BRKs, WRAM differs from lle only in the OAM buffer.

## 2026-12-07 night: widescreen battles and world-map markers

**World map.** It is room `$00`, a mode 1 room (64x48) like any other, so the
field policy already widened its map. What was missing were the location
markers: `$01:E633` (DP `$1CAE`) writes them as 16x16 sprites from `$0D00`
(sprites `$40`-`$7F`; `$01:E740` first parks all 64 at X/Y/tile/attr `$01`
with every high bit set, X `$101`) from the table at `$07:EB44` (5 bytes:
row, column, flag, tile, attribute; flag 0 = always, else bit
`$80 >> (f & 7)` of `$0EA8 + f/8`, i.e. `$00:9776`; a row byte with bit 7
ends it). It culls to a 19x13 tile window `[$06,$07) x [$08,$09)` around the
hero, one tile past each native edge, and rebuilds only when the hero's tile
changes or `$12` is set; the game relies on the buffer staying put between
rebuilds. Two more hand-owned `mod_hook`s in `recomp/bank01.cfg`: `$E6A9`
(after the park call, rebuild path only) notes a rebuild; `$E648` (the shared
exit) re-reads the table, checks that it finds exactly the markers the game
drew (else it backs off and logs once), appends the markers that fall in the
current margins after the game's own (never past its 64 sprites), and keeps
every marker's full X in a 4-generation list (the drawn OAM can be a build or
two behind, more with run-ahead). If the margins change without a rebuild
(the map widening as it fades in), the appended markers are parked and
rewritten. While the world map is widened only those marker sprites are
hinted, with their full X; the parked `$101`s and the HUD sprites decode
like hardware. Not appending through the game's own window: 143 markers, so
a wider window could run past sprite 127 into the high table. Coverage: the
early-game map around Foresta (the only margin marker there sits under
cloud cover, as natively); no later-game save was available to check a
visible margin marker.

**Battles.** Mode 1, BG1 the enemies at `$4000` (BGSC `$42`), BG2 the
backdrop at `$4800` (`$4A`), BG3 menus/status. Every backdrop is a tiled
256 px ring, so BG2 is drawn straight from VRAM into the margins (no
resolver) while BG1 and BG3 stay inside 256; BG1 would repeat the enemies.
`BattlePolicy` (before `FieldPolicy` at line 8) needs mode 1, `$42`/`$4A`,
display on, no mosaic (the battle intro); sprites decode like hardware with
no hints. `FFMQ_WS_BATTLE=0` keeps battles 4:3 for tests. Checked: all 17
boss arenas at 32:9, three regular formations, Flamerus/Hydra/Dark King
fights frame by frame at 21:9 (flashes, fades and HDMA splits carry into the
margins), run-ahead 1. Dark King's arena (`$0A9C` = 0) has its floating
platform in the backdrop, so BG2 is clamped on its lines 112-183 there
(empty space beside it); `PpuSetWidescreenLayerWorldRepeatBand` was tried
and smears a nebula streak across the margin.
Menus and the save screen stay pillarboxed.

**Status band.** After drawing, the margins of lines 184-223 are blanked
whenever the frame is widened. Their layers were already clamped, but colour
math on the backdrop (battle flashes) lit them, and room `$62`'s dark-blue
backdrop showed beside the status window in the field (native is black there).
That is the only 16:9 field-frame difference from the previous build
(room `$0E` byte-identical).

Also from the snesrecomp review: the proof's VRAM address now handles 64x64
maps (`$4B`: bottom half at +`$800`), and the header no longer claims the code
never writes guest memory (the sprite hooks write the OAM staging buffer
`$0C00-$0E1F`; WRAM-comparing gates run at 4:3).

Gate18 (4:3, build-lto vs build-lle) identical to gate17: boot RA0/RA1 pass,
bosses 0/17 at RA0/1/2 (125.85M, 80.3% native), rooms 0/101 at RA0/RA1,
ref 36/101, talk 2/244 (r60/r61), the two known r06 BRKs, 5 gap entries.
Widescreen-on sweeps (native vs lle): rooms 16:9 RA0 and 32:9 RA1 widen 100
of 101, bosses 21:9 RA1 all arrive; every WRAM difference is in the OAM
buffer; no BRKs. Power-on RA0/RA1 and Continue from play/ pass.

## 2026-12-07 night: widescreen frame checksums in the gate

The gate now lives at `../.local/tools/gate.sh` (it was only in a session
scratchpad before; `GATE_EXE`, `GATE_GAPS` override the exe and the gap
report folder). Its new step runs `../.local/tools/ws/wsframes.py check` and
prints one line: how many of 52 widescreen runs differ from the baseline
`../.local/tools/ws/wsframes-baseline.json`.

The runs: nine field rooms ($0E $21 $14 $1E $62 $26 $34 $49 $50) walked
both ways, the world map, and Behemoth, Pazuzu and Dark King fights, each at
16:9 and 32:9 with run-ahead 0 and 1; 57,012 frames. Each frame's CRC32 comes
from the host's `SNESRECOMP_PRESENT_LOG` (one present per simulated frame
headless; two runs give identical logs), so no pictures are written and the
whole step takes about 40 s. Differing runs keep their job folder under
`../.local/sweep/wsframes`, with details in `wsframes.log`;
`wsframes.py shots <exe> <run> <frame>` writes the picture of one frame (run
it with the old exe too to compare). After a change that is meant to alter
the picture, look first, then `wsframes.py record <exe>`.

Baseline: play/ build 4f9d5ff3 (19a0dfc). Checked against the previous build
(1060d715): 32 of 52 runs differ, all explained (battles now widened: the
three bosses, plus the random battles the walks in $1E/$26/$49 run into; the
status-band margins in $50 and $62). The world-map run is identical: its one
margin marker sits under the cloud cover, as natively.


## 2026-12-07 night: widescreen wipes (battle entry, room exits)

**What was wrong.** The box wipe into a battle (and back out, and out of a
room by stairs or to the world map) is the colour window: window 1 on every
layer (`$2123-$2125` = `$22`), `$2130` clip-to-black outside it (`$40` going
in, `$50`/`$52` coming out), edges per line from HDMA, then a mosaic zoom.
Its edges are native coordinates, so on its first frame the margins were cut
off and the box closed over the 4:3 picture only. Room exits had a second
problem: on the frame the wipe starts, the game has already moved the hero
and loaded the next room's map into `$7F:8000`, so the proof failed and the
whole wipe ran pillarboxed.

**Engine (snesrecomp e2f43174 on fork main, pinned here; it is 5f40329a +
38ef26e0's header comment + the CMake cache migration + this change).**
`PpuSetWidescreenWindowScale(ppu, layer_mask, window_mask)`: presentation-only
scaling of game-authored window edges across the widened frame about the
window's own centre `c` (native `[0, c]` onto `[-extraLeftCur, c]`, `[c, 256]`
onto `[c, 256 + extraRightCur]`). A full-screen window becomes the full frame
and a box closing on the hero still closes on him. Reset every frame with
the other policies; no effect at 4:3 or with zero margins. Test:
`tests/ppu/ppu_window_scale_test.c` (in `tests/run_c_tests.sh`): default
edges unchanged, full and near-full windows, centred and off-centre boxes,
a box at its centre point, asymmetric margins, budget/margins 0, reset and
mask. With the scaling disabled it fails 6 checks; the view-anchor,
world-mirror and elastic-band tests still pass.

**Port (`src/ffmq_widescreen.c`).**
- `FieldPolicy` scales window 1 on all six window layers only for that
  set-up (`windowsel` = `$00222222`, `$2130` bits 6-7 = `01`); other window
  uses keep native edges.
- The resolver reads through `Src()`: live WRAM, or (`s_frozen`) a copy of
  `$1900-$1AFF` and `$7F:8000-$7F:FFFF` taken on every live-proven frame
  (32.5 KB memcpy). When the live proof fails during a run (streak >= 2),
  the policy tries the copy with the last proven cameras moved by the
  scroll registers' change since then (the step can still finish on the
  wipe's first frame). The picture still has to prove it, so a run can't go
  on showing anything VRAM disagrees with. While frozen, no sprite is put
  in the margins (the objects in WRAM may already be the next room's).
- `FFMQ_WS_LOG=2` also prints the window registers, `$2130` and mosaic per
  frame, and a `frozen` line whenever the copy is tried.

**Checked.** Random battle entry in `$13` frame by frame at 16:9, `$1E`
at 32:9 (box closes on the hero over the whole widened picture, the mosaic
zoom included); `$14`'s walk out to the world map at 32:9 (widened until the
screen goes black at frame 1791; 0 misses every frozen frame) and the box
opening on Bone Dungeon when it comes back in.

Gate19 (4:3) identical to gate18: boot RA0/RA1 pass, bosses 0/17 at RA0/1/2
(125.85M, 80.3% native), rooms 0/101 at RA0/RA1, ref 36/101, talk 2/244
(r60/r61), the two known r06 BRKs, 5 gap entries. Widescreen sweeps as
before (rooms 16:9 RA0 and 32:9 RA1 widen 100/101, OAM-only diffs; bosses
21:9 RA1 arrive; no BRKs). Frame checksums: 16 of 52 runs changed, all of
them wipe frames (battle entries in the $1E/$26/$62 walks; $14's exit and
re-entry); looked at, then re-recorded (baseline a788ade7, 0/52 on recheck). Gate19 ran on the
same change built from a working copy; the repinned build (d7337b82) gives
the same 52 runs frame for frame and passes power-on.

## 2026-12-07 night: battle-exit wipe; widescreen inventory done

**Battle exit.** Leaving a battle (win, flee or give up) runs the field's box
wipe: `windowsel` `$00222222`, `$2130` `$40`, then a mosaic zoom inside the
box. `BattlePolicy` refused any mosaic (it was meant for the battle intro)
and never scaled the window, so the first wipe frame snapped the widened
battle to 4:3 and the rest closed pillarboxed. Now that wipe signature lets
mosaic through (the intro's mosaic still keeps battles 4:3) and calls
`PpuSetWidescreenWindowScale(0x3F, 0x01)` as the field does. The engine's
mosaic grid already extends periodically into the margins (`PpuMosaicAt`).
Checked frame by frame at 16:9 and 32:9 (give-up exit in room `$66`): the
box closes over the whole widened picture, mosaic blocks run into the
margins, enemies stay inside 256 (BG1 clamp).

**What stays 4:3, and why that is final.** A survey build printed the PPU
set-up of every pillarboxed frame across the room, boss and talk sweeps
(16:9). Everything left is on black, so widening would change nothing:
the logo/title (mode 7 `$42/$4B` and `$62/$69`, mode 1 `$62/$69`), name
entry and file select (`$3B/$4B`), the battle intro before any layer is on
(`$42/$4A`, TM `$00`), forced blank, and one sweep point (room `$05`,
`r05_m16_0805`) whose staging leaves the display blanked the whole run (its
4:3 picture is black too). Menus over the field keep their own pillarbox
(BG maps are the menu's).

Gate20 (4:3) identical to gate19 (boot RA0/RA1 pass, bosses 0/17 at
RA0/1/2, 125.85M, 80.3%; rooms 0/101 RA0/RA1, ref 36/101; talk 2/244;
the two known r06 BRKs; 5 gap entries; widescreen frames 0/52). Widescreen
sweeps unchanged (rooms 16:9 RA0 and 32:9 RA1 widen 100/101 with
OAM-only diffs, bosses 21:9 RA1 arrive, no BRKs). `wsframes.py` gained a
`battleexit` scene (talk point `r66_m34_1905_o00_v77`, frames 1380-1500;
the wipe ends at 1443): baseline re-recorded, 56 runs, the 52 old ones
identical.

## 2026-12-07 late night: optional fixes, gameplay settings and music

Three default-off packages on the Mods page, all in `src/ffmq_qol.c`. Code changes are `mod_hook`s, hand-owned below the generated blocks of `recomp/bank00.cfg`, `bank02.cfg` and `bank0d.cfg`; each is pinned with `expect_bytes` and armed only while its feature is on. Data changes go to `cart->rom` at activation. The reset callback undoes both before the plugins run on every launch. Flags and bits found along the way are in `docs/GAME_FLAGS.md`; keep adding to it.

**ffmq.fixes**
- `life_undead`, hook at `$02:923D`:
  - USA Life kills any lower-level monster that is not undead. The undead check reads +`$2E` bit `$04`, which only Ooze and Beholder have.
  - The undead are the Zombie-weak monsters: +`$56` bit `$08`, monster byte 12 (Skeleton, Red Bone, Skuldier, Zombie, Mummy, Ghost, Spector, Minotaur Zombie, Skullrus Rex, Flamerus Rex).
  - MysticForge's one-byte BNE→BEQ fix would make Life kill only Ooze and Beholder. The hook decides on +`$56` instead, finding the target through `$048D` and the DP table `$02:8F4A`.
  - Verified on Behemoth (lv1): with +`$56` poked to `$08` the fix kills it; living, it is "ineffective" with HP unchanged; with the fix off it dies as in stock.
- `silence`, hook at `$02:9CD4`:
  - Silence's `JSR $9DE4` (TSB on the status) runs with A = 0. The hook loads `$01`.
  - Verified on Mages (battle `$45`): the hero's `$1021` is `$01` from the 4th Muffle on, and stays `$00` with the fix off. The blocking and the cures already exist (fixes agent).
- `pazuzu_floor6`, hook at `$00:AEA9`:
  - This is the `JSL $9760` in event opcode 23. When the script pointer is one of the six floor-flag sites of the warp script `$03:FCBC`, flag `$40-$45` becomes `$45`.
  - The script bytes are checked at activation, because bank 03 has no cfg.
  - Verified with four start timings: stock went to 2F/3F/4F/5F, and the fix went to 6F every time.

**ffmq.gameplay**
- `rewards` (`$02:89A8`): XP/GP ×0-8.
- `difficulty`: monster HP, attack and magic table scaling.
- `no_white_on_enemies`: targeting bytes of actions 158-160.
- `battle_speed`:
  - `$00:AFE6` clears the MESSAGE SPEED bits when script `$03:AF37` loads `$0E9B`, so messages last 15 frames; the saved setting is untouched.
  - `$02:ED79` caps the damage-number hold at 30 frames.
  - On the Behemoth point the battle took about 170 frames instead of about 730, with the same XP and end room.
- **Dropped:** dialogue speed. Field text already appears a page at once. A hook on the window open/close waits (`$00:A2A2`) saved only about 3 frames per box, so it was removed.

**ffmq.music** (`tracks`), hooks at `$0D:81FC`, `$8201` and `$85D5`. MSU-1 track N = song id N, the numbering of Conn's patch, so existing FFMQ packs work.
- **Activation:** it points `SNESRECOMP_MSU1` at the `music` folder beside the exe, unless the user set it. The chip picks the pack prefix with the most tracks. Activation records which tracks exist.
- **`$81FC`:** starts the track and sends song 0 (silence) to the SPC, so sound effects stay.
- **`$8201`:** puts the real id back in `$0605`.
- **`$85D5`:** `$F0`/`$F1` stop the track.
- **Determinism:** host chip calls skip speculative frames. Guest behaviour depends only on which files exist. Netplay needs the same files.
- **Verified with a synthetic 26-track pack:** title `$18`, dungeon `$06` and victory `$04` came from files. The `$0600-$060B` mailbox equals stock at every sample. Game state differs only in the frame counter, because the silent song uploads faster. With no files, the original music plays.

**Music pack import (same night, later).**
- `player/Import Music Pack.cmd` + `player/import_music.ps1` (PowerShell 5.1, no downloads, game folder only). The player drops a pack's `.rar`, `.zip`, `.7z`, folder or `.pcm` files on the `.cmd`. It copies tracks 1-26 into `music\` as `ffmq_msu1-N.pcm`, rejects files without the `MSU1` header, prints which songs the pack covers, and enables `ffmq.music/tracks` in `mods/preloaded/state.toml`. `/remove` deletes the tracks and disables the feature. `.rar`/`.7z` are unpacked to a temp folder with Windows' `tar.exe` (libarchive 3.8.9 here reads both), falling back to 7-Zip; the temp folder is removed afterwards. Tested with a `.7z`, a broken `.rar`, and the real Shakianski pack (RAR5, 26 of 26 imported in 2 s; a Continue run played title `$18` and Foresta `$0F` from files and matched the no-music run room for room). The pack also has an `ffmq_msu1-0.pcm` the game never asks for; it is ignored.
- `player/music/README.txt` is the in-folder guide; `docs/MUSIC.md` is the full one (where to get packs, import, manual steps, track list). Both are staged beside the exe by CMake.
- **The `ffmq_msu1.zip` that zeldix links first is Conn's ROM patch kit** (`.ips`, `.asm`, `.msu`, readme): no audio. The `.pcm` audio is a separate, much larger download from the same thread. The importer says so when it finds no tracks.
- Verified: import from a zip (3 tracks, a fake 4th rejected) → the game logged "3 of 26 songs replaced from track files" and played song `$18` from its file; re-import keeps one `ffmq.music` entry; `/remove` cleans up.
- The song table in `docs/GAME_FLAGS.md` now follows Conn's track map; the earlier names for `$02`, `$03` and `$19` were wrong.
- recomp-ui bumped to upstream `7b519c0`.

## 2026-12-07 late: hold-to-run moves off Y to R2

- **Why:** Y is the game's ally AUTO/MANUAL toggle, so every run flipped Tristam (Carl's playtest). Button test in room $13 (WRAM diff after one press): Y writes `$10A0`, L and R write `$1031`, A/B/X/Start all act, **Select changes nothing** in the field.
- **Now:** default is the controller's **R2** trigger plus Select (Right Shift on the keyboard). `run_button.txt` takes R2, L2 (each also takes Select), any SNES button, or OFF. The SNES pad has no L2/R2, so the trigger comes from a new host accessor `snesrecomp_host_pad_trigger_held(seat, right)` (fork: `runner/src/desktop/host_api.h` + `host_main.c`); it is live host state, not latched input, replays or netplay.
- **Launcher:** new **Buttons** page, "Hold to run" (`NativeConfig.cs`, writes `run_button.txt`; no file reads as R2). Test "run_button.txt holds the hold-to-run button; no file is R2".
- **Sweep:** `prepare_job` now always writes `run_button.txt` (Y, or OFF with run_off), so the EXPLORE scripts' `+y` walks still run as before.
- Verified headless (no file): right+select runs (60 speed-2 frames), right+y walks at speed 1.

## 2026-12-07 night: Aquaria playtest fixes (sprint drift, 4:3 drops, edge mirror)

Carl's Aquaria session (19 marks, `play/diagnostics/mark-1796703489..4422`) reported five bugs. What each was:

- **Running shifted the map, NPCs and walls (the root of most of the rest).** Two step loops in bank $01, `$01:97B4` and `$01:9DC0` (stairs, ice, hops; Bone Dungeon and Aquaria), `DEC $1926` by one per frame but still move `$1928` pixels. At run speed 2 each such frame moved 2 px for a count of 1, so a step drifted 1 to 7 px off the grid until the next room (marks: 1 px in Bone Dungeon room $14, 5 px in Aquaria room $18). `ffmq_run.c` now spots a counter that fell by 1 at speed 2 and spends the next frame at speed 0 (moves 0, counts 1), so the two frames total 2 px as walking would, and the step finishes walking. Checked: a 12,000-frame replay of Carl's inputs with run held throughout (`FFMQ_RUN_FORCE=1`) never leaves the grid; 12 random run/walk fuzz sessions in Bone Dungeon, Aquaria and towns, none drift.
- **Talking, jumps and battle starts bounced to 4:3; 4:3 sometimes stuck.** Mostly the drift above (a drifted picture fails the proof). The proof also had no slack: one miss in 16 samples dropped widescreen. Now (`Prove`/`FieldPolicy`): 40 samples (8 x 5); a run starts with at most 2 misses (10 when the camera comes straight from the hero's tile rather than a guessed neighbour) and continues with at most 10. A second camera candidate follows the last proven camera by the scroll since, for moves `Camera()` cannot model (turtle and stepping-stone hops). In two-level rooms (`$19B4` bit 3) a cell that matches the other level counts too: a hop flips the level at once, but the picture is only redrawn as rows stream in. Bone Dungeon's sand room never went wide before (events draw the sand path into VRAM only, 8 of 40 cells); it does now. Result: all 19 marks, a run + talk route from each, **0** frames at 4:3 mid-field (was 184-427 frames on several); talk points 25 of 25 wide.
- **Foresta showed a mirror of the town on its west side.** The margins showed the room wrapped all the way across (the camera does not stop at an edge, so the game shows a little of the far side, but a full-width margin reached a second copy of the east side of town). Now the margins and the zoom bands wrap only as deep as the native view itself crosses the edge (at least 2 metatiles), then repeat the outermost wrapped pair: the tree border continues. Not on the world map. `FFMQ_WS_EDGE=wrap` restores the old margins.
- **Other rooms' layers mid-screen.** Marks 17/18 (Aquaria's frozen pond) are a real second level the game draws (bsnes agrees). Mark 14's strip of furniture at the top of a house is the game's own line 8: the row above the house is the next interior on the shared map, and the 4:3 picture shows it too.
- **Battles:** the battle policy allowed the intro mosaic (`FFMQ_WS_BATTLE_MOSAIC=0` restores the old cut), so battle starts stay wide. The black margins on the way out are the game's window box.

Gate (LTO): boot RA0/RA1 pass; bosses 0 of 17 at RA0-2; rooms 0 of 101 at RA0/RA1; talk 2 of 244 (the two known Doom Castle points), the known BRK. The bsnes picture check went from 36 to 37 differing points: `r1d_m1d_3a05` ends in a random battle with a different third enemy, and the shipped 0.3.2 exe gives byte-identical RAM on the same job, so it is not this change. Widescreen frames: 12 of 56 runs changed, all field runs where the margins used to reach the wrapped far side (rooms $0E, $21, $34, $50, $62); looked at, then re-recorded as the baseline.

Tools for this round live in the session scratchpad (`mr/`: `markrun.py`, `fallback.py`, `fuzz.py`, `rvw.py`, `driftscan.py`). `FFMQ_POLLS_AT` (`ffmq_bridge.c`) delays a poll replay to a given frame; research only.

## 2026-12-08: ice playtest fixes (0.3.4)

Carl's session 1796735193 (18 marks, Aquaria to the Ice Pyramid and Focus Tower, `play/diagnostics/mark-1796735274..8732`) plus a request for weapon switching while walking.

- **Weapon switch while walking** (`ffmq.gameplay/weapon_switch_walking`, default on, Controls group; RA allowed). Two blocks in the game: the field gate at `$00:8B57` (`LDA $92 ; AND #$BFCF`) refuses the L/R/Y handler while any other button, the D-pad included, is held; and the step routine (`$01:935D JSR $8B76`) masks L/R/Y out of `$8E` every step. Hooks: `bank00 8b65 FfmqWeaponSwapWhileWalking` clears the D-pad bits from the test when L or R is held; `bank01 9360 FfmqWeaponSwapDuringStep` puts L/R back into `$8E`. Checked: holding up and pressing L mid-step changes `$1031` while `$0E8A` keeps counting.
- **Floor badge (1F/2F/B1) follows the widescreen picture**, bottom right, zoomed or not. `BadgeFind` reads the BG3 box (tiles `$F7/$FC/$F9/$F8`) from last frame's per-line BG3 scroll; `BadgePlace` moves it with BG3 elastic bands (slots 3-5, BG3 unclamped + widened); zoom frames draw it from the PPU copy (`ZoomDrawBadge`).
- **No 4:3 flash on battle starts and town/dungeon exits/entries.** The zoom stays on through dark frames and battle frames (`s_zoom_battle`, `s_zoom_wipe`); during the box wipe the bands are drawn or blacked out from window 1 at lines 8 and 182.
- **World-map markers in the zoom bands** (`ZoomBandMarkers`: `$07:EB44` rows outside the game window, free OAM slots `$40-$7F` that hold the parked word `0x0101`).
- **Objects past a room edge are hidden** in the margins (`IsoHidden`, `s_edge_on`): the enemy wrapped into the black below Pazuzu's Tower 5F, the townsperson in Aquaria's water (mark 16). A first version also hid objects standing on blank metatiles; the sweep review showed that removes real objects (rocks in water, shop counters, jars), so it is gone.
- **Ice cave edge fill** (`EdgeFillers`, `s_force_id`) and the Ice Pyramid's isolated rooms (`Metatile0Blank` guard in `RoomIsolate`).
- **Mark 4, the strip of ice across the picture:** a two-level room draws each row with the level the hero was on when the row streamed in, so after a level change a row of the other level stays across the screen until the camera streams it again (in 4:3 too). `RowLevels()` samples each visible BG1 row against both levels and the margins draw that row with the level it shows (`s_row_xor`).
- **Not bugs:** mark 17 (mine) matches the reference build in 4:3; mark 18 (Focus Tower statue) is the game: the statue only stays once pushed onto its end square (`$0EAC` flag), see `focus-tower-statue.md` in the project folder.
- Known, not fixed: at a room corner the edge fill can pick a different tile for a half-visible top row (Ice Pyramid, a 2-tile piece). During a teleport/exit box wipe a loose piece of a neighbouring room can show in the band for a frame or two (r6b, r55).

Debug: `FFMQ_WS_CLAMP=<hex>` overrides the layer clamp mask (and widens BG3 when bit 2 is clear); `FFMQ_WS_LOG=5` prints per-line scroll, layers and colour math. Tools (session scratchpad): `sw/sweepws.py` (all 101 room points, contact sheets, 4:3-like flags), `sw/seq.py` (one point, frame montage), `mr/markrun.py` with `MR_BASE`/`MR_ARGS`/`MR_MODS`.

## 2026-12-08: widescreen playtest 2 fixes (0.3.5)

Carl's session 1796747282 (36 marks, Windia to the volcano, Pazuzu's Tower and the giant tree, `play/diagnostics/mark-*` of that session) plus the two 0.3.4 carryovers. All in `src/ffmq_widescreen.c`.

- **Walk isolation** (`RoomIsolateWalk`, maps that are not houses-on-one-map): walls are same-level cells with `$7F:D174` height bits = 7 or a blank metatile (attribute table: two bytes per metatile, low 3 bits of byte 0 the height layer, 7 impassable; from the ffmq-info disassembly, hero move `$01:EF5C-$01:F0A3`, lookup `$01:F26B`). Flood from the hero; keep the flood dilated by what the 256x224 view can show (8 columns, rows -5..+6); the rest is drawn as the commonest wall. Hides the other half of the lava maze, the frozen Aquaria copy, the other Falls Basin pools. Other-level cells count as passable (deliberate: stairs lead there). Not on the world map.
- **The hero cell is the camera's** (`s_cam_cell`, `HeroCell`): on Pazuzu's Tower stairs the game moves `$0E89/$0E8A` to the next floor (20/25 metatiles away, same map) a few frames before the picture follows, and the camera is then proven from the last one. Seeding from the raw tile hid the floor on screen while its monsters kept drawing. `IsoHidden` uses the same offset.
- **Wrapping rooms** (`WrapAxes`): an axis wraps when at least two lines are walkable on both sides of its seam (volcano hall, room 3F); then the margins show the wrap instead of the edge fill, so the hall no longer pops a column at a time. `EdgeDepth` only folds as much as the native picture shows.
- **Edge corners** (`CornerFill`): past both edges, a wrapped row/column is filled with its commonest metatile across the native span (fixes the Ice Pyramid top-left piece, carryover).
- **Colour-math haze** (`s_blend_voids`, room 38): blank cells and fills are replaced by `SolidFiller` (the commonest non-blank metatile) so the subscreen haze does not show as bright "water in the wall".
- **BG2 in the zoom bands** shifts with the band (`ZoomBand`): mountains, sky, cave ceilings and the rope bridge backdrop continue above and below instead of repeating.
- **Giant tree** (`$1A4C = 8`, `s_trunk_room`): margin rows below the trunk's map data continue the trunk run.
- **Houses** (`MetatileBlank` palette check): interiors on one map stay isolated again.
- **Exit/teleport wipes** (carryover): no `RoomIsolate` while frozen; the last proven isolation fits the snapshot.
- **World map**: edge rule on everywhere, the top edge continues the terrain.
- Not bugs: mark 9 is mid-fade black.

Debug: `FFMQ_WS_DUMP=<frame>` writes `ws_room.ppm` (isolated cells tinted), `ws_bg1/bg2.ppm`, `ws_dump.txt` (hero, view, iso state). Tools (session scratchpad): `mr/marks.py` (every mark, wide over 4:3), `mr/dumpmark.py`, `mr/motion.py` (walking sheets), `sw/sweepws.py` (`SW_KEEP=a-b`, `SW_LOG=1`, `SW_WSLOG=n`, copies `ws_*` dumps).

## 2026-12-08: 0.3.6

0.3.5 had brought back the rule that hides margin objects standing on blank (or other-level) metatiles, added while chasing the Pazuzu's Tower monsters. The 0.3.4 sweep review had already removed it because real objects stand on such cells (rocks in water, shopkeepers behind counters, jars). The Pazuzu case was the isolation grown from the wrong hero cell (fixed by `s_cam_cell`), so the rule is gone again. Gate clean (known items only); wsframes: only r1e changed (a monster at the frame's left edge is drawn again, as in 0.3.4); baseline re-recorded.

## 2026-12-08: 0.3.7 (player reports from Discord)

- **The launcher said "Updated to 0.3.2" after every update and kept offering it.** `UpdateService.CurrentVersion` reads the launcher's own stamped version, and releases 0.3.3-0.3.6 shipped the launcher built on 2026-12-07 at 0.3.2 (`package_release.sh` copies `launcher/bin/Release` as it is). The game itself did update. `package_release.sh` now refuses a launcher whose `deps.json` is not stamped with `VERSION`; rebuild it with `powershell -File launcher/build.ps1 -Test` before packaging. The rebuild also showed `AchievementRules.cs` was missing the `weapon_switch_walking` row added to `src/ffmq_ra.c` in 0.3.4 (test failure); added.
- **Blurred borders work with Direct3D and the software renderer** (snesrecomp ef5f0220): the blur math moved to `runner/src/desktop/blur_borders.h`; the SDL presenter computes it from the locked frame at EndDraw and stretches a 128x96 bilinear copy under the picture. The settings row is no longer dimmed off OpenGL; launcher text updated.
- **Rewind moved from F12 to Backspace** (F12 is Steam's screenshot key). A config.ini still saying `Rewind = F12` is rewritten once (`ConfigRewindKeyMigrated`); any other binding is kept. Hosts with the F7/F8 state-menu layout are untouched.
- Dash report ("only Y runs, even set to R2"): the player was on the stale-launcher install; the run code reads R2 from the trigger axis of an SDL GameController and Select as a fallback. If it persists after 0.3.7, ask for `run_button.txt` and the controller model.

## 2026-12-08: 0.3.8 (one launcher)

- **Players met two launchers.** The zip had the Companion and, beside it, the setup host (`FinalFantasyMysticQuestSNESRecomp.exe`, recomp-ui with only Generate & rebuild), and the Companion's Play opened that recomp-ui window whenever a build was due, which is after every update. Players pressed its Play without rebuilding and kept playing the game from before the update; that is why the D3D blurred-borders fix in 0.3.7 "still didn't work" for a player on Direct3D 12, and likely the Y-only dash report too.
- **Now:** the setup host is in `setup\` (`stage_setup_host.sh --exe-subdir`); the Companion is the only exe at the top. The Companion has a Game setup page (`HasSetup`): readiness says "Run setup" while `build\SOURCE_REVISIONS` differs from the pack's, Run setup calls `setup\...exe --companion-build --rom <rom>` (snesrecomp `snesrecomp_codegen_host_companion_build`: toolchain, generate, configure on first use, `cmake --build`, all with no window, "progress <f> <text>" on stdout), then reopens on build\. Play always starts `build\...exe --no-launcher --rom <rom>`; the "open the game's setup screen" Play option is gone. A setup host that is double-clicked opens the Companion instead (`SetupHostOpenCompanion`, `SNESRECOMP_NO_HANDOFF=1` keeps recomp-ui). The Companion removes a 0.3.7 top-level setup exe left by an update.
- Lessons carried over from the EarthBound and Lagoon companions: UTF-8 forced for the Python step (cp932 locale broke EB), `PSModulePath` dropped for the child (a PowerShell 7 parent breaks 5.1), comma-decimal progress parsed, a non-ASCII ROM path read from a plain-named copy in build\, and long / non-English folder paths named in the failure message. The Python generate child now gets `CREATE_NO_WINDOW` (it popped a console from a windowless parent).
- Test: `FFMQ_TEST_SETUP_PACK=<unzipped release> FFMQ_TEST_ROM_FILE=<rom>` runs the real Game setup build through `SetupPack.BuildAsync` (fresh pack: 42 s here, then boot test PASS).

## 2026-12-08: 0.3.9 (MSU-1 music actually plays)

- **Music replacement never produced audio.** A player (issue 1) heard only sound effects with the correct Shakianski pack imported. Headless capture (`--capture-wav`, test config with `Renderer = software`, `OutputMethod = SDL`, `NewRenderer = 0`) showed it: `FfmqMusicStart` at `$0D:81FC` runs **twice** for one `STA $2141`. The APU port write sends the instruction back through the interpreter, whose pre-opcode hook fires again. The first call started the track and set A to 0, the second saw song 0 and took the "no track: stop" branch, so every track stopped on the frame it started. The December 7 checks only read the "song from track file" log line, never the audio.
- **Fix:** a call with A = 0 while the request byte `$0601` holds a replaced song is that second pass, so it returns without touching the chip. Same idea as `FfmqMusicKeepId`, which already read `$0601`.
- **Verified by audio:** the 0.3.8 build's capture correlates 0.000 with `ffmq_msu1-24.pcm` (title), the fixed build 0.575 at exactly 2.98 s (song `$18` starts at frame 59, so 2 s into the track); music then continues for the whole 66 s run instead of going silent. Lesson: check MSU-1 changes by audio, not by log lines.
- `import_music.ps1`'s not-built message now names the Companion's Run setup instead of recomp-ui's Generate & rebuild.

## 2026-12-08: 0.4.0 (ROM file picker)

- 0.4.0 put "Choose your ROM" on the Tools page; 0.4.1 replaced it with a **Browse…** button under the ROM box on the Game page (`launcher/RomBrowse.cs`: finds the SDK text box `option:rom.path`, adds the button in its row, picking a file fills the box and presses Apply settings). Launcher-only: no gate.
- 0.4.2: issue 1's player never found Game setup (last sidebar item, below the fold) and pointed Game folder at `setup\` because its help text named `FinalFantasyMysticQuestSNESRecomp.exe` (the forwarder the Companion deletes). Now a **Run setup** button sits first beside Play whenever `SetupPack.NeedsRebuild` (`SetupButton` in `launcher/RomBrowse.cs`: opens Game setup and presses its Run setup), and the Game folder help says it is the unzipped folder with the Companion in it, normally left alone.
- 0.4.3: **restart loop** (issue 1 video: the Companion flashed open and closed forever, following the cursor between screens). Saving the Game page with the pack root as Game folder (0.4.1's Browse… presses Apply, which saves every field) stored the root; `ReadSettings` used it raw, so the Play-page `Activated` check (pack root != its build\) restarted on every start. Now a saved folder goes through `SetupPack.GameFolder` like start-up does, and the `Activated` restart sets `FFMQ_COMPANION_RESTARTED=1` so a restarted launcher never restarts again. Regression test in `SetupPackPlay` (fails without the fix).
- 0.4.4: all Companion copies share one settings file (`%LOCALAPPDATA%\CompanionGames\final-fantasy-mystic-quest\...\settings.json`). Carl's 0.4.1 test copy in Downloads saved its ROM there; deleting the copy left his main `play\` Companion pointing at a missing ROM (Play blocked). `ReadSettings` now uses the copy's own `rom.cfg` ROM (`DefaultRom`) when the saved ROM no longer exists. Test in `SetupPackPlay`.

## 2026-12-08: 0.4.5 (mountain path margins)

- Carl's marks 1796751511 and 1796771372 (loc $32, room $4F, the mountain path before Windia): the 21:9 margins showed half a plateau with a monster, holes of background forest and a snow block. `RoomIsolateWalk` took the cliffs between the mountain's paths for walls between separate places and hid everything off the hero's path. Fix: count walkable cells of other areas inside the band the 4:3 view already shows (`foreign`); a map of separate places shows few (at most 104 across playtest 2's isolation marks 8-30), one place cut by cliffs shows many (563 here). With `foreign >= 256 && foreign * 2 > seen` the room is not isolated. `FFMQ_WS_LOG=2` logs `iso walk seen/foreign/hidden`.
- Checks: the 4:3 middle of the mark is pixel-identical to native 4:3 and to the LLE build; all 36 marks of session 1796747282 rendered with the released exe and the fix differ only in #36 (this room).
- Late-game sweep (rooms $4D-$6B, 21:9 zoom 100): new scratch tool `sweeptruth.py` stages each room, walks EXPLORE, and scores every frame's side margins against a mosaic of the game's own 4:3 views of the same map pixels. Nothing real flagged: the high scores were the mosaic transition effect (rooms $62/$65/$66/$68) and Pazuzu's Tower's cloud BG2 past its outer wall (room $59: BG2 is all clouds, so the real game shows them too). Borderline rooms checked by sheet: $4D (still isolated, coherent), $50 Windia (the black chasms reach into the 4:3 view too), $63 the ship (isolation now off, margins show sea).
- Lesson: in this file `static int EdgeDepth(int over);` and other forward declarations come before the definitions; anchoring a cut on a definition's first line with `str.index` cut from the declaration and duplicated half the file twice. Anchor with `count == 1` asserts.

## 2026-12-08: 0.4.6 (marks carry motion, a note and an agent prompt)

- B marks also write `mark-<id>-motion/f000.png`... : the 3 s before the mark, every second shown frame, ending on the marked frame (pixel-identical to `mark-<id>.bmp`). The ring keeps RGB copies in memory only while diagnostics are on; a background SDL thread writes the PNGs with a small built-in deflate (fixed Huffman + LZ77, Up filter; ~8 KB a frame on the title screen, 736 KB a clip). No zlib dependency.
- N after a mark: a one-line PowerShell InputBox; the text goes to `mark-<id>.txt`, a NOTE line to the session log. Test hook: `FFMQ_DIAG_NOTE_AT=<frame>` + `FFMQ_DIAG_NOTE_TEXT`.
- P ("copy for agent", after General Atrox's setup that Carl saw on Discord): `mark-<id>-prompt.md` for the latest mark (note, map/room/position, every file, how to replay, what to do), also put on the clipboard. Test hook: `FFMQ_DIAG_PROMPT_AT=<frame>`. Keys B/N/P are free in keybinds.ini (game uses Z X A S C V, arrows, Enter, RShift).
- **Do not delete `.local/sweep/boss` or `.local/sweep/talk` wholesale.** They hold the gate's inputs (`boss/bosses.py`, `boss/bosses_all.json`, `talk/talk.json`) beside the regenerable run dirs (`n0`, `n1`, `n2`). They were deleted for disk space on 2026-12-08 and rebuilt from the session transcript's generator scripts (17 boss points, 244 talk points, matching the baseline). For space, delete only `boss/n0 boss/n1 boss/n2 talk/n0 talk/n1 n0-rooms n1-rooms`.

## 2026-12-08: 0.4.7 (playtest 3: 4:3 boxes, floors, ship, ending, M key)

Carl plays **16:9, zoom 150, DisplayAspect 8:7** (frame 596x336). The harness config (`.local/conttest`) says `DisplayAspect = 4:3`, which gives a narrower frame (512 wide at zoom 150); mark renders must patch it to 8:7 or they miss margin bugs (scratch `markrun.py` does, via `MR_DISPLAY`).

**How this was checked, and why it matters:** single stills missed most of playtest 3. Every mark from the day's four sessions (81) was walked closed-loop at Carl's settings: each leg dumps the room, plans ~20 tiles over walkable cells (BFS), walks them, saves, and the next leg continues from that save; 7 legs, about 140 tiles each, frames kept as a contact sheet. Rooms a route cannot get around (boss rooms, scenes) were staged at 8 spread-out floor cells and walked from each. Suspects were then rendered native vs wide from the same save. Several bugs only show at some camera positions (Aquaria's stripes, the tower's floor), so walk, never trust a still.

- **4:3 boxes (marks 3, 9-13, 16, 24-26):** where BG2 draws the floor, BG1's floor cells draw nothing, and the isolation walk counted them as void, so it reached one cell and hid everything else (the Focus Tower showed black until the hero walked up to things). `FloorAttr`: attribute low bits `$x1` is floor; walls are 7. The second byte does not tell floor from void (the tower's floor is `$01 $00`, Doom Castle's `$01 $0B`, Aquaria's streets `$71`). Edge trims use blankness only, so Windia's blank outer columns are still filled.
- **Narrow rooms (Windia):** `s_narrow[axis]` when the room is no wider (taller) than the picture plus margins: no wrap on that axis and the full margin budget.
- **Edge trims:** up to two whole lines of nothing at a map's edge (Windia's black bottom rows) are filled like the space past the edge.
- **Edge fill:** a metatile under 5% of the map is a feature on the edge, not ground: the edge's own outermost cell continues instead (Aquaria's east bar repeated as stripes, marks 11, 30). A blank commonest metatile gives way to a drawn one only if that covers 5% of the map, never metatile 0.
- **Wrap seams:** past a wrapping edge, a column (row) whose two seam cells disagree about being void gets the edge fill (`SeamVoid`); a wrapped cell of another level (the Focus Tower packs four floors in one map) gets the edge fill too.
- **Floor seams (`FloorSeams`, mark 8):** two or more blank lines across the whole map between the hero and a cell make it another floor's: drawn as the seam line in that column (row) draws (Pazuzu's tower: the next floor up floated in the clouds). Only where the far side is wholly outside the native picture. A first version drew them blank, which put a black band under the mine at loc $23 (its lower half is rock with blank seam rows above); caught in the final re-walk.
- **BG2 same-scroll edges:** past a non-wrapping edge BG2 repeats its edge line. Mac's ship keeps BG1's deck and BG2's in two halves of one map (`$1A56` = w/2): BG2 stops at its half instead of wrapping into BG1's, which drew the deck a second time across the sea (mark 15).
- **Native view:** top is `cam_y + 8` (the field's first 8 lines are blank; at the Lava Dome's top they hold the wrapped lava row, which the zoom drew as an orange line), bottom `cam_y + 176` (status bar).
- **Ending (room `$05`, marks 20-22): `EndingPolicy`.** Not a field: BG1/BG2 repeat their own 256 px per line (the scene is 32 metatiles wide and seamless; past that the maps hold leftovers), BG3 (staff roll, "The End", status bar) stays native, no status-band blackout, no field zoom. Was: a jagged cloud bank and a second "The End" in a 4:3 box at the bottom.
- **Zoom bands:** `ZoomClampBackdrop` repeats BG2's first/last tile row in the bands when BG2 is a finite backdrop (not `$1A4C` 3/4).
- **Isolation gate:** 128 foreign walkable cells (was 256) when they outnumber the walk's own 2:1.
- **M** is now "copy for agent" (P is Carl's `PauseDimmed`).
- Judged legit after native compares: Doom Castle 4F's black squares (holes in the floor, also native), the Lava Dome's pit with stepping stones, Windia's cliff-top rock continuing past the map's right edge, loc $23's other corridors.

## 2026-12-22: Linux, Companion 0.17.1, no setup program (released as 0.6.0)

- Why: a player on Linux could not finish setup through Proton. The old setup host shelled out to `curl.exe` and `tar.exe`, which Proton lacks (read from the code, not reproduced).
- recomp-ui is out of the game, the build and the packages. The Companion is the only launcher, on both systems.
- `launcher/SetupBuild.cs` replaces `setup\...exe --companion-build`. On Linux it points CMake at the tools pack's own sysroot, so the player's `/usr` is never searched.
- `launcher/desktop/` is the Linux launcher; `launcher/tests-desktop/` draws its windows headless.
- `scripts/package_release.py windows-x64|linux-x64` replaces `package_release.sh`. The Windows zip has an empty `...Companion.dll` and the forwarder exe only because updaters up to 0.5.4 refuse a package without them; `SetupPack.RemoveOldPrograms` deletes both.
- Linux packaging needs `FFMQ/.local/linux-tools` (deps, lib and sysroot of `cmake-clang-v1-linux-x64.zip`). `libSDL3.so.0` is linked from its static SDL (X11 only, no Wayland backend) so the launcher sees controllers.
- snesrecomp: branch `ffmq/linux` (libcurl through dlopen, two CMake fixes). Pushed.
- Checked on Windows: setup build and a seed build from the release zip, boot from power-on, Continue (frame identical to 0.5.4), updater, tools download. **Not played on a real Linux PC.** `.github/workflows/linux-check.yml` checks the Linux download on GitHub with a made-up ROM. No emulators on Carl's PC: it froze twice right after one started.

## 2026-12-23: Enemy HP, Companion 0.20.0, AppImage (0.7.0)

- `ffmq.gameplay/enemy_hp` (issue 7): HP percentage alone, 25-400. It shares the stat table at `$02:C275` with `difficulty`; both only record their percentages and `ScaleMonsters` (src/ffmq_qol.c) rebuilds the table from stock, so activation order does not matter. Enemy HP wins for HP. Blocks RetroAchievements, off in race seeds.
- The launcher implements `IOptionAvailability` for a note under both options when both are on.
- The Linux launcher is on .NET 10.0.16: .NET 8 (out of support since 2026-11-10) has no OpenSSL 4, so it died on Arch and Fedora. The Windows one is still .NET 8.
- Linux releases follow the Breath of Fire II way: packaged on Windows, published as a pre-release, then `linux-check.yml -f tag=vX.Y.Z` starts them on six distributions, then made the latest release. The AppImage's root is the release folder itself (packaging/linux/AppRun).
- After 0.7.0: the AppImage is `...-x86_64.AppImage` with update information and a `.zsync` (scripts/appimage_update.py); upload both. The file name must not change again: published AppImages look for it. RecompLauncher's catalog and the Companion's updater use the `-linux-x64.zip`.

## 2026-12-24: Companion 0.20.2 (0.7.1)

- Launcher only; no change to the game's code. `ModCatalog.SettingOption` hands the manifest's `step` to `OptionDefinition.Step`, so the arrows and D-pad stay on the grid that `Validate` enforces.
- Avalonia moved to 12.1.6 with the launcher packages. The two must match.

## 2026-12-26: new toolkit, Companion 0.20.4 (0.8.0)

- snesrecomp `ffmq/linux` = fork main 2324dc73 plus our libcurl and mod-catalog fixes and two engine fixes. 1530 AOT, 47 LLE.
- The bsnes H/V IRQ rules are no longer optional in the toolkit (a merge dropped `snes_set_irq_hw_rules`). With them the game reached a BRK at `$00:B8E3` on the title: a handler's `CLI / WAI / REP #$30` ran the REP before the nested IRQ. Fixed in `beam_frame_driver.c` (456d714f): no instruction runs between a WAI and the IRQ that ends it. Keep that fix when merging.
- The generator now compiles the script-command table (`JSR ($9E0E,X)` at `$00:9DD9`). That exposed a second engine fault: `$00:A83F` calls a routine by PEA/RTL and goes on after it, but the target's RTS read as the whole routine's return (BRK at `$00:5552` in 8 of 101 rooms). Fixed in `cpu_dispatch_pc_from`.
- The LLE build contains compiled code too; for a run without it set `SNESRECOMP_LLE_BOUNCE=0`.
- `.local/tools/roomrun.sh` reruns one sweep room in its own folder (runs that share an exe folder share saves).
- Timing changed against 0.7.1, so frame checksums from before this release no longer match.
- `.local/tools/quickboot.sh NAME EXE [frames]` boots unpaced in 16 s and reports a BRK. Run it first after a toolkit update.
- RetroPortingToolKit main has later commits (idle fast-forward for table waits) that are not in the fork yet.

## 2026-12-27: widescreen blinking (0.8.1, issue 12)

- The raster handler at `$00:B898` does `CLI / WAI` for an H-IRQ on the same line; its nested handler `$00:B8DA` turns the display on. When the WAI ended on the exact clock of the match, the driver's sleep loops asked `snes_master_clocks_until_irq`, which skips a match at the beam's own position, and woke a line late. INIDISP was still `$80` at line 8, so row 7 stayed dark (the 4:3 blink) and `FieldPolicy()` in `src/ffmq_widescreen.c` dropped to 4:3 for two frames (the widescreen flash).
- Fixed in `beam_frame_driver.c` (`park_match`), with a case in `wai_wake_test.c`. Older than 0.8.0, and still in RetroPortingToolKit main. Keep it when merging.
- `.local/tools/ws/blink_rooms.py EXE TAG` counts single blank frames in all 101 rooms. One per room is normal: the title's fade-out.

## 2026-12-27: shared widescreen checks measured, exit wipes, PGO (branch `shared-checks-pgo`)

Scored on 207 runs (all 101 rooms walked two ways, world map, three bosses, a battle exit): every side tile against what the game itself drew in that place earlier or later in the walk, by pixels. 21:9 and 16:9, run-ahead 0 and 1. Tools: `.local/tools/ws/score/`.

- **`WsGuard` not used.** Of 37.6 million BG1 side tiles from the map data that the player had already seen (21:9), ours had 2,254 wrong, all in room `$4C`; `WsGuard` 30,174, because it checks all 224 lines and remembers what FFMQ keeps in the map behind the status bar. A copy limited to lines 8-175 had 0. But it also remembers cells our edge fill and `RoomIsolate` cover on purpose: better in `$50` (cliff edge) and part of `$4C`, worse in `$61` (a pale strip down both sides) and `$4C` (a loose piece of hedge). The guard's 23/46 percent verdict, worked out on every frame, never differed from ours.
- **`WsRegion` not used.** With "filled" meaning this level, not blank and not the commonest wall, it hid parts of room `$41` the player had just seen (136,488 wrong tiles, ours 0) and gained only in `$4C`. Rooms here wrap, touch, and are cut by level bits.
- **No fallback to VRAM.** `Provide` answers every cell, and a second map layer that fails its proof stays inside 256. BG2 is read from VRAM only where it is a resident pattern (`$1A4C` 3/4, or BGSC `$4B`): 0 wrong in 28 million. `WsShadowRequireSource` is not needed.
- **Fixed: sides lost their floor or sea while leaving a room.** During the exit wipe `FieldPolicy` read `$1A4C` live, which is already the next room's. Now `Src(0x1A4C)`, the snapshot. 356 frames in 13 rooms of the walks, now 0; the middle 256 columns are unchanged. `ZoomClampBackdrop` got the same change; the zoomed view was not walked.
- **PGO.** `CMakeLists.txt` uses `pgo/<system>-<cpu>-clang<major>.profdata` when it is there, so the Companion's build on a player's PC picks it up; not for randomizer seeds. Windows, Clang 22, trained on 48 runs (rooms, bosses, talks, menus, world map, boot), timed on seven others at widescreen off/on and run-ahead 0/1: 14% less CPU, 13% less time, faster in 63 of 63 pairs. All frames and the final WRAM were identical in 30 runs. That build was made in another folder, as on a player's PC.
- The profile is never committed. After a regen: build with `-DSNESRECOMP_PGO=GENERATE` in `build-gen`, then `.local/tools/pgo.py train` and `profile`. `package_release.py` ships a profile that matches `src/gen` and refuses an old one. No Linux profile yet.
