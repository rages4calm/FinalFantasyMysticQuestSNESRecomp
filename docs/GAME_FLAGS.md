# FFMQ (USA Rev 1) game flags and flag bits

A running reference for every flag and flag-like bit found while working on
the port. Add to it whenever a new one turns up: give the address, what sets
or reads it, and how it was verified (disassembly only, or seen at runtime).
CPU addresses are LoROM; file offset = `bank * 0x8000 + (addr - 0x8000)`.
ROM addresses are for USA Rev 1, which the port uses since 2026-12-07.
Where the first printing (1.0) differs, its address follows in brackets;
WRAM and SRAM addresses are the same in both. To translate any other 1.0
address, see docs/REV1.md.

## 1. Story / event flags (the flag array)

**Storage.** A bit array in WRAM at `$0EA8`, saved with the game (save block
offset `+0xCA`). Flag 0 is the top bit of the first byte:

    flag n  ->  byte $0EA8 + n/8,  mask 0x80 >> (n % 8)

So `$0EB0` holds flags `$40-$47`.

**Routines** (all 16-bit A = flag number; lifted to C in `src/ffmq_flags.c`):

| Routine | Address | Inner | Effect |
|---|---|---|---|
| SetGameFlag | `$00:9760` | `$974E` | `TSB` |
| ClearGameFlag | `$00:976B` | `$9754` | `TRB` |
| TestGameFlag | `$00:9776` | `$975A` | `AND`, Z clear = set |

Each one points D at `$0EA8`, then `$00:97DA` moves D to the flag's byte and
loads the mask.

**Event script.** Event opcode `23 nn` sets flag `nn` (handler `$00:AEA2`,
whose `JSL $00:9760` is at `$00:AEA9`, D = 0, script pointer `$17-$19`
already past the operand). Verified at runtime (fixes agent, 2026-12-07).

### Known flags

| Flag | Meaning | Source / verified |
|---|---|---|
| `$40`-`$46` | Pazuzu's Tower: Pazuzu is shown on 1F-7F (rooms `$53`-`$59`), one flag per floor. All seven start set (a fresh save has `$0EB0` = `$FE`); his warp clears them all and sets one. | Event script `$03:FC43`/`$FC6B` (1.0: `$03:FC94`/`$FCBC`), runtime |
| `$47` | Pazuzu's Tower 2F switch: when flipped, his next warp from 2F goes to 3F. | `$03` floor scripts, runtime |
| `$48` | 4F switch: next warp from 4F goes to 5F. | same |
| `$49` | 6F switch: meeting him on 6F starts the battle. | same |

How the Pazuzu warp chooses a floor:
1. Each floor's script (`$03:C594-C609` (1.0: `$03:C5E5-C65A`), pointer table `$03:BBA1` (1.0: `$03:BBF2`)) sets `$1500` to the candidate floors (excluding the current one).
2. It sets `$1501-$1503` to the masks used when the switches are flipped.
3. The warp script then rolls `rand(5)+1` (`05 D2 05` → `$00:B4D0`, which uses `$00:9783`).
4. It walks the bits of `$1504`, top bit first (top bit = 1F).
5. It sets the chosen floor's flag at one of `$03:FC92/FCA3/FCB4/FCC5/FCD6/FCE7` (1.0: `$03:FCE3/FCF4/FD05/FD16/FD27/FD38`).

The "Pazuzu on 6F" fix (`ffmq.fixes/pazuzu_floor6`) rewrites that flag to `$45`.

### Flag-gated tables

- **World-map location markers:** table `$07:EB44`, 5 bytes per marker:
  - byte 0: row (bit 7 set = end of table)
  - byte 1: column
  - byte 2: flag (0 = always shown; otherwise tested with `$00:9776`)
  - byte 3: tile
  - byte 4: attribute

  The 143 markers use flags `$36 $37 $3C $3D $4A $4B $54 $55 $73 $78-$7C $81-$A8`. Which location each one is has not been mapped yet.
- **Room objects (NPCs, chests, Pazuzu):** each talk/map object carries a show flag from the room object lists (`$07:AF3B` → `$07:B013`+ptr: 8 attribute bytes, then 7-byte objects). The talk sweep (`.local/sweep/talk`) sets these in its staged saves. They have not been listed per object yet.

