# USA 1.0 and USA Rev 1

Final Fantasy Mystic Quest had two USA printings. The port was built on the
first (1.0) until 2026-12-07 and runs on the second (Rev 1, also called Rev A
or v1.1) from then on, because Rev 1 is the only dump RetroAchievements links
(game 909).

| | USA 1.0 | USA Rev 1 |
|---|---|---|
| No-Intro name | Final Fantasy - Mystic Quest (USA) | Final Fantasy - Mystic Quest (USA) (Rev 1) |
| Header version byte (`$FFDB`) | `$00` | `$01` |
| CRC32 | `6b19a2c6` | `2c52c792` |
| MD5 | `da08f0559fade06f37d5fdf1b6a6d92e` | `f7faeae5a847c098d677070920769ca2` |
| SHA-256 | `6151389f…bc92077f255` | `f71817f5…77b6b062dd0d4058ecd289f64af1b7a1d05` |

`rom_identity.txt` holds the full digests the build checks. A Rev 1 build
names a 1.0 ROM as such and asks for the right file.

## What Nintendo changed

About 25 runs of bytes differ. Everything else is the same code at a new
address.

- **Falls Basin music freeze.** Song `$0A` (waterfalls and dungeons) had a
  stray loop-end byte in its fifth channel (`$0F:B44E` in 1.0); Rev 1 removes
  it. Song `$01` (battle 1) gains the end byte its eighth channel was missing.
  The song pointers at `$0D:BDB4-BDCC` move by one byte to match. This is the
  "music trails off, then the game freezes" bug in Falls Basin, the Mine and
  Spencer's Place.
- **Diagnostic screen removed.** 1.0 showed a CPU/PPU1/PPU2 version screen
  on pause + Start + Select. Rev 1 rewrites `$00:BDC2-BEA0` without it, so
  the rest of bank `$00` moves up.
- `$01:8177`: `STA $9400` becomes `STA $7F9400` (one byte longer). In 1.0 the
  write was lost; in Rev 1 `$7F:9400-9401` get `$FF`.
- `$02:99A7`: extra checks in battle code before `ASL $4E`.
- `$00:D3A1`: post-battle status handling changed.
- `$00:BCC7`: `INC` becomes `DEC`. `$06:BC7B`: `$13` becomes `$3A`.
- Bank `$03`: event-script edits, which move later scripts.

WRAM and SRAM layouts are identical, so saves work in both.

## Translating a 1.0 address

Notes, commits and HANDOFF entries written before 2026-12-07 use 1.0
addresses. Add the shift for the range the address falls in (1.0 address on
the left):

| Bank | 1.0 range | Shift |
|---|---|---|
| `$00` | `8000-BDC1` | 0 |
| `$00` | `BE02-BEA0` | −29 (`$1D`) |
| `$00` | `BEA1-D3C1` | −32 (`$20`) |
| `$00` | `D3C6-FE59` | −5 |
| `$01` | `8000-8176` | 0 |
| `$01` | `817A-FFFF` | +1 |
| `$02` | `8000-99A6` | 0 |
| `$02` | `99AE-BA5F` | +20 (`$14`) |
| `$02` | `BBF5-FFFF` | 0 |
| `$03` | `8000-8510` | 0 |
| `$03` | `8511-8535` | +37 (`$25`) |
| `$03` | `8553-AD6D` | 0 |
| `$03` | `ADD0-FFBF` | −81 (`$51`) |
| `$0F` | `8000-8B67` | 0 |
| `$0F` | `8B7B-B43E` | +1 |
| `$0F` | `B450-FFFF` | 0 |
| others | all | 0 |

The gaps between ranges are the changed bytes themselves; an address there
has no Rev 1 equivalent and needs reading both disassemblies. The ranges were
found by matching unique 12-byte runs between the two ROMs, and every moved
symbol, hook and directive was then checked byte for byte at its new address
(operands that point into a moved range are allowed to differ by that
range's shift).

## How the port was moved

- `recomp/symbols.toml`: 546 of 1,131 function addresses moved, names kept.
- `recomp/bank*.cfg`: the hand-written lines below each generated block
  (dispatch tables, `ram_routine` payloads, `mod_hook`s and their
  `expect_bytes`) were retargeted; `expect_bytes` now hold Rev 1's bytes.
- C constants that name ROM addresses: `src/ffmq_field.c` (WalkDelta,
  `$01:8C84`), `src/ffmq_widescreen.c` (object and world-map hooks),
  `src/ffmq_qol.c` (Silence hook `$02:9CE8`, Pazuzu warp sites
  `$03:FC94-FCE9`, battle-message script `$03:AEE9`), `src/game_rtl.c`.
  Hooks in unmoved code kept their addresses.
- `rom_identity.txt`, `.recomp.json`, README and the three mod manifests name
  the Rev 1 dump. `src/main.c` lists both printings so a 1.0 ROM is named
  rather than called unknown.

Checked before the move was accepted: boot to the title and past it at
run-ahead 0 and 1; Continue from a real save matched the 1.0 build except
for moved code pointers, return addresses, script pointers and Nintendo's
`$7F:9400` fix; all eight QoL features armed; MSU-1 tracks play; and the
full gate (bosses, rooms, talk points, bsnes stills, widescreen frames).
