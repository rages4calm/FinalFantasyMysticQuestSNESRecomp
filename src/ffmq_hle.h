/* Shared pieces for FFMQ routines lifted to C through hle_func.
 *
 * A lifted routine leaves exactly the guest state the ROM leaves, clock
 * included, so it can be checked bit for bit against the plain build and the
 * per-frame oracle. Clock() charges one original instruction the way the
 * generated region-paced code does. */
#ifndef FFMQ_HLE_H
#define FFMQ_HLE_H

#include "cpu_state.h"

/* One instruction: `fetch` opcode/operand bytes at PB:pc, each costing its
 * region speed, plus `internal` master clocks. The bus is left holding the
 * instruction's last byte, as on hardware. */
static inline void FfmqClock(CpuState *cpu, uint16 pc, int cycles, int fetch, int internal) {
    uint64 master = (uint64)internal;
    for (int i = 0; i < fetch; i++)
        master += cpu_region_speed(((uint32)cpu->PB << 16) | (uint16)(pc + i));
    cpu->open_bus = cpu_read8(cpu, cpu->PB, (uint16)(pc + fetch - 1));
    cpu_aot_insn_begin(cpu, pc);
    cpu->cycles += (uint32)cycles;
    cpu_add_aot_master_cycles(cpu, master);
}

/* Timing limit: generated code checks the LLE scheduler's deadline (an IRQ or
 * the frame end) before every instruction and yields exactly there; a helper
 * runs straight through, so a deadline inside it is taken late. Do not try to
 * dodge that inside a helper by running the ROM near the deadline: the ROM
 * run returns a scheduler yield, and an hle PC the interpreter resumes onto
 * after a yield accepts only a normal return (snesrecomp aborts). Tried on
 * 2026-12-05 for the game flags; see HANDOFF.md. */

/* 16-bit push/pull as the 65816 does them (high byte at the higher address). */
static inline void FfmqPush16(CpuState *cpu, uint16 v) {
    cpu->S = (uint16)(cpu->S - 1);
    cpu_write16_paced(cpu, 0x00, cpu->S, v);
    cpu->S = (uint16)(cpu->S - 1);
}
static inline uint16 FfmqPull16(CpuState *cpu) {
    cpu->S = (uint16)(cpu->S + 1);
    uint16 v = cpu_read16_paced(cpu, 0x00, cpu->S);
    cpu->S = (uint16)(cpu->S + 1);
    return v;
}
static inline void FfmqPush8(CpuState *cpu, uint8 v) {
    cpu_write8_paced(cpu, 0x00, cpu->S, v);
    cpu->S = (uint16)(cpu->S - 1);
}
static inline uint8 FfmqPull8(CpuState *cpu) {
    cpu->S = (uint16)(cpu->S + 1);
    return cpu_read8_paced(cpu, 0x00, cpu->S);
}

#endif
