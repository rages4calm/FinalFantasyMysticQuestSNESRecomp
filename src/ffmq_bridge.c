/* Oracle-to-port state bridge: start the port from any point of a TAS by
 * loading a snapshot written by the bsnes v115 oracle (ORACLE_SNAP_AT).
 *
 *   FFMQ_BRIDGE=path.ffqs   the snapshot
 *   FFMQ_BRIDGE_AT=P        port frame to install it at (default 120, on the
 *                           title, after the boot uploads are done)
 *
 * The snapshot is taken at the start of vblank with every bsnes thread at an
 * instruction boundary. It is installed between two port frames, before the
 * beam driver runs the next one, so no interrupt handler is in progress on
 * either side. What crosses:
 *   - WRAM (the main thread's stack and all game state), VRAM, CGRAM, OAM, SRAM;
 *   - the last CPU writes to every $21xx/$42xx/$43xx register, replayed through
 *     the port's own register handlers (scene set-up registers are written once
 *     per scene, so the port must decode them itself);
 *   - APU RAM, the DSP registers (KON/KOFF skipped: notes restart on the next
 *     key-on), the SPC700 registers, I/O ports and timers;
 *   - the 65816 registers, and the resume PC handed to the beam driver.
 * Not crossed: DSP voice envelopes and BRR positions, mid-frame PPU latches.
 * Movie input continues from the snapshot's frame with --input-script made by
 * recording_to_script.py --from N --at P. */
#include "ffmq_bridge.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "beam_frame_driver.h"
#include "common_rtl.h"
#include "cpu_state.h"
#include "snes/apu.h"
#include "snes/cart.h"
#include "snes/dsp.h"
#include "snes/ppu.h"
#include "snes/snes.h"
#include "snes/spc.h"
#include "snes/interp_bridge.h"

extern CpuState g_cpu;
extern Snes *g_snes;
extern Ppu *g_ppu;
extern uint8_t g_ram[];

#pragma pack(push, 1)
typedef struct {
    uint16_t pc; uint8_t a, x, y, s, psw;
    uint8_t dspAddr, iplromEnable, timersEnable, timersDisable, ramWritable;
    uint8_t cpuPorts[4], apuPorts[4];
    uint8_t timerEnable[3], timerTarget[3], timerStage2[3], timerStage3[3];
    uint8_t dsp[128];
} SnapSpc;
#pragma pack(pop)

static uint8_t *s_file;
static size_t s_size;
static long s_at = -1;
static unsigned s_port_frame;

/* Poll-synced input (FFMQ_POLLS): "movie_frame pad" for every frame whose input
 * the real game read, written by the oracle (ORACLE_POLLS). The game reads the
 * pad in one place, $00:8BA0, through one of three LDA $4218; before each, the
 * next consumed value goes into the pad state. A press then reaches the same
 * game read it did on the console, whatever the port's lag frames are. */
static uint32_t *s_poll_frame; static uint16_t *s_poll_pad;
static size_t s_poll_n, s_poll_next; static bool s_poll_live;

static void poll_hook(CpuState *cpu, uint32_t pc24)
{
    (void)cpu; (void)pc24;
    if (!s_poll_live) return;
    /* A run-ahead speculative read sees the next value without using it up. */
    const bool spec = RtlSpeculativeFrame();
    g_snes->input1_currentState = s_poll_next < s_poll_n ? s_poll_pad[spec ? s_poll_next : s_poll_next++] : 0;
}

/* The pad the game's next read will get, while FFMQ_POLLS drives the input.
 * Hold-to-run (ffmq_run.c) asks for it: live, its hook sees the buttons the
 * host latched for this frame, which are the ones a read this frame returns. */
bool FfmqBridgePollNext(uint16_t *pad)
{
    if (!s_poll_live) return false;
    *pad = s_poll_next < s_poll_n ? s_poll_pad[s_poll_next] : 0;
    return true;
}

static void polls_load(const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f) { fprintf(stderr, "[bridge] cannot open %s\n", path); return; }
    size_t cap = 1 << 19; unsigned fr, pad;
    s_poll_frame = (uint32_t *)malloc(cap * sizeof *s_poll_frame); s_poll_pad = (uint16_t *)malloc(cap * sizeof *s_poll_pad);
    while (s_poll_n < cap && fscanf(f, "%u %x", &fr, &pad) == 2) { s_poll_frame[s_poll_n] = fr; s_poll_pad[s_poll_n] = (uint16_t)pad; s_poll_n++; }
    fclose(f);
    interp_bridge_add_pre_opcode_hook(0x008BC2, poll_hook);
    interp_bridge_add_pre_opcode_hook(0x008BC7, poll_hook);
    interp_bridge_add_pre_opcode_hook(0x008BDF, poll_hook);
    fprintf(stderr, "[bridge] %zu consumed inputs loaded\n", s_poll_n);
}

static void polls_start_at(uint32_t movie_frame)
{
    s_poll_next = 0;
    while (s_poll_next < s_poll_n && s_poll_frame[s_poll_next] < movie_frame) s_poll_next++;
    s_poll_live = s_poll_n != 0;
}

static bool take(size_t *off, void *dst, size_t n)
{
    if (*off + n > s_size) return false;
    if (dst) memcpy(dst, s_file + *off, n);
    *off += n;
    return true;
}

