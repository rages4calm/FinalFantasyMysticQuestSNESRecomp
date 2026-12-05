/* Game flags, lifted from bank $00 to readable C.
 *
 * FFMQ keeps its story/event flags as a bit array at $0EA8, flag 0 in the
 * top bit of the first byte:
 *
 *   flag n  ->  byte $0EA8 + n/8,  mask 0x80 >> (n % 8)
 *
 * Three ROM routines read and write it. Each points D at $0EA8, then calls
 * a shared helper at $00:97DA that moves D to the flag's byte and loads the
 * mask, and finishes with one instruction on direct page $00:
 *
 *   $00:9760  SetGameFlag    TSB $00   (via $974E)
 *   $00:976B  ClearGameFlag  TRB $00   (via $9754)
 *   $00:9776  TestGameFlag   AND $00   (via $975A)
 *
 * Like every lifted routine (see ffmq_hle.h), these replay the original's
 * stack traffic and clock exactly, so they can be checked bit for bit
 * against the plain build and the per-frame oracle.
 *
 * Not hooked up yet: the hle_func lines in recomp/bank00.cfg are parked
 * because of the timing limit in ffmq_hle.h (these run about 230,000 times
 * in the TAS run, so a deadline lands inside one often enough to drift). */
#include "ffmq_hle.h"

enum { kGameFlags = 0x0EA8 };

/* PHD; PEA $0EA8; PLD at `pc`: point D at the flag array. Returns P as PLD
 * leaves it (N/Z from $0EA8: both clear). */
static uint8 EnterFlagPage(CpuState *cpu, uint16 pc) {
    FfmqClock(cpu, pc, 4, 1, 6);
    FfmqPush16(cpu, cpu->D);
    FfmqClock(cpu, (uint16)(pc + 1), 5, 3, 0);
    FfmqPush16(cpu, kGameFlags);
    FfmqClock(cpu, (uint16)(pc + 4), 5, 1, 12);
    cpu->D = FfmqPull16(cpu);
    return (uint8)(cpu->P & ~0x82);
}

/* JSL to the inner routine (`jsl_pc`, returning to jsl_pc + 3), whose first
 * instruction JSRs $97DA. */
static void CallInner(CpuState *cpu, uint16 jsl_pc, uint16 inner_pc) {
    const uint16 ret = (uint16)(jsl_pc + 3);
    FfmqClock(cpu, jsl_pc, 8, 4, 6);
    FfmqPush8(cpu, cpu->PB);
    FfmqPush8(cpu, (uint8)(ret >> 8));
    FfmqPush8(cpu, (uint8)ret);
    const uint16 jsr_ret = (uint16)(inner_pc + 2);
    FfmqClock(cpu, inner_pc, 6, 3, 6);
    FfmqPush8(cpu, (uint8)(jsr_ret >> 8));
    FfmqPush8(cpu, (uint8)jsr_ret);
}

/* $00:97DA: D += n / 8 and return the mask 0x80 >> (n % 8). `p` is the P
 * it pushes and pulls back; `wide` is the accumulator width (M=0), which
 * only changes how the mask is loaded. */