## 2. Other WRAM flags and settings

| Address | Meaning | Source |
|---|---|---|
| `$0E9B` | Customize > MESSAGE SPEED. A battle message lasts `($0E9B & 7) * 60 + 15` frames; any new button press ends it early. Read only by `$03:AEE6` (1.0: `$03:AF37`) and the menu (`$00:C260` (1.0: `$00:C280`), `$00:C2CD` (1.0: `$00:C2ED`), `$03:9DBF`). | text agent, runtime (value 0 gave 15 frames) |
| `$015F` | Battle message countdown; the script parks at `$03:AEF7` (1.0: `$03:AF48`) each frame while it runs. | runtime |
| `$0E91` | Current room id (0 = world map). | sweeps |
| `$0E84` | Gold. | runtime |
| `$70:1FFE` (SRAM) | RNG seed, advanced by `$00:9783`, written back to save.srm every run. | `$00:9783` |
| `$DA` bit `$10`, `$DD` bit `$20` | Skip the dialogue A-press wait (`$00:E0F8-E117` (1.0: `$00:E0FD-E11C`)). | disassembly |
| `$D0` bit `$20` | The A-press wait accepts held A (`$0007`) instead of a new press. | disassembly |
| `$DD` bit `$40` | Set by script `05 EB` (window VRAM upload queued). | disassembly |

### Sound driver mailbox (`$0600-$060B`, driver D = `$0600`)

The driver is `$0D:8147`, called through `JSL $0D:8004`.

| Address | Meaning |
|---|---|
| `$0600` | Command byte, cleared on entry. Values: `$01`/`$03` are song requests, below `$70` are sound effects, `$70` and up go to `$0D:860E`, and the negative values go to `$85BA`. |
| `$0601` | Requested song id. |
| `$0605` | Song now playing; `$FF` = none. A request equal to it is ignored. |
| `$0606-$0607` | Song parameters. |
| `$0609-$060A` | Song (and its parameters) saved when a new one interrupts it, e.g. the party-join jingle `$15`. |

How a song change runs:
- At `$0D:81FC` (`STA $2141`) the driver announces the new song to the SPC.
- At `$0D:8201` (`STA $4202`) it multiplies the song id by 3 to index the song table `$0D:BDAE` (27 ids; `$00` = silence).
- Commands `$F0`/`$F1` (stop/fade) set `$0605` = `$FF` at `$0D:85D5`.

Song ids (`$00` = silence). These follow Conn's MSU-1 track map, where
track N is song id N; `$02`, `$03`, `$05`, `$06`, `$15`, `$18` and `$19` were
also seen at runtime.

| Id | Song | Id | Song |
|---|---|---|---|
| `$01` | Battle 1 | `$0E` | Phoebe's cutscene |
| `$02` | Battle 2 | `$0F` | Foresta |
| `$03` | Battle 3 | `$10` | Foresta (2) |
| `$04` | Victory | `$11` | Faeria town |
| `$05` | World map | `$12` | Windaria town |
| `$06` | Fossil Labyrinth | `$13` | Rock 'n' Roll |
| `$07` | Ice dungeon | `$14` | Rock theme |
| `$08` | Lava Dome | `$15` | Party member joins (does not loop) |
| `$09` | Pazuzu's Tower | `$16` | Party defeated |
| `$0A` | Waterfall and dungeons | `$17` | Hurry up |
| `$0B` | Middle tower | `$18` | Title screen |
| `$0C` | Doom Castle | `$19` | Ending |
| `$0D` | Forest | `$1A` | Crystal restored |

An earlier version of this table called `$02` "Boss", `$03` "Dark King" and
`$19` "Foresta"; those were wrong. MSU-1 use: `docs/MUSIC.md`.

## 3. Status bits (battler +`$21`, hero `$1021`)

Bit 0 → 7: Silence `$01`, Blind `$02`, Poison `$04`, Confusion `$08`,
Sleep `$10`, Paralysis `$20`, Stone `$40`, Doom `$80`.