void FfmqBridgeInitialize(void)
{
    const char *polls = getenv("FFMQ_POLLS");
    if (polls) polls_load(polls);
    const char *path = getenv("FFMQ_BRIDGE");
    if (!path && polls) polls_start_at(0);   /* power-on replay */
    if (!path) return;
    FILE *f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "[bridge] cannot open %s\n", path); return; }
    fseek(f, 0, SEEK_END); s_size = (size_t)ftell(f); fseek(f, 0, SEEK_SET);
    s_file = (uint8_t *)malloc(s_size);
    if (!s_file || fread(s_file, 1, s_size, f) != s_size || s_size < 16 || memcmp(s_file, "FFQS", 4)) {
        fprintf(stderr, "[bridge] %s is not a snapshot\n", path);
        free(s_file); s_file = NULL; fclose(f); return;
    }
    fclose(f);
    const char *at = getenv("FFMQ_BRIDGE_AT");
    s_at = at ? atol(at) : 120;
}

static void install(void)
{
    size_t off = 4;
    uint32_t version, frame, pc;
    uint16_t w[5]; uint8_t b[4];
    take(&off, &version, 4); take(&off, &frame, 4);
    take(&off, &pc, 4); take(&off, w, 10); take(&off, b, 4);

    take(&off, g_ram, 0x20000);
    uint8_t *vram = s_file + off; take(&off, NULL, 0x10000);
    for (int i = 0; i < 0x8000; i++) g_ppu->vram[i] = (uint16_t)(vram[2 * i] | vram[2 * i + 1] << 8);
    uint8_t *cg = s_file + off; take(&off, NULL, 0x200);
    for (int i = 0; i < 0x100; i++) g_ppu->cgram[i] = (uint16_t)(cg[2 * i] | cg[2 * i + 1] << 8);
    uint8_t *oam = s_file + off; take(&off, NULL, 0x220);
    for (int i = 0; i < 0x100; i++) g_ppu->oam[i] = (uint16_t)(oam[2 * i] | oam[2 * i + 1] << 8);
    memcpy(g_ppu->highOam, oam + 0x200, 0x20);
    uint32_t sram; take(&off, &sram, 4);
    if (g_snes->cart && g_snes->cart->ram && sram)
        memcpy(g_snes->cart->ram, s_file + off, sram < g_snes->cart->ramSize ? sram : g_snes->cart->ramSize);
    take(&off, NULL, sram);

    Apu *apu = g_snes->apu;
    take(&off, apu->ram, 0x10000);
    SnapSpc spc; take(&off, &spc, sizeof spc);

    uint32_t n; take(&off, &n, 4);
    for (uint32_t i = 0; i < n; i++) {
        uint16_t a; uint8_t v;
        if (!take(&off, &a, 2) || !take(&off, &v, 1)) break;
        snes_write(g_snes, a, v);
    }

    for (int i = 0; i < 128; i++)
        if (i != 0x4C && i != 0x5C) dsp_write(apu->dsp, (uint8_t)i, spc.dsp[i]);
    apu->dspAdr = spc.dspAddr;
    apu->romReadable = spc.iplromEnable != 0;
    for (int i = 0; i < 4; i++) { apu->inPorts[i] = spc.cpuPorts[i]; apu->outPorts[i] = spc.apuPorts[i]; }
    for (int i = 0; i < 3; i++) {
        apu->timer[i].enabled = spc.timerEnable[i] != 0;
        apu->timer[i].target = spc.timerTarget[i];
        apu->timer[i].divider = spc.timerStage2[i];
        apu->timer[i].counter = spc.timerStage3[i];
    }
    apu->portQHead = apu->portQTail;  /* no queued port writes from before the jump */
    Spc *s = apu->spc;
    s->pc = spc.pc; s->a = spc.a; s->x = spc.x; s->y = spc.y; s->sp = spc.s;
    s->c = spc.psw & 1; s->z = (spc.psw >> 1) & 1; s->i = (spc.psw >> 2) & 1; s->h = (spc.psw >> 3) & 1;
    s->b = (spc.psw >> 4) & 1; s->p = (spc.psw >> 5) & 1; s->v = (spc.psw >> 6) & 1; s->n = (spc.psw >> 7) & 1;
    s->stopped = false;

    g_cpu.A = w[0]; g_cpu.X = w[1]; g_cpu.Y = w[2]; g_cpu.S = w[3]; g_cpu.D = w[4];
    g_cpu.DB = b[0]; g_cpu.PB = (uint8_t)(pc >> 16); g_cpu.P = b[1]; g_cpu.emulation = b[2];
    cpu_p_to_mirrors(&g_cpu);
    g_snes->inIrq = false;
    snes_beam_frame_driver_set_position(pc & 0xFFFFFF, false);

    if (s_poll_n) polls_start_at(frame);
    fprintf(stderr, "[bridge] installed oracle frame %u at port frame %u: pc %06X s %04X, %u register writes, spc pc %04X\n",
            frame, s_port_frame, (unsigned)(pc & 0xFFFFFF), w[3], n, spc.pc);
}

void FfmqBridgeBeforeFrame(void)
{
    static size_t start = (size_t)-1;
    if (s_poll_live && start == (size_t)-1) start = s_poll_next;
    if (s_poll_live && getenv("FFMQ_POLL_REPORT") && (s_port_frame - s_at) % 60 == 0 && (long)s_port_frame > s_at)
        fprintf(stderr, "[polls] %ld frames after install: %zu reads\n", (long)s_port_frame - s_at, s_poll_next - start);
    if (s_file && (long)s_port_frame == s_at) {
        install();
        free(s_file); s_file = NULL;
    }
    s_port_frame++;
}
