/* Battle: point D at a combatant's record, lifted from bank $02 to C.
 *
 *   $02:8F22  SelectCombatantA: D = record of the combatant in slot [$048B]
 *   $02:8F2F  SelectCombatantB: D = record of the combatant in slot [$048D]
 *
 * Battle code keeps one $80-byte record per combatant and works on it through
 * direct page. These two entry points (128 JSR call sites in bank $02) load a
 * slot number and look its record up in the word table at $02:8F4A:
 *
 *   slot 0..4  ->  $1000, $1080, $1100, $1180, $1200
 *
 * The ROM shares one tail: ASL the slot, TAX with an 8-bit X (so the index
 * is (slot * 2) & $FF), LDA $8F4A,X, then PHA/PLD into D. The slot and the
 * table are read through DB, as in the ROM.
 *
 * X, Y and P come back as they went in (PHX/PHY/PHP ... PLP/PLY/PLX). A is
 * pushed and pulled with an 8-bit accumulator, so only its low byte is
 * restored: B is left holding the high byte of the new D, as on hardware.
 *
 * Like every lifted routine (see ffmq_hle.h), this replays the original's
 * bus accesses, stack bytes and clock, so it can be checked bit for bit; its
 * hle_func lines carry max_master because battles call it constantly. */
#include "ffmq_hle.h"

#define Clock FfmqClock

enum { kRecordTable = 0x8F4A };

static RecompReturn SelectCombatant(CpuState *cpu, uint16 pc, uint16 slot_addr) {
    cpu_mirrors_to_p(cpu);
    if (cpu->emulation || !cpu->m_flag || cpu->x_flag) /* callers are all M=1 X=0 */
        return interp_tier_run_call_frame(cpu, ((uint32)cpu->PB << 16) | pc,
                                          (uint32)pc, 2, NULL);
    const uint8 entry_p = cpu->P;
    const uint16 entry_a = cpu->A;
    const uint8 db = cpu->DB;

    Clock(cpu, pc, 3, 1, 6);                           /* PHA (8-bit) */
    FfmqPush8(cpu, (uint8)entry_a);
    Clock(cpu, (uint16)(pc + 1), 4, 1, 6);             /* PHX */
    FfmqPush16(cpu, cpu->X);
    Clock(cpu, (uint16)(pc + 2), 4, 1, 6);             /* PHY */
    FfmqPush16(cpu, cpu->Y);
    Clock(cpu, (uint16)(pc + 3), 3, 1, 6);             /* PHP */
    FfmqPush8(cpu, entry_p);
    Clock(cpu, (uint16)(pc + 4), 3, 2, 6);             /* SEP #$20 */
    Clock(cpu, (uint16)(pc + 6), 3, 2, 6);             /* REP #$10 */
    Clock(cpu, (uint16)(pc + 8), 4, 3, 0);             /* LDA slot */
    const uint8 slot = cpu_read8_paced(cpu, db, slot_addr);
    if (pc == 0x8F22)
        Clock(cpu, 0x8F2D, 3, 2, 6);                   /* BRA $8F3A */

    Clock(cpu, 0x8F3A, 2, 1, 6);                       /* ASL */
    Clock(cpu, 0x8F3B, 3, 2, 6);                       /* REP #$20 */
    Clock(cpu, 0x8F3D, 3, 2, 6);                       /* SEP #$10 */
    Clock(cpu, 0x8F3F, 2, 1, 6);                       /* TAX */
    const uint8 index = (uint8)(slot << 1);
    const uint16 at = (uint16)(kRecordTable + index);
    const int cross = (at & 0xFF00) != (kRecordTable & 0xFF00);
    Clock(cpu, 0x8F40, cross ? 6 : 5, 3, cross ? 6 : 0); /* LDA $8F4A,X */
    const uint16 record = cpu_read16_paced(cpu, db, at);
    Clock(cpu, 0x8F43, 4, 1, 6);                       /* PHA (16-bit) */
    FfmqPush16(cpu, record);
    Clock(cpu, 0x8F44, 5, 1, 12);                      /* PLD */
    cpu->D = FfmqPull16(cpu);
    Clock(cpu, 0x8F45, 4, 1, 12);                      /* PLP */
    (void)FfmqPull8(cpu);
    Clock(cpu, 0x8F46, 5, 1, 12);                      /* PLY */
    (void)FfmqPull16(cpu);
    Clock(cpu, 0x8F47, 5, 1, 12);                      /* PLX */
    (void)FfmqPull16(cpu);
    Clock(cpu, 0x8F48, 4, 1, 12);                      /* PLA (8-bit) */
    (void)FfmqPull8(cpu);
    Clock(cpu, 0x8F49, 6, 1, 18);                      /* RTS */
    (void)FfmqPull8(cpu);
    (void)FfmqPull8(cpu);

    cpu->A = (uint16)((record & 0xFF00) | (entry_a & 0x00FF));
    cpu->P = entry_p;   /* X and Y were never changed in the CPU state */
    cpu_p_to_mirrors(cpu);
    return RECOMP_RETURN_NORMAL;
}

/* $02:8F22  SelectCombatantA: D = record of the combatant in slot [$048B]. */
RecompReturn HleSelectCombatantA(CpuState *cpu) { return SelectCombatant(cpu, 0x8F22, 0x048B); }

/* $02:8F2F  SelectCombatantB: D = record of the combatant in slot [$048D]. */
RecompReturn HleSelectCombatantB(CpuState *cpu) { return SelectCombatant(cpu, 0x8F2F, 0x048D); }
