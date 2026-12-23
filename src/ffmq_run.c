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
 * Only the player's own steps run. Event scripts walk Benjamin through the
 * same loop (the script command at $01:C064 calls it), but with $1929 = $40;
 * a player step has $1929 = 0. Other field code borrows $1926 as a plain
 * counter, so the mod also has to have SEEN the step begin: the counter
 * going $0F -> $0E at speed 1 between two frames arms it for that step, and
 * the step stays armed only while the counter keeps falling by 1 or 2 a
 * frame. Anything else that leaves an even number in $1926 never engages
 * it. Two NPC commands ($01:CD0E, $01:CDFD, e.g. room $32) push Benjamin a
 * step with $1929 = 0 as well, so arming also needs the held direction to
 * be the one Benjamin faces ($0E8B: 0 up, 1 right, 2 down, 3 left), which a
 * player step always is. (A push the same way you hold would still run; it
 * waits for the step, ends on the grid, and only finishes sooner.) Once a
 * step is armed, any held direction keeps it running: a step always ends
 * the way it started, so turning or letting go of the run button for a frame mid-step
 * picks the run back up at the next even counter, as before.
 *
 * Nothing else in the game is sped up: the step loop runs once per frame
 * either way, so NPCs, animation and timers tick at the same rate; a WRAM
 * comparison of idle / walk / run in three towns (2026-12-07) found every
 * self-ticking byte changing at the same rate walking or running. Only
 * Benjamin, the camera that follows him and the map columns streamed in as
 * he covers more ground change faster.
 *
 * Button: the controller's R2 trigger by default, or Select (Right Shift on
 * the keyboard). Neither is a button the game uses in the field (tested
 * 2026-12-07 in room $13: Y toggles the ally's AUTO/MANUAL flag $10A0, L and
 * R write $1031, A/B/X/START all act; SELECT changes nothing), and the SNES
 * pad has no L2/R2 at all, so the trigger comes from the host
 * (snesrecomp_host_pad_trigger_held). Y was the default until then and
 * flipped the ally to manual on every run. A file "run_button.txt" beside the
 * exe may name another: R2 or L2 (each also takes Select, so the keyboard
 * still runs), or one SNES button (B, Y, X, A, L, R, SELECT), or OFF. The
 * launcher writes it. */
#include "ffmq_run.h"
#include "ffmq_bridge.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common_rtl.h"
#include "host_paths.h"
#include "desktop/host_api.h"
#include "snes/snes.h"

extern Snes *g_snes;

enum { kRunSpeed = 2 };
static uint16_t s_mask = 0x004; /* runner pad order: B=1 Y=2 SELECT=4 ... */
static int s_trigger = 1;      /* -1 none, 0 L2, 1 R2 (player 1's controller) */
/* $1928 holds our speed; the counter seen at the previous frame; the doorway
 * redraw's row counter $1991 at the previous frame. */
typedef struct { int ours; int prev; int armed; uint16_t prev_pad; int comp; uint16_t prev_rows; } RunState;
static RunState s_run = {0, -1, 0, 0, 0, 0};
static const char *s_name = "R2";

void FfmqRunInitialize(void) {
    char path[1100], word[32] = "";
    if (!snesrecomp_exe_dir_path("run_button.txt", path, sizeof path)) return;
    FILE *f = fopen(path, "r");
    if (!f) return;
    if (fscanf(f, "%31s", word) != 1) word[0] = 0;
    fclose(f);
    static const struct { const char *name; uint16_t mask; int trigger; } k[] = {
        {"R2", 0x004, 1}, {"L2", 0x004, 0},
        {"B", 0x001, -1}, {"Y", 0x002, -1}, {"SELECT", 0x004, -1}, {"A", 0x100, -1},
        {"X", 0x200, -1}, {"L", 0x400, -1}, {"R", 0x800, -1}, {"OFF", 0, -1},
    };
    for (unsigned i = 0; i < sizeof k / sizeof k[0]; i++)
        if (!FfmqStrCaseCmp(word, k[i].name)) { s_mask = k[i].mask; s_trigger = k[i].trigger; s_name = k[i].name; return; }
}

const char *FfmqRunButtonName(void) { return s_name; }

