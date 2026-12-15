/*
 * Final Fantasy Mystic Quest — per-game runtime glue.
 *
 * THIS FILE IS THE PORT. Everything else the scaffold produced is layout,
 * build wiring, and packaging; this is where the actual work happens.
 *
 * The framework does not, and cannot, drive an arbitrary SNES game on its
 * own. Two responsibilities always land on the game host:
 *
 *   1. Deciding what "one frame" means for THIS title, and returning from
 *      run_frame() at that boundary. A real ROM's reset vector never
 *      returns — it enters a main loop that waits on vblank — so somebody
 *      has to choose the yield point.
 *   2. Delivering NMI/IRQ at the hardware edge (see
 *      snesrecomp/docs/FRAME_MODEL_HOSTS.md).
 *
 * A new port starts on the framework's beam-aligned driver
 * (runner/src/beam_frame_driver.h): one frame is one PPU field, cut at the
 * beam's vblank edge; interrupts -- raster splits and a coprocessor's IRQ
 * line -- are taken where the beam latches them; parked time still runs the
 * beam, APU and coprocessors; and the field is rasterized from the raster
 * journal with real HDMA. It is the framework's, so a fix to it reaches this
 * port on a submodule pull.
 *
 * This file used to hold its own copy of a simpler driver: frames measured
 * from wherever the CPU last stopped, NMI delivered at an arbitrary beam
 * position, the field drawn with end-of-frame register state. A game that
 * uploads in vblank between INIDISP=$80 and $0F flickered black, and one
 * that chains raster splits fell apart. Replace these calls only for what
 * the driver does not do; MetalWarriorsSNESRecomp's src/mw_rtl.c and
 * GundamWingEndlessDuelSNESRecomp's src/game_rtl.c are developed examples of
 * title-specific drivers.
 */

#include "game_rtl.h"

#include "beam_frame_driver.h"
#include "common_rtl.h"
#include "ffmq_bridge.h"
#include "ffmq_jukebox.h"
#include "ffmq_playtest.h"
#include "ffmq_run.h"
#include "ffmq_widescreen.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cpu_state.h"
#include "snes/interp_bridge.h"
#include "snes/snes.h"
extern Snes *g_snes;
extern int snes_frame_counter;

/* FFMQ_DEBUG_FLYIN=1: print X at the title fly-in loop's CPX ($0C:89EF) and on
 * entry to its step routine ($0C:8A76). Temporary diagnosis aid. */
static void FfmqDebugFlyin(CpuState *cpu, uint32_t pc24)
{
    static int n;
    static long lim = -1; if (lim < 0) { const char *e = getenv("FFMQ_DEBUG_LIMIT"); lim = e ? atol(e) : 60; }
    if (n++ < lim)
        fprintf(stderr, "[flyin] pc=%06X X=%04X Y=%04X A=%04X P=%02X m=%u x=%u I=%u S=%04X mc=%llu\n",
                (unsigned)pc24, cpu->X, cpu->Y, cpu->A, cpu->P, cpu->m_flag, cpu->x_flag, cpu->_flag_I, cpu->S,
                (unsigned long long)cpu->master_cycles);
    if (n <= lim && g_snes)
        fprintf(stderr, "        irq: h=%d v=%d htime=%u vtime=%u inIrq=%d nmi=%d\n", g_snes->hIrqEnabled, g_snes->vIrqEnabled,
                g_snes->hTimer, g_snes->vTimer, g_snes->inIrq, g_snes->nmiEnabled);
}

/* FFMQ_DEBUG_BRK=1: at the game's BRK vector ($00:011B), print the registers
 * and the top of the stack (BRK pushed K, PC+2 and P; older bytes are the
 * call chain's return addresses). */
extern uint8_t g_ram[];
static void FfmqDebugBrk(CpuState *cpu, uint32_t pc24)
{
    static int n;
    if (n++ >= 3) return;
    fprintf(stderr, "[ffmq-brk] A=%04X X=%04X Y=%04X S=%04X D=%04X DB=%02X P=%02X e=%u\n  stack:",
            cpu->A, cpu->X, cpu->Y, cpu->S, cpu->D, cpu->DB, cpu->P, cpu->emulation);
    for (unsigned i = 1; i <= 48; i++)
        fprintf(stderr, " %02X", g_ram[(uint16_t)(cpu->S + i)]);
    fprintf(stderr, "\n  ram $0110-$013F:");
    for (unsigned i = 0x110; i < 0x140; i++)
        fprintf(stderr, " %02X", g_ram[i]);
    fprintf(stderr, "\n");
    (void)pc24;
}

