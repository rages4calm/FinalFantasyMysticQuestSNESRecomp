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
 * Switching speed 1 -> 2 is only grid-safe when the counter is odd (15, 13,
 * ... : an even number of pixels left) or idle; 2 -> 1 is always safe. Speed
 * is only touched while it is 1 (or our own 2), so scripted movement at
 * other speeds is left alone, and only while a direction is held, so
 * cutscenes that walk the hero at speed 1 do not run.
 *
 * Button: Y by default. A file "run_button.txt" beside the exe may name
 * another (B, Y, X, A, L, R, SELECT) or OFF. */
#include "ffmq_run.h"

#include <stdio.h>
#include <string.h>

#include "common_rtl.h"
#include "host_paths.h"
#include "snes/snes.h"

extern Snes *g_snes;

enum { kRunSpeed = 2 };
static uint16_t s_mask = 0x002; /* runner pad order: B=1 Y=2 SELECT=4 ... */
static int s_ours;              /* $1928 currently holds our speed */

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
        if (!_stricmp(word, k[i].name)) { s_mask = k[i].mask; return; }
}

void FfmqRunBeforeFrame(void) {
    if (!g_snes) return;
    uint16_t pad = g_snes->input1_currentState;
    int want = s_mask && (pad & s_mask) && (pad & 0x0F0); /* run + a direction */
    uint8_t speed = g_ram[0x1928], counter = g_ram[0x1926];
    if (want) {
        if (speed == 1 && g_ram[0x1929] == 0 && (counter == 0xFF || (counter & 1))) {
            g_ram[0x1928] = kRunSpeed;
            s_ours = 1;
        }
    } else if (s_ours) {
        if (speed == kRunSpeed) g_ram[0x1928] = 1;
        s_ours = 0;
    }
    if (s_ours && speed != kRunSpeed && speed != 1) s_ours = 0; /* a script took over */
}