void FfmqRunBeforeFrame(void) {
#ifdef FFMQ_RANDOMIZER
    /* A randomizer seed walks at its own speed (the randomizer's movement
     * hack makes every step 8 frames), and the run's step detection never
     * fires there; keep it fully out of the way. */
    return;
#endif
    if (!g_snes) return;
    /* Run-ahead rewinds WRAM after its speculative frames but not this file,
     * so they work on a copy of s_run taken at the first one; a real frame
     * drops the copy. Otherwise a step that ends in speculation leaves
     * ours 0 while the real $1928 still holds the run speed. */
    static RunState s_spec;
    static int s_spec_live;
    RunState *st = &s_run;
    if (RtlSpeculativeFrame()) {
        if (!s_spec_live) { s_spec = s_run; s_spec_live = 1; }
        st = &s_spec;
    } else {
        s_spec_live = 0;
    }
    /* The buttons the host latched for this frame. Under a poll replay
     * (FFMQ_POLLS) the host's are empty; the next recorded read stands in. */
    uint16_t pad = g_snes->input1_currentState;
    FfmqBridgePollNext(&pad);
    /* The trigger is live host state, the same on a speculative frame as on
     * the real one it predicts. */
    static int force = -1;   /* FFMQ_RUN_FORCE=1: held throughout (replaying a session without its trigger) */
    if (force < 0) { const char *e = getenv("FFMQ_RUN_FORCE"); force = e && *e == '1'; }
    const int held = force || (s_mask && (pad & s_mask)) || (s_trigger >= 0 && snesrecomp_host_pad_trigger_held(0, s_trigger));
    int want = held && (pad & 0x0F0); /* run + a direction */
    uint8_t speed = g_ram[0x1928], counter = g_ram[0x1926];
    const int prev = st->prev;
    const uint16_t prev_pad = st->prev_pad;
    const uint16_t rows = (uint16_t)(g_ram[0x1991] | g_ram[0x1992] << 8), prev_rows = st->prev_rows;
    st->prev = counter;
    st->prev_pad = pad;
    st->prev_rows = rows;
    if (st->comp) {
        /* The frame after a make-up frame (below): back to walking speed. */
        if (speed == 0) g_ram[0x1928] = 1;
        st->comp = 0;
        return;
    }
    if (st->ours && speed == kRunSpeed && prev - counter == 1) {
        /* Not the step loop that counts down by the speed: $01:97B4 and
         * $01:9DC0 (stairs, ice, scripted hops; Bone Dungeon, Aquaria)
         * DEC $1926 by one a frame but still move $1928 pixels, so speed 2
         * there moved this frame 2 pixels for a count of 1. The 2026-12-07
         * playtest: 1 to 7 pixels of drift per step, the map and its NPCs
         * off the grid until the next room. One frame at speed 0 (moves 0,
         * counts 1) makes the two frames 2 pixels, as walking them would,
         * and the rest of the step walks. */
        g_ram[0x1928] = 0;
        st->comp = 1;
        st->ours = 0;
        st->armed = 0;
        return;
    }
    if (st->ours && speed != kRunSpeed && speed != 1) st->ours = 0; /* a script took over */
    static const uint16_t kFacingBit[4] = {0x010, 0x080, 0x020, 0x040}; /* up right down left */
    const uint8_t facing = g_ram[0x0E8B];
    if (prev == 0x0F && counter == 0x0E && speed == 1) {
        /* A step's first frame: the player's own if $1929 is clear and it
         * goes the way the pad was held. The game read the pad on the frame
         * before (the one that started the step), so that frame's buttons
         * count too: a press that ends as the step begins still arms it. */
        st->armed = g_ram[0x1929] == 0 && facing < 4 && ((pad | prev_pad) & kFacingBit[facing]);
        /* A doorway that redraws the screen (the step loop at $01:93C8, e.g.
         * Doom Castle 4F's guard room): the step sets $1991 = 10 and draws
         * one 16-pixel row a frame, counting it down, while $1926 falls by
         * the speed. Walking gives it 16 frames for its 11 rows; a run step
         * has 9, so the last rows were never drawn and stayed from the view
         * before, a band across the room (issue #4). That step walks. */
        if (prev_rows == 0x000A && rows == 0x0009) st->armed = 0;
    } else if (st->armed && (g_ram[0x1929] != 0 || counter > 0x0E || prev - counter < 1 || prev - counter > 2)) {
        st->armed = 0;   /* the step ended, or something else owns $1926 now */
    }
    if (want && st->armed && counter >= 2 && counter <= 0x0E && !(counter & 1) && (speed == 1 || (speed == kRunSpeed && st->ours))) {
        /* Even and mid-step: exact (see above). Never when idle; the game
         * writes speed 1 at the next step's start anyway. */
        g_ram[0x1928] = kRunSpeed;
        st->ours = 1;
    } else if (st->ours) {
        /* Released, or the counter is 0: the step's last tick runs at speed
         * 1, so the counter ends on $FF exactly as walking leaves it. */
        if (speed == kRunSpeed) g_ram[0x1928] = 1;
        st->ours = 0;
    }
}
