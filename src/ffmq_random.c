/* The random number generator, lifted from bank $00 to readable C.
 *
 *   $00:9783  Random: $00A9 = next random byte, scaled to [0, $00A8)
 *
 * Callers put a range in $00A8 and JSL here (49 call sites, mostly battle
 * code in bank $02). The seed is a 16-bit word in SRAM at $70:1FFE:
 *
 *   seed = seed * 5 + $3711 + [$0E96] (+ the carries of that sum)
 *   $00A9 = (seed >> 8) % range        (range 0: just seed >> 8)
 *
 * There is no CLC: the carry from the two shifts feeds the first add, and
 * each add's carry feeds the next, so they are kept below. The modulo is done
 * on the CPU's hardware divider ($4204/$4205 dividend, $4206 divisor,
 * $4216 remainder) through the helper at $00:9726, whose two XBAs wait out
 * the divide. Those registers and $0E96 are addressed through DB, as in the
 * ROM.
 *
 * A, X, Y, D and P come back exactly as they went in (PHP/PHD/PHA ...
 * PLA/PLD/PLP); only $70:1FFE, $00A9, the divider and the stack change.
 *
 * Like every lifted routine (see ffmq_hle.h), this replays the original's
 * bus accesses, stack bytes and clock, so it can be checked bit for bit; its
 * hle_func line carries max_master because battles call it often. */
#include "ffmq_hle.h"

#define Clock FfmqClock

enum { kSeedBank = 0x70, kSeed = 0x1FFE, kFrameSalt = 0x0E96, kDirectPage = 0x005E };

/* N and Z for a result of `bits` width, into P. */
static uint8 NZ(uint8 p, uint16 v, int bits) {
    const uint16 sign = bits == 16 ? 0x8000 : 0x80;
    const uint16 mask = bits == 16 ? 0xFFFF : 0xFF;
    return (uint8)((p & ~0x82) | ((v & mask) ? 0 : 0x02) | ((v & sign) ? 0x80 : 0));
}

/* 16-bit binary ADC: returns the sum, updates C, V, N, Z in *p. */
static uint16 Adc16(uint8 *p, uint16 a, uint16 b) {
    const uint32 t = (uint32)a + b + (*p & 0x01);
    const uint16 r = (uint16)t;
    uint8 q = (uint8)(*p & ~0x41);
    if (t & 0x10000) q |= 0x01;
    if (~(a ^ b) & (a ^ r) & 0x8000) q |= 0x40;
    *p = NZ(q, r, 16);
    return r;
}

/* 16-bit ASL: updates C, N, Z. */
static uint16 Asl16(uint8 *p, uint16 a) {
    const uint16 r = (uint16)(a << 1);
    *p = NZ((uint8)((*p & ~0x01) | (a >> 15)), r, 16);
    return r;
}

static void DirectPagePenalty(CpuState *cpu) {
    if (cpu->D & 0xFF) { cpu->cycles += 1; cpu_add_aot_master_cycles(cpu, 6); }
}