/* FFMQ_DEBUG_LATE=1: at each raster-IRQ entry ($0117), print the interrupted
 * address (from the frame the CPU pushed) and the line the handler will latch.
 * A late IRQ points at the compiled code that ran past the comparator line. */
static void FfmqDebugIrqEntry(CpuState *cpu, uint32_t pc24)
{
    (void)pc24;
    uint16_t s = cpu->S;
    uint32_t at = ((uint32_t)g_ram[(uint16_t)(s + 4)] << 16) | ((uint32_t)g_ram[(uint16_t)(s + 3)] << 8) | g_ram[(uint16_t)(s + 2)];
    fprintf(stderr, "[irq-entry] interrupted=%06X P=%02X vtime=%u inIrq=%d mc=%llu\n", (unsigned)at, g_ram[(uint16_t)(s + 1)],
            g_snes ? g_snes->vTimer : 0, g_snes ? g_snes->inIrq : 0, (unsigned long long)cpu->master_cycles);
}

/* FFMQ_DEBUG_PC=hex24: print the master clock each time that instruction runs
 * (with FFMQ_DEBUG_LATE's IRQ entries it places the code within the frame). */
#include "snes/ppu.h"
extern Ppu *g_ppu;
static void FfmqDebugPc(CpuState *cpu, uint32_t pc24)
{
    fprintf(stderr, "[pc] %06X f=%d mc=%llu beam=%llu v=%u h=%u A=%04X X=%04X D=%04X DB=%02X P=%02X remap=%u inc=%u hi=%d vptr=%04X\n", (unsigned)pc24,
            snes_frame_counter, (unsigned long long)cpu->master_cycles,
            g_snes ? (unsigned long long)g_snes->beamMasterLast : 0ull, g_snes ? g_snes->vPos : 0u, g_snes ? g_snes->hPos : 0u,
            cpu->A, cpu->X, cpu->D, cpu->DB, cpu->P,
            g_ppu ? g_ppu->vramRemapMode : 99u, g_ppu ? g_ppu->vramIncrement : 0u,
            g_ppu ? (int)g_ppu->vramIncrementOnHigh : -1, g_ppu ? g_ppu->vramPointer : 0u);
}

/* FFMQ_DEBUG_VREAD=1: at the VRAM->WRAM read DMA set-up ($01:D5BE; 1.0 $D5BD), print
 * its parameters ($192B VRAM address, $192D bank, $192E WRAM address, $1930
 * size) and the VRAM words at the source. */
static void FfmqDebugVread(CpuState *cpu, uint32_t pc24)
{
    (void)cpu; (void)pc24;
    uint16_t va = (uint16_t)(g_ram[0x192B] | g_ram[0x192C] << 8);
    uint16_t wa = (uint16_t)(g_ram[0x192E] | g_ram[0x192F] << 8);
    uint16_t sz = (uint16_t)(g_ram[0x1930] | g_ram[0x1931] << 8);
    fprintf(stderr, "[vread] vram=%04X -> %02X:%04X size=%04X  vram[va..]=%04X %04X %04X %04X\n", va, g_ram[0x192D], wa, sz,
            g_ppu->vram[va & 0x7fff], g_ppu->vram[(va + 1) & 0x7fff], g_ppu->vram[(va + 2) & 0x7fff], g_ppu->vram[(va + 3) & 0x7fff]);
}

static void FfmqDebugStack(CpuState *cpu, uint32_t pc24)
{
    static long n, lim = -1;
    if (lim < 0) { const char *e = getenv("FFMQ_DEBUG_LIMIT"); lim = e ? atol(e) : 60; }
    if (n++ >= lim) return;
    fprintf(stderr, "[stack] %06X f=%d S=%04X 1926=%02X 1928=%02X 1929=%02X:", (unsigned)pc24, snes_frame_counter, cpu->S,
            g_ram[0x1926], g_ram[0x1928], g_ram[0x1929]);
    for (unsigned i = 1; i <= 24; i++)
        fprintf(stderr, " %02X", g_ram[(uint16_t)(cpu->S + i)]);
    fprintf(stderr, "\n");
}