static uint16 FlagByteAndMask(CpuState *cpu, uint8 p, uint8 n, int wide) {
    FfmqClock(cpu, 0x97DA, 3, 1, 6);           /* PHP */
    FfmqPush8(cpu, p);
    FfmqClock(cpu, 0x97DB, 3, 2, 6);           /* REP #$30 */
    FfmqClock(cpu, 0x97DD, 3, 3, 0);           /* AND #$00FF */
    FfmqClock(cpu, 0x97E0, 4, 1, 6);           /* PHA */
    FfmqPush16(cpu, n);
    FfmqClock(cpu, 0x97E1, 2, 1, 6);           /* LSR x3 */
    FfmqClock(cpu, 0x97E2, 2, 1, 6);
    FfmqClock(cpu, 0x97E3, 2, 1, 6);
    FfmqClock(cpu, 0x97E4, 4, 1, 6);           /* PHD */
    FfmqPush16(cpu, cpu->D);
    FfmqClock(cpu, 0x97E5, 2, 1, 6);           /* CLC */
    FfmqClock(cpu, 0x97E6, 5, 2, 6);           /* ADC $01,S */
    const uint16 base = cpu_read16_paced(cpu, 0x00, (uint16)(cpu->S + 1));
    FfmqClock(cpu, 0x97E8, 2, 1, 6);           /* TCD */
    cpu->D = (uint16)(base + (n >> 3));
    FfmqClock(cpu, 0x97E9, 5, 1, 12);          /* PLA; PLA */
    (void)FfmqPull16(cpu);
    FfmqClock(cpu, 0x97EA, 5, 1, 12);
    (void)FfmqPull16(cpu);
    FfmqClock(cpu, 0x97EB, 3, 3, 0);           /* AND #7; EOR #7 */
    FfmqClock(cpu, 0x97EE, 3, 3, 0);
    FfmqClock(cpu, 0x97F1, 4, 1, 12);          /* PLP */
    (void)FfmqPull8(cpu);

    /* mask = table $00:97FB[(7 - n % 8) * 2], i.e. 0x80 >> (n % 8) */
    FfmqClock(cpu, 0x97F2, 4, 1, 6);           /* PHX */
    FfmqPush16(cpu, cpu->X);
    FfmqClock(cpu, 0x97F3, 2, 1, 6);           /* ASL; TAX */
    FfmqClock(cpu, 0x97F4, 2, 1, 6);
    const uint16 at = (uint16)(0x97FB + (7 - (n & 7)) * 2);
    uint16 mask;
    if (wide) {                                /* LDA $0097FB,X */
        FfmqClock(cpu, 0x97F5, 6, 4, 0);
        mask = cpu_read16_paced(cpu, 0x00, at);
    } else {
        FfmqClock(cpu, 0x97F5, 5, 4, 0);
        mask = cpu_read8_paced(cpu, 0x00, at);
    }
    FfmqClock(cpu, 0x97F9, 5, 1, 12);          /* PLX */
    (void)FfmqPull16(cpu);
    FfmqClock(cpu, 0x97FA, 6, 1, 18);          /* RTS */
    (void)FfmqPull8(cpu);
    (void)FfmqPull8(cpu);
    return mask;
}

/* The direct-page operand is $00 of the moved page: one extra cycle when
 * D's low byte is not zero, as on hardware. */
static void DirectPagePenalty(CpuState *cpu) {
    if (cpu->D & 0xFF) { cpu->cycles += 1; cpu_add_aot_master_cycles(cpu, 6); }
}

static void Rtl(CpuState *cpu, uint16 pc) {
    FfmqClock(cpu, pc, 6, 1, 12);
    (void)FfmqPull8(cpu);
    (void)FfmqPull8(cpu);
    (void)FfmqPull8(cpu);
}

static RecompReturn RunRom(CpuState *cpu, uint16 pc) {
    return interp_tier_run_call_frame(cpu, ((uint32)cpu->PB << 16) | pc,
                                      (uint32)pc, 3, NULL);
}

/* Only X=0, native, binary mode has been seen (decimal mode would also
 * change the index sum): anything else runs the ROM. */
static int Supported(CpuState *cpu) {
    cpu_mirrors_to_p(cpu);
    return !cpu->x_flag && !cpu->emulation && !(cpu->P & 0x08);
}

/* $00:9776  TestGameFlag: is flag A set?
 *
 *   A = flags[A / 8] & (0x80 >> (A % 8))      (B = 0)
 *   Z set if the flag is clear, N = bit 7 of A, C cleared
 *
 * X, Y, D and DB are preserved; V and the other P bits come back as they
 * went in. Entered with JSL from all over the game (about 230,000 times in
 * the TAS run), always M=1 X=0. */
