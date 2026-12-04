/* Field movement, lifted from bank $01 to readable C.
 *
 * Each helper replaces one guest routine through an `hle_func` line in
 * recomp/bank01.cfg (see snesrecomp/docs/HLE_FUNC.md). The goal is code a
 * person can read and change; the rule is that, until a change is wanted on
 * purpose, it leaves exactly the guest state the ROM routine leaves:
 * registers, flags, RAM, PPU registers, stack bytes and clock. Each
 * instruction of the original is charged in order with the same bus and
 * clock calls the generated code makes, so the per-frame oracle can compare
 * it bit for bit.
 *
 * Field RAM used here:
 *   $1928  walk speed, pixels per frame (1 normally; scripts use 2, 4, 8)
 *   $19D7  facing: 0 up, 1 right, 2 down, 3 left
 *   $1908  this frame's X delta (16-bit, signed)
 *   $190A  this frame's Y delta (16-bit, signed) */
#include "cpu_state.h"

/* One instruction's clock: `fetch` opcode/operand bytes at `pc`, each costing
 * its region speed, plus `internal` master clocks. Matches the generated
 * region-paced code (cpu_aot_insn_begin, then cycles, then master). */
static void Clock(CpuState *cpu, uint16 pc, int cycles, int fetch, int internal) {
    uint64 master = (uint64)internal;
    for (int i = 0; i < fetch; i++)
        master += cpu_region_speed(((uint32)cpu->PB << 16) | (uint16)(pc + i));
    /* the bus holds the instruction's last byte, as on hardware */
    cpu->open_bus = cpu_read8(cpu, cpu->PB, (uint16)(pc + fetch - 1));
    cpu_aot_insn_begin(cpu, pc);
    cpu->cycles += (uint32)cycles;
    cpu_add_aot_master_cycles(cpu, master);
}

/* $01:8C83  WalkDelta: this frame's movement delta.
 *
 *   delta = speed * (facing is up or left ? -1 : +1)
 *   if facing is left/right: $1908 = delta  else: $190A = delta
 *
 * The ROM does the multiply on the PPU's mode-7 multiplier (M7A = speed,
 * M7B = sign, read MPYL/MPYM), so those registers are written here too:
 * M7A/M7B are shared with the mode-7 matrix and their write latch.
 *
 * Exit (as the ROM leaves it): P restored by PLP to the entry P, A = the
 * delta (16 bits), X = 0 for $1908 or 2 for $190A, Y untouched. */
RecompReturn HleWalkDelta(CpuState *cpu) {
    enum { kRet = 0x8C83 };
    if (!cpu->m_flag || cpu->x_flag) /* only ever called M=1 X=0: run the ROM */
        return interp_tier_run_call_frame(cpu, ((uint32)cpu->PB << 16) | kRet,
                                          0x018C83u, 2, NULL);
    const uint8 db = cpu->DB;

    /* PHP */
    Clock(cpu, 0x8C83, 3, 1, 6);
    cpu_mirrors_to_p(cpu);
    const uint8 entry_p = cpu->P;
    const uint16 p_slot = cpu->S;
    cpu_write8_paced(cpu, 0x00, p_slot, entry_p);
    cpu->S = (uint16)(cpu->S - 1);

    /* M7A = speed, high byte 0 */
    Clock(cpu, 0x8C84, 4, 3, 0);
    const uint8 speed = cpu_read8_paced(cpu, db, 0x1928);
    Clock(cpu, 0x8C87, 4, 3, 0);
    cpu_write8_paced(cpu, db, 0x211B, speed);
    Clock(cpu, 0x8C8A, 4, 3, 0);
    cpu_write8_paced(cpu, db, 0x211B, 0);

    /* M7B = sign for the facing, from the ROM table at DB:8CAB */
    Clock(cpu, 0x8C8D, 2, 2, 0);   /* LDA #0 */
    Clock(cpu, 0x8C8F, 3, 1, 12);  /* XBA */
    Clock(cpu, 0x8C90, 4, 3, 0);
    const uint8 facing = cpu_read8_paced(cpu, db, 0x19D7);
    Clock(cpu, 0x8C93, 2, 1, 6);   /* TAX */
    Clock(cpu, 0x8C94, 5, 3, 6);
    const uint32 sign_at = ((uint32)db << 16) + 0x8CAB + facing;
    const uint8 sign = cpu_read8_paced(cpu, (uint8)(sign_at >> 16), (uint16)sign_at);
    Clock(cpu, 0x8C97, 4, 3, 0);
    cpu_write8_paced(cpu, db, 0x211C, sign);

    /* Which delta: left/right (odd facing) -> $1908, up/down -> $190A */
    const uint16 index = (uint16)(((facing + 1) & 1) * 2);
    Clock(cpu, 0x8C9A, 3, 2, 6);   /* REP #$20 */
    Clock(cpu, 0x8C9C, 2, 1, 6);   /* TXA */
    Clock(cpu, 0x8C9D, 2, 1, 6);   /* INC */
    Clock(cpu, 0x8C9E, 3, 3, 0);   /* AND #1 */
    Clock(cpu, 0x8CA1, 2, 1, 6);   /* ASL */
    Clock(cpu, 0x8CA2, 2, 1, 6);   /* TAX */

    /* delta = speed * sign (the multiplier's low 16 bits) */
    Clock(cpu, 0x8CA3, 5, 3, 0);
    (void)cpu_read16_paced(cpu, db, 0x2134);
    const uint16 delta = (uint16)((int)speed * (int8)sign);
    Clock(cpu, 0x8CA6, 6, 3, 6);
    const uint32 out_at = ((uint32)db << 16) + 0x1908 + index;
    cpu_write16_paced(cpu, (uint8)(out_at >> 16), (uint16)out_at, delta);

    /* PLP; RTS */
    Clock(cpu, 0x8CA9, 4, 1, 12);
    cpu->S = (uint16)(cpu->S + 1);
    cpu->P = cpu_read8_paced(cpu, 0x00, cpu->S);
    cpu_p_to_mirrors(cpu);
    Clock(cpu, 0x8CAA, 6, 1, 18);
    (void)cpu_read8_paced(cpu, 0x00, (uint16)(cpu->S + 1));
    (void)cpu_read8_paced(cpu, 0x00, (uint16)(cpu->S + 2));
    cpu->S = (uint16)(cpu->S + 2);

    cpu->A = delta;
    cpu->X = index;
    return RECOMP_RETURN_NORMAL;
}