static void GameInitialize(void)
{
    /* The NMI-enabling $4200 write ends the slice instead of single-stepping
     * the battle wait loops (36% fewer interpreted instructions at the boss
     * points, gate g5 identical to the interpreter). SNESRECOMP_LATE_NMI_EVENT=0
     * turns it off. */
    snes_beam_frame_driver_set_late_nmi_event(true);
    /* Wait loops the recompiler found in the ROM (g_idle_loops: $00:96A9,
     * $0C:8009, $01:82E5, ...) are charged whole iterations up to the next
     * event instead of being interpreted (docs/IDLE_POLL.md). Boss sweep:
     * 377M -> 126M interpreted instructions, end WRAM identical to the
     * interpreter, no model mismatches. SNESRECOMP_IDLE_FF=0 turns it off. */
    interp_bridge_set_idle_ff(true);
    if (getenv("FFMQ_DEBUG_VREAD"))
        interp_bridge_add_pre_opcode_hook(0x01D5BE, FfmqDebugVread);   /* Rev 1 (1.0: $01:D5BD) */
    /* (a comma list hooks each) */
    for (const char *e = getenv("FFMQ_DEBUG_PC"); e && *e; ) {
        interp_bridge_add_pre_opcode_hook((uint32_t)strtoul(e, NULL, 16), FfmqDebugPc);
        e = strchr(e, ','); if (e) e++;
    }
    /* FFMQ_DEBUG_STACK=hex24[,hex24...]: print the stack (return addresses)
     * when that instruction runs. Interpreter runs only (build-lle). */
    for (const char *e = getenv("FFMQ_DEBUG_STACK"); e && *e; ) {
        interp_bridge_add_pre_opcode_hook((uint32_t)strtoul(e, NULL, 16), FfmqDebugStack);
        e = strchr(e, ','); if (e) e++;
    }
    if (getenv("FFMQ_DEBUG_LATE"))
        interp_bridge_add_pre_opcode_hook(0x000117, FfmqDebugIrqEntry);
    FfmqBridgeInitialize();
    FfmqPlaytestInitialize();
    FfmqRunInitialize();
    if (getenv("FFMQ_DEBUG_BRK"))
        interp_bridge_add_pre_opcode_hook(0x00011B, FfmqDebugBrk);
    if (getenv("FFMQ_DEBUG_FLYIN")) {
        interp_bridge_add_pre_opcode_hook(0x0C89EF, FfmqDebugFlyin);
        interp_bridge_add_pre_opcode_hook(0x0C8A76, FfmqDebugFlyin);
        interp_bridge_add_pre_opcode_hook(0x0C89E8, FfmqDebugFlyin);
        static const uint32_t irq_sites[] = {0x00833F, 0x008952, 0x000117, 0x00B82A, 0x00B865, 0x00B866, 0x00B86C, 0x00B898, 0x00B8DA};
        for (unsigned i = 0; i < sizeof irq_sites / sizeof irq_sites[0]; i++)
            interp_bridge_add_pre_opcode_hook(irq_sites[i], FfmqDebugFlyin);
    }
}

void GameRunOneFrame(void)
{
    /* Run-ahead's speculative frames are rewound afterwards, but C state is
     * not: the bridge and the playtest recorder count and log real frames
     * only. Hold-to-run runs in both (the picture must show the run) and
     * keeps its own speculative copy of its state (ffmq_run.c). */
    if (!RtlSpeculativeFrame()) {
        FfmqBridgeBeforeFrame();
        FfmqPlaytestBeforeFrame();
    }
    FfmqRunBeforeFrame();
    snes_beam_frame_driver_run_frame();
}

void GameDrawPpuFrame(void)
{
    FfmqWideDrawPpuFrame();
    FfmqPlaytestAfterDraw();
}

void GameSessionReset(void)
{
    /* Rematch / soft-return: clear anything that must not survive a new
     * session. recomp-ai-rules/NETPLAY.md §3 — sticky state that "has always
     * been fine" is the usual desync culprit, because single-player never
     * re-enters the boot path twice in one process. */
    snes_beam_frame_driver_reset();
}

const RtlGameInfo kGameInfo = {
    .title = "finalfantasymysticquest",
    .initialize = &GameInitialize,
    .run_frame = &GameRunOneFrame,
    .draw_ppu_frame = &GameDrawPpuFrame,
    .save_name_prefix = "save",
    .session_reset = &GameSessionReset,
    .hardware_reset = &GameSessionReset,
    .state_save_extra = &snes_beam_frame_driver_state_save,
    .state_load_extra = &snes_beam_frame_driver_state_load,
    .on_state_loaded = &snes_beam_frame_driver_state_loaded,
    .snapshot_guard_identity = &snes_beam_frame_driver_state_identity,
    .snapshot_preflight = &snes_beam_frame_driver_state_preflight,
    /* The music player (src/ffmq_jukebox.c) takes the controller while open. */
    .frame_begin = &FfmqJukeboxFrameBegin,
};