RecompReturn HleTestGameFlag(CpuState *cpu) {
    if (!Supported(cpu) || !cpu->m_flag) return RunRom(cpu, 0x9776);
    const uint8 n = (uint8)cpu->A;

    const uint8 p = EnterFlagPage(cpu, 0x9776);
    CallInner(cpu, 0x977B, 0x975A);
    const uint16 mask = FlagByteAndMask(cpu, p, n, 0);

    FfmqClock(cpu, 0x975D, 3, 2, 0);           /* AND $00 */
    DirectPagePenalty(cpu);
    const uint8 result = (uint8)(cpu_read8_paced(cpu, 0x00, cpu->D) & mask);
    Rtl(cpu, 0x975F);

    FfmqClock(cpu, 0x977F, 5, 1, 12);          /* PLD */
    cpu->D = FfmqPull16(cpu);
    FfmqClock(cpu, 0x9780, 2, 1, 6);           /* INC; DEC: N/Z from A */
    FfmqClock(cpu, 0x9781, 2, 1, 6);
    Rtl(cpu, 0x9782);

    cpu->A = result; /* the 16-bit AND #$00FF inside left B = 0 */
    cpu->P = (uint8)((p & ~0x83) | (result ? 0 : 0x02) | (result & 0x80));
    cpu_p_to_mirrors(cpu);
    return RECOMP_RETURN_NORMAL;
}

/* Set (TSB) or clear (TRB) flag A. `pc` is the outer entry; the inner
 * routine sits at `inner` and its TSB/TRB at inner + 3.
 *
 *   flags[A / 8] |= mask   or   &= ~mask      (mask = 0x80 >> (A % 8))
 *   A = mask (B = 0), C cleared, N/Z from the caller's D (the final PLD)
 *
 * With a 16-bit accumulator the TSB/TRB covers two bytes; the mask's high
 * byte is 0, so the second byte is rewritten unchanged, as on hardware. */
static RecompReturn ChangeGameFlag(CpuState *cpu, uint16 pc, uint16 inner, int set) {
    if (!Supported(cpu)) return RunRom(cpu, pc);
    const uint8 n = (uint8)cpu->A;
    const int wide = !cpu->m_flag;

    const uint8 p = EnterFlagPage(cpu, pc);
    CallInner(cpu, (uint16)(pc + 5), inner);
    const uint16 mask = FlagByteAndMask(cpu, p, n, wide);

    FfmqClock(cpu, (uint16)(inner + 3), wide ? 7 : 5, 2, 6);  /* TSB/TRB $00 */
    DirectPagePenalty(cpu);
    if (wide) {
        const uint16 v = cpu_read16_paced(cpu, 0x00, cpu->D);
        cpu_write16_paced(cpu, 0x00, cpu->D, set ? (uint16)(v | mask) : (uint16)(v & ~mask));
    } else {
        const uint8 v = cpu_read8_paced(cpu, 0x00, cpu->D);
        cpu_write8_paced(cpu, 0x00, cpu->D, set ? (uint8)(v | mask) : (uint8)(v & ~mask));
    }
    Rtl(cpu, (uint16)(inner + 5));

    FfmqClock(cpu, (uint16)(pc + 9), 5, 1, 12);                /* PLD */
    cpu->D = FfmqPull16(cpu);
    Rtl(cpu, (uint16)(pc + 10));

    cpu->A = mask;
    cpu->P = (uint8)((p & ~0x83) | (cpu->D ? 0 : 0x02) | ((cpu->D >> 8) & 0x80));
    cpu_p_to_mirrors(cpu);
    return RECOMP_RETURN_NORMAL;
}

/* $00:9760  SetGameFlag: set flag A. */
RecompReturn HleSetGameFlag(CpuState *cpu) { return ChangeGameFlag(cpu, 0x9760, 0x974E, 1); }

/* $00:976B  ClearGameFlag: clear flag A. */
RecompReturn HleClearGameFlag(CpuState *cpu) { return ChangeGameFlag(cpu, 0x976B, 0x9754, 0); }
