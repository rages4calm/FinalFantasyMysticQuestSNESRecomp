/* The inline-table call dispatcher, lifted from bank $00 to readable C.
 *
 *   $00:97BE  TableCall: call table[A & $FF] as a near subroutine
 *
 * Callers push the table's address and JSL here (24 sites, battle code in
 * banks $02 and $0B):
 *
 *     PEA table
 *     JSL $0097BE      ; behaves like JSR (table,A) in the caller's bank
 *     ...              ; the entry's RTS lands here
 *
 * The ROM does it with stack surgery and an RTI:
 *
 *   PHP / PHB / REP #$30 / PHY
 *   Y = (A & $FF) * 2
 *   DB = the caller's bank (from the JSL frame)
 *   Y = table[Y]                        LDA ($08,S),Y
 *   the PEA slot <- the JSL return address (low 16 bits)
 *   the JSL return address <- the entry
 *   PLY / PLB / RTI                     P comes back as the caller's
 *
 * so the entry starts in the caller's bank with the caller's P, A = the
 * entry address, and a 2-byte RTS frame on the stack that returns to the
 * byte after the JSL. The PEA's two bytes are consumed.
 *
 *  The compiler cannot follow the RTI, so until now every caller of $97BE
 * was kept interpreted ("unproven callee exit"). Lifted, the analyzer takes
 * the helper's exit width from its declaration, and the callers compile.
 * Most entries return in the width they were entered with;
 * recomp/bank00.cfg declares the exceptions seen so far (exit_mx_set), and
 * the helper reports any width outside them (stderr).
 *
 * Like every lifted routine (see ffmq_hle.h), this replays the original's
 * bus accesses, stack bytes and clock, so it can be checked bit for bit.
 * The entry itself runs through the engine's paired dispatch: its compiled
 * body if there is one, the interpreter otherwise. */
#include "ffmq_hle.h"

#include <stdio.h>
#include <stdlib.h>

#define Clock FfmqClock

static RecompReturn RunRom(CpuState *cpu) {
    return interp_tier_run_call_frame(cpu, ((uint32)cpu->PB << 16) | 0x97BE,
                                      0x0097BEu, 3, NULL);
}

RecompReturn HleTableCall(CpuState *cpu) {
    cpu_mirrors_to_p(cpu);
    static int rom_only = -1;   /* FFMQ_TABLECALL_ROM=1: run the ROM bytes (A/B check) */
    if (rom_only < 0) { const char *e = getenv("FFMQ_TABLECALL_ROM"); rom_only = e && e[0] == '1'; }
    if (cpu->emulation || rom_only)
        return RunRom(cpu);
    const uint8 p = cpu->P;
    const uint8 entry_m = cpu->m_flag & 1, entry_x = cpu->x_flag & 1;

    Clock(cpu, 0x97BE, 3, 1, 6);                 /* PHP */
    FfmqPush8(cpu, p);
    Clock(cpu, 0x97BF, 3, 1, 6);                 /* PHB */
    FfmqPush8(cpu, cpu->DB);
    const uint8 db = cpu->DB;
    Clock(cpu, 0x97C0, 3, 2, 6);                 /* REP #$30 */
    Clock(cpu, 0x97C2, 4, 1, 6);                 /* PHY (16-bit) */
    const uint16 y = cpu->Y;
    FfmqPush16(cpu, y);
    Clock(cpu, 0x97C3, 3, 3, 0);                 /* AND #$00FF */
    Clock(cpu, 0x97C6, 2, 1, 6);                 /* ASL A */
    Clock(cpu, 0x97C7, 2, 1, 6);                 /* TAY */
    const uint16 index = (uint16)((cpu->A & 0xFF) << 1);

    /* Stack now: S+1,2 = Y; S+3 = DB; S+4 = P; S+5..7 = JSL return
     * (lo, hi, bank); S+8,9 = the PEA'd table address. */
    Clock(cpu, 0x97C8, 5, 2, 6);                 /* LDA $06,S */
    const uint16 hi_bank = cpu_read16_paced(cpu, 0x00, (uint16)(cpu->S + 6));
    Clock(cpu, 0x97CA, 4, 1, 6);                 /* PHA */
    FfmqPush16(cpu, hi_bank);
    Clock(cpu, 0x97CB, 4, 1, 12);                /* PLB; PLB */
    (void)FfmqPull8(cpu);
    Clock(cpu, 0x97CC, 4, 1, 12);
    const uint8 bank = FfmqPull8(cpu);
    cpu->DB = bank;

    Clock(cpu, 0x97CD, 8, 2, 12);                /* LDA ($08,S),Y */
    const uint16 table = cpu_read16_paced(cpu, 0x00, (uint16)(cpu->S + 8));
    const uint32 at = (((uint32)bank << 16) | table) + index;
    const uint16 entry = cpu_read16_paced(cpu, (uint8)(at >> 16), (uint16)at);
    Clock(cpu, 0x97CF, 2, 1, 6);                 /* TAY */
    Clock(cpu, 0x97D0, 5, 2, 6);                 /* LDA $05,S */
    const uint16 ret = cpu_read16_paced(cpu, 0x00, (uint16)(cpu->S + 5));
    Clock(cpu, 0x97D2, 5, 2, 6);                 /* STA $08,S */
    cpu_write16_paced(cpu, 0x00, (uint16)(cpu->S + 8), ret);
    Clock(cpu, 0x97D4, 2, 1, 6);                 /* TYA */
    Clock(cpu, 0x97D5, 5, 2, 6);                 /* STA $05,S */
    cpu_write16_paced(cpu, 0x00, (uint16)(cpu->S + 5), entry);
    Clock(cpu, 0x97D7, 5, 1, 12);                /* PLY */
    cpu->Y = FfmqPull16(cpu);
    Clock(cpu, 0x97D8, 4, 1, 12);                /* PLB */
    cpu->DB = FfmqPull8(cpu);
    (void)db;

    Clock(cpu, 0x97D9, 7, 1, 12);                /* RTI (native) */
    cpu->P = FfmqPull8(cpu);
    const uint16 pc = FfmqPull16(cpu);
    cpu->PB = FfmqPull8(cpu);
    cpu->A = entry;                              /* TYA ran with M=0 */
    cpu_p_to_mirrors(cpu);

    /* The entry consumes the 2-byte frame now on top (the old PEA slot). */
    const uint32 target = ((uint32)cpu->PB << 16) | pc;
    RecompReturn r = cpu_dispatch_call_pc_pushed(cpu, target, 0x0097D9u, 2, NULL);

    /* recomp/bank00.cfg declares the exit widths the analyzer compiles each
     * caller's continuation for: the entry width, and M1X0 after M1X1. */
    const uint8 exit_m = cpu->m_flag & 1, exit_x = cpu->x_flag & 1;
    const int declared = (exit_m == entry_m && exit_x == entry_x) ||
                         (entry_m && entry_x && exit_m && !exit_x);
    if (r == RECOMP_RETURN_NORMAL && !declared) {
        static int reported;
        if (reported++ < 32)
            fprintf(stderr, "[ffmq] TableCall entry %06X returned M%uX%u, entered M%uX%u\n",
                    (unsigned)target, cpu->m_flag & 1, cpu->x_flag & 1, entry_m, entry_x);
    }
    /* The entry's RTS is the caller's return (its frame replaced the JSL's),
     * so a skip count it returns applies to the caller as it stands. */
    return r;
}