RecompReturn HleRandom(CpuState *cpu) {
    cpu_mirrors_to_p(cpu);
    if (cpu->emulation || (cpu->P & 0x08)) /* never seen; decimal would change the adds */
        return interp_tier_run_call_frame(cpu, ((uint32)cpu->PB << 16) | 0x9783,
                                          0x9783u, 3, NULL);
    const uint8 entry_p = cpu->P;
    const uint16 entry_a = cpu->A, entry_d = cpu->D;
    const uint8 db = cpu->DB;
    uint8 p = entry_p;

    Clock(cpu, 0x9783, 3, 1, 6);               /* PHP */
    FfmqPush8(cpu, entry_p);
    Clock(cpu, 0x9784, 4, 1, 6);               /* PHD */
    FfmqPush16(cpu, entry_d);
    Clock(cpu, 0x9785, 3, 2, 6);               /* REP #$30 */
    p &= (uint8)~0x30;
    Clock(cpu, 0x9787, 4, 1, 6);               /* PHA */
    FfmqPush16(cpu, entry_a);
    Clock(cpu, 0x9788, 3, 3, 0);               /* LDA #$005E; TCD */
    Clock(cpu, 0x978B, 2, 1, 6);
    cpu->D = kDirectPage;
    p = NZ(p, kDirectPage, 16);

    /* seed = seed * 5 + $3711 + [$0E96], carries chained */
    Clock(cpu, 0x978C, 6, 4, 0);               /* LDA $701FFE */
    const uint16 seed = cpu_read16_paced(cpu, kSeedBank, kSeed);
    p = NZ(p, seed, 16);
    Clock(cpu, 0x9790, 2, 1, 6);               /* ASL; ASL */
    uint16 a = Asl16(&p, seed);
    Clock(cpu, 0x9791, 2, 1, 6);
    a = Asl16(&p, a);
    Clock(cpu, 0x9792, 6, 4, 0);               /* ADC $701FFE */
    a = Adc16(&p, a, cpu_read16_paced(cpu, kSeedBank, kSeed));
    Clock(cpu, 0x9796, 3, 3, 0);               /* ADC #$3711 */
    a = Adc16(&p, a, 0x3711);
    Clock(cpu, 0x9799, 5, 3, 0);               /* ADC $0E96 */
    a = Adc16(&p, a, cpu_read16_paced(cpu, db, kFrameSalt));
    Clock(cpu, 0x979C, 6, 4, 0);               /* STA $701FFE */
    cpu_write16_paced(cpu, kSeedBank, kSeed, a);

    /* $00A9 = seed >> 8; start the divide of it by the range */
    Clock(cpu, 0x97A0, 3, 2, 6);               /* SEP #$20 */
    p |= 0x20;
    Clock(cpu, 0x97A2, 3, 1, 12);              /* XBA */
    const uint8 hi = (uint8)(a >> 8);
    p = NZ(p, hi, 8);
    Clock(cpu, 0x97A3, 3, 2, 0);               /* STA $4B */
    DirectPagePenalty(cpu);
    cpu_write8_paced(cpu, 0x00, (uint16)(cpu->D + 0x4B), hi);
    Clock(cpu, 0x97A5, 4, 3, 0);               /* STA $4204; STZ $4205 */
    cpu_write8_paced(cpu, db, 0x4204, hi);
    Clock(cpu, 0x97A8, 4, 3, 0);
    cpu_write8_paced(cpu, db, 0x4205, 0);
    Clock(cpu, 0x97AB, 3, 2, 0);               /* LDA $4A: the range */
    DirectPagePenalty(cpu);
    const uint8 range = cpu_read8_paced(cpu, 0x00, (uint16)(cpu->D + 0x4A));
    p = NZ(p, range, 8);
    Clock(cpu, 0x97AD, 2, 2, 0);               /* BEQ $97B8 */
    if (range == 0) {
        cpu->cycles += 1; cpu_add_aot_master_cycles(cpu, 6);
    } else {
        /* JSL $009726: PHP; SEP #$20; STA $4206; XBA; XBA; PLP; RTL */
        Clock(cpu, 0x97AF, 8, 4, 6);
        FfmqPush8(cpu, cpu->PB);
        FfmqPush8(cpu, 0x97);
        FfmqPush8(cpu, 0xB2);
        Clock(cpu, 0x9726, 3, 1, 6);
        FfmqPush8(cpu, p);
        Clock(cpu, 0x9727, 3, 2, 6);
        Clock(cpu, 0x9729, 4, 3, 0);
        cpu_write8_paced(cpu, db, 0x4206, range);
        Clock(cpu, 0x972C, 3, 1, 12);
        Clock(cpu, 0x972D, 3, 1, 12);
        Clock(cpu, 0x972E, 4, 1, 12);
        (void)FfmqPull8(cpu);
        Clock(cpu, 0x972F, 6, 1, 12);
        (void)FfmqPull8(cpu);
        (void)FfmqPull8(cpu);
        (void)FfmqPull8(cpu);

        Clock(cpu, 0x97B3, 4, 3, 0);           /* LDA $4216: the remainder */
        const uint8 rem = cpu_read8_paced(cpu, db, 0x4216);
        Clock(cpu, 0x97B6, 3, 2, 0);           /* STA $4B */
        DirectPagePenalty(cpu);
        cpu_write8_paced(cpu, 0x00, (uint16)(cpu->D + 0x4B), rem);
    }

    Clock(cpu, 0x97B8, 3, 2, 6);               /* REP #$30; PLA; PLD; PLP; RTL */
    Clock(cpu, 0x97BA, 5, 1, 12);
    (void)FfmqPull16(cpu);
    Clock(cpu, 0x97BB, 5, 1, 12);
    (void)FfmqPull16(cpu);
    Clock(cpu, 0x97BC, 4, 1, 12);
    (void)FfmqPull8(cpu);
    Clock(cpu, 0x97BD, 6, 1, 12);
    (void)FfmqPull8(cpu);
    (void)FfmqPull8(cpu);
    (void)FfmqPull8(cpu);

    cpu->A = entry_a;
    cpu->D = entry_d;
    cpu->P = entry_p;
    cpu_p_to_mirrors(cpu);
    return RECOMP_RETURN_NORMAL;
}
