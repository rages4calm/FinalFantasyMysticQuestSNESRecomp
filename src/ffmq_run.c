/* Hold-to-run: FFMQ has no run, so holding a spare pad button walks at the
 * game's own speed 2.
 *
 * How the field walk works (bank $01):
 *   $1928  walk speed in pixels per frame (1 normally; the game's own
 *          scripts also use 2, 4 and 8)
 *   $1926  step counter: set to $0F when a step starts, then each frame
 *          the hero moves $1928 pixels and the game does
 *          LDA $1926 / SEC / SBC $1928 / STA $1926 / BPL (e.g. $01:93AD),
 *          so the step ends after 16 pixels whatever the speed. $FF = idle.
 *   $01:8C83  per-frame delta = $1928 * direction via the PPU multiplier.
 *
 * A step, traced frame by frame: the frame a step starts, the game sets
 * $1926 = $0F, writes $1928 = 1 and moves 1 pixel. Every later frame
 * subtracts $1928 and moves $1928 pixels while the result is >= 0; the
 * frame it goes negative is the next step's first frame. So a counter of c
 * means exactly c pixels are left, and switching 1 -> 2 is grid-exact only
 * when c is EVEN (14, 12, ... 2): 14 = 7 frames of 2. Switching at an odd c
 * loses a pixel: 15 at speed 2 is 13, 11, ... 1 = 7 frames = 14 pixels.
 * At c = 0 speed goes back to 1, so the step ends on $FF as walking does
 * (0 - 2 would leave $FE).
 * (The first version switched on odd counters. Each running step then
 * moved 15 pixels while the tile position still counted 16, so the camera
 * and the hero's sprite slid one pixel off the map per step: walls you
 * pass through, chests a tile off, map edges streamed in the wrong place,
 * all reset by the next room change. The 2026-12-05 playtest.)
 * 2 -> 1 is always exact. Speed is only touched while it is 1 (or our own
 * 2), so scripted movement at other speeds is left alone, and only while a
 * direction is held, so cutscenes that walk the hero at speed 1 do not run.
 * A run step is 9 frames instead of 16 (1 + 1 at speed 1, then 7 at 2).
 *
 * Button: Y by default. A file "run_button.txt" beside the exe may name
 * another (B, Y, X, A, L, R, SELECT) or OFF. */
#include "ffmq_run.h"
#include "ffmq_bridge.h"

#include <stdio.h>
#include <string.h>

#include "common_rtl.h"
#include "host_paths.h"
#include "snes/snes.h"

extern Snes *g_snes;

enum { kRunSpeed = 2 };
static uint16_t s_mask = 0x002; /* runner pad order: B=1 Y=2 SELECT=4 ... */
static int s_ours;              /* $1928 currently holds our speed */
static const char *s_name = "Y";

void FfmqRunInitialize(void) {
    char path[1100], word[32] = "";
    if (!snesrecomp_exe_dir_path("run_button.txt", path, sizeof path)) return;
    FILE *f = fopen(path, "r");
    if (!f) return;
    if (fscanf(f, "%31s", word) != 1) word[0] = 0;
    fclose(f);
    static const struct { const char *name; uint16_t mask; } k[] = {
        {"B", 0x001}, {"Y", 0x002}, {"SELECT", 0x004}, {"A", 0x100},
        {"X", 0x200}, {"L", 0x400}, {"R", 0x800}, {"OFF", 0},
    };
    for (unsigned i = 0; i < sizeof k / sizeof k[0]; i++)
        if (!_stricmp(word, k[i].name)) { s_mask = k[i].mask; s_name = k[i].name; return; }
}

const char *FfmqRunButtonName(void) { return s_name; }

void FfmqRunBeforeFrame(void) {
    if (!g_snes) return;
    /* Run-ahead rewinds WRAM after its speculative frames but not this file,
     * so they work on a copy of s_ours taken at the first one; a real frame
     * drops the copy. Otherwise a step that ends in speculation leaves
     * s_ours 0 while the real $1928 still holds the run speed. */
    static int s_spec_ours, s_spec_live;
    int *ours = &s_ours;
    if (RtlSpeculativeFrame()) {
        if (!s_spec_live) { s_spec_ours = s_ours; s_spec_live = 1; }
        ours = &s_spec_ours;
    } else {
        s_spec_live = 0;
    }
    /* The buttons the host latched for this frame. Under a poll replay
     * (FFMQ_POLLS) the host's are empty; the next recorded read stands in. */
    uint16_t pad = g_snes->input1_currentState;
    FfmqBridgePollNext(&pad);
    int want = s_mask && (pad & s_mask) && (pad & 0x0F0); /* run + a direction */
    uint8_t speed = g_ram[0x1928], counter = g_ram[0x1926];
    if (*ours && speed != kRunSpeed && speed != 1) *ours = 0; /* a script took over */
    if (want && counter >= 2 && counter <= 0x0E && !(counter & 1)) {
        /* Even and mid-step: exact (see above). Never when idle; the game
         * writes speed 1 at the next step's start anyway. */
        if (speed == 1 && g_ram[0x1929] == 0) {
            g_ram[0x1928] = kRunSpeed;
            *ours = 1;
        }
    } else if (*ours) {
        /* Released, or the counter is 0: the step's last tick runs at speed
         * 1, so the counter ends on $FF exactly as walking leaves it. */
        if (speed == kRunSpeed) g_ram[0x1928] = 1;
        *ours = 0;
    }
}