- `$02:9CCA` (1.0: `$02:9CB6`) applies an attack's status mask (`$DC`, attack byte 1) and checks the target's resistance with `$9E0A` (1.0: `$9DF6`).
- The status is then set with `$9DF8` (1.0: `$9DE4`) (`TSB $21`).
- After a battle, `$00:D0FA` (1.0: `$00:D11A`) (`TRB #$F8`) keeps Silence, Blind and Poison.
- In battle, `$02:8486` refuses a spell from a silenced caster; in the field, the magic menu at `$00:C0B3` (1.0: `$00:C0D3`) does.
- In both USA printings Silence never lands: its `JSR $9DF8` (1.0: `JSR $9DE4`) at `$02:9CE8` (1.0: `$02:9CD4`) runs with A = 0. The `ffmq.fixes/silence` option corrects that.

## 4. Battler and monster flag bits

Battlers are 128-byte records: hero `$1000`, companion `$1080`, monsters
`$1100/$1180/$1200`. The battle code points D at one through the word table
`$02:8F4A` (`$02:8F2F` for the target in `$048D`).

The monster stat record (`$02:C275`, 83 x 14) is copied into the battler by
`$02:8DBC`:

| Record byte | Battler | Meaning |
|---|---|---|
| 0-1 | +`$14`, +`$16` | HP (current, max) |
| 12 | +`$56` | **Weaknesses** (element high byte). `$02:9B39` (1.0: `$02:9B25`) ANDs it with the attack's element (`$DB`) and doubles the damage on a match. |
| 13 | +`$2E` | Flag bits, meaning not fully known (below). |
| (none) | +`$2F` | `$80` if the monster id is ≥ `$42` (bosses), else 0. |

**Weakness bits (+`$56`):**
- **`$08`:** weak to the Zombie element, i.e. **undead**. These monsters have it: Skeleton, Red Bone, Skuldier, Zombie, Mummy, Ghost, Spector, Minotaur Zombie, Skullrus Rex and Flamerus Rex.
- Cure and Life are Zombie-element attacks (attack byte 0 = `$08`).

**+`$2E` bits** (record byte 13):

| Bit | Monsters |
|---|---|
| `$01` | Avizzard, Gargoyle |
| `$02` | Leech, Hot Wings, Jinn, Dullahan, Gidrah |
| `$04` | Ooze, Beholder |
| `$08` | Desert Hag, Water Hag, Freezer Crab |
| `$10` | Ghost, Spector |
| `$20` | Zombie, Mummy |
| `$40` | Mad Toad, Chimera, Gidrah |
| `$80` | Stoney Roost, Cerberus, Stheno |

- Bit `$04` makes Heal ($02:92D3), Cure with no healing ($02:9380) and Life ($02:923D) "ineffective" on the target. It is also tested at `$91C4`, `$948B`, `$A00C`, `$A01B`, `$A03E`, `$A167` and `$A823` (1.0: `$9FF8`, `$A007`, `$A02A`, `$A153`, `$A80F`).
- So bit `$04` acts like an immunity bit, not an undead bit, despite what MysticForge's Life fix assumes.

**Life (`$02:9209`) on a monster** goes "ineffective" when:
- the target's max HP has bit 15 set, or
- the target's level is above the caster's, or
- +`$2E` bit `$04` is set (USA: BNE).

Otherwise it kills. TCRF reports that the JP/EU releases kill the undead instead. The `ffmq.fixes/life_undead` option decides on +`$56` bit `$08`.

## 5. Attack-table bits (`$02:BC78`, 169 x 7)

| Byte | Meaning |
|---|---|
| 0 | Element |
| 1 | Status mask |
| 2 | Power |
| 3 | Low 6 bits = effect handler, dispatched at `$02:85ED` through `$02:A1EB` (1.0: `$02:A1D7`) |
| 5 | Targeting |

Effect handlers (byte 3): `$0B` Exit, `$0C` Life (`$9209`), `$0D` Heal (`$9291`), `$0E` Cure (`$933C`).

Targeting bits (byte 5):
- `$01` one enemy, `$02` all enemies;
- `$04` one ally, `$08` all allies;
- `$10`/`$20` used by the field menu;
- `$80` cursor opens on the enemy side.

The battle cursor reads the copy at `$04E0` (`$00:D722` (1.0: `$00:D727`)).
