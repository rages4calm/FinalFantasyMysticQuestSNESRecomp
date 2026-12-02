# Handoff: boot status (2026-12-02)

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

## Oracle data

`../.local` (outside this repo) holds the bsnes v115 oracle, the 15-minute
`tas_explore` output (landings, edges, RAM code, codemap) and the converter
scripts.
