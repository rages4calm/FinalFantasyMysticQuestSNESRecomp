/*
 * Playtest diagnostics, after Illusion of Gaia's owner-playtest method.
 *
 * Off unless a file "diagnostics/on.txt" exists beside the executable, or
 * FFMQ_DIAG_DIR names an output folder (the gap sweep uses that). When on:
 *
 *   B key      a bug mark: saves diagnostics/mark-<id>.sav (a save state of
 *              this moment), diagnostics/mark-<id>.bmp (the frame on screen)
 *              and a MARK line with map and position in the session log.
 *              Play is not paused. The window title says "marked".
 *   session    diagnostics/session-<t>.txt: one line per map change (frame,
 *              map id $0E88, x $0E89, y $0E8A, facing $0E8B) and every mark.
 *   gaps       diagnostics/gaps-<t>.txt: every opcode the interpreter ran,
 *              keyed by pc/m/x, with a count, the first frame, the map it was
 *              first seen on, how it was entered (call / native / jump /
 *              return / cont) and the interpreted pc that ran before it.
 *              tools/playtest_gaps.py sorts these against the build's
 *              program manifest into real native gaps and expected LLE.
 *
 * Files are rewritten every 30 s and at exit, so a crash loses at most that.
 */
#include "ffmq_playtest.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <direct.h>
#define ffmq_mkdir(p) _mkdir(p)
#else
#include <sys/stat.h>
#define ffmq_mkdir(p) mkdir(p, 0755)
#endif
#include "desktop/sdl_compat.h"

#include "common_rtl.h"
#include "cpu_state.h"
#include "host_paths.h"
#include "snes/ppu.h"

extern Ppu *g_ppu;
extern void (*g_interp_bridge_pc_hook)(uint32_t pc24, int m_flag, int x_flag);

static int s_on;
static char s_dir[1100];
static long long s_session;
static FILE *s_log;

static void DiagPath(char *out, size_t n, const char *leaf) { snprintf(out, n, "%s/%s", s_dir, leaf); }

/* ---- interpreter residue -------------------------------------------- */

enum { kSlots = 1 << 16, kEntryCall = 1, kEntryNative = 2, kEntryCont = 4, kEntryJump = 8, kEntryReturn = 16 };
typedef struct {
    uint32_t key; /* (pc24 << 2 | m << 1 | x) + 1; 0 = empty */
    uint32_t first_frame;
    uint64_t count;
    uint32_t site; /* the interpreted pc before the first call entry */
    uint8_t map, px, py, entry;
} GapSlot;
static GapSlot *s_gaps;
static unsigned s_gap_used;
static void (*s_prev_pc_hook)(uint32_t, int, int);
static uint32_t s_last_pc = 0xFFFFFFFF;
static uint64_t s_last_mc;
static int s_last_write;

static int ReadOpcode(uint32_t pc24, uint8_t *out) {
    uint8_t bank = (uint8_t)(pc24 >> 16);
    uint16_t addr = (uint16_t)pc24;
    if (bank == 0x7E || bank == 0x7F) { *out = g_ram[pc24 & 0x1FFFF]; return 1; }
    if ((bank & 0x7F) < 0x40 && addr < 0x2000) { *out = g_ram[addr]; return 1; }
    if ((bank & 0x7F) < 0x40 && addr < 0x8000) return 0;
    const uint8 *p = RomPtr(pc24);
    if (!p) return 0;
    *out = *p;
    return 1;
}

static void GapsWrite(void) {
    if (!s_gaps) return;
    char path[1200], leaf[64];
    snprintf(leaf, sizeof leaf, "gaps-%lld.txt", s_session);
    DiagPath(path, sizeof path, leaf);
    FILE *f = fopen(path, "w");
    if (!f) return;
    fprintf(f, "# pc24 m x count first_frame map x y entry(1=call,2=native,4=cont,8=jump,16=return) from(first pc before, or call site)\n");
    for (unsigned i = 0; i < kSlots; i++) {
        const GapSlot *g = &s_gaps[i];
        if (!g->key) continue;
        uint32_t v = g->key - 1u;
        fprintf(f, "%06X %u %u %llu %u %02X %02X %02X %u %06X\n", (unsigned)(v >> 2), (v >> 1) & 1u, v & 1u,
                (unsigned long long)g->count, g->first_frame, g->map, g->px, g->py, g->entry, (unsigned)g->site);
    }
    fclose(f);
}

static void GapHook(uint32_t pc24, int m, int x) {
    if (s_prev_pc_hook) s_prev_pc_hook(pc24, m, x);
    uint8_t entry = kEntryCont;
    uint32_t site = 0;
    const uint64_t mc = g_cpu.master_cycles;
    /* A long silence since the last interpreted opcode means compiled code (or
     * a frame boundary) ran in between: this opcode is where the interpreter
     * was entered. 2000 master clocks is far above any single instruction. */
    if (s_last_pc == 0xFFFFFFFF || mc - s_last_mc > 2000 || mc < s_last_mc) entry = kEntryNative;
    if (s_last_pc != 0xFFFFFFFF) {
        uint8_t op;
        if (ReadOpcode(s_last_pc, &op)) {
            if (op == 0x20 || op == 0x22 || op == 0xFC) {
                uint32_t ret = (s_last_pc & 0xFF0000) | (uint16_t)(s_last_pc + (op == 0x22 ? 4 : 3));
                if (pc24 != ret) entry = kEntryCall;
            } else if (op == 0x4C || op == 0x5C || op == 0x6C || op == 0x7C || op == 0xDC) {
                entry |= kEntryJump;
            } else if (op == 0x60 || op == 0x6B || op == 0x40) {
                entry |= kEntryReturn;
            }
        }
        site = s_last_pc;
    }
    s_last_pc = pc24;
    s_last_mc = mc;

    const uint32_t key = ((pc24 << 2) | (m ? 2u : 0) | (x ? 1u : 0)) + 1u;
    unsigned slot = (key * 2654435761u) >> 16;
    for (unsigned n = 0; n < 128; n++, slot = (slot + 1u) & (kSlots - 1u)) {
        GapSlot *g = &s_gaps[slot];
        if (g->key == key) {
            g->count++;
            if ((entry & kEntryCall) && !(g->entry & kEntryCall)) g->site = site; /* keep a call's site */
            g->entry |= entry;
            break;
        }
        if (!g->key) {
            if (s_gap_used >= kSlots - kSlots / 8) break; /* table full: drop, never stall */
            s_gap_used++;
            g->key = key;
            g->count = 1;
            g->first_frame = (uint32_t)snes_frame_counter;
            g->map = g_ram[0x0E88]; g->px = g_ram[0x0E89]; g->py = g_ram[0x0E8A];
            g->entry = entry;
            g->site = site;
            break;
        }
    }
}

/* ---- marks ------------------------------------------------------------ */

static int s_mark_pending;
static unsigned s_mark_id;
static int s_title_frames;
static char s_title[256];

static void WriteBmp(const char *path) {
    if (!g_ppu || !g_ppu->renderBuffer) return;
    const int w = 256 + g_ppu->extraFrameLeft + g_ppu->extraFrameRight, h = 224;
    const uint32_t row = (uint32_t)w * 3u, pad = (4u - row % 4u) % 4u, img = (row + pad) * (uint32_t)h;
    FILE *f = fopen(path, "wb");
    if (!f) return;
    uint8_t hd[54] = {'B', 'M'};
    const uint32_t fsz = 54 + img;
    memcpy(hd + 2, &fsz, 4);
    hd[10] = 54; hd[14] = 40;
    memcpy(hd + 18, &w, 4);
    memcpy(hd + 22, &h, 4);
    hd[26] = 1; hd[28] = 24;
    memcpy(hd + 34, &img, 4);
    fwrite(hd, 1, 54, f);
    uint8_t *line = malloc(row + pad);
    if (line) {
        memset(line, 0, row + pad);
        for (int y = h - 1; y >= 0; y--) {
            const uint8_t *src = g_ppu->renderBuffer + (size_t)y * g_ppu->renderPitch;
            for (int x = 0; x < w; x++) { /* BGRX in memory -> BGR */
                line[x * 3 + 0] = src[x * 4 + 0];
                line[x * 3 + 1] = src[x * 4 + 1];
                line[x * 3 + 2] = src[x * 4 + 2];
            }
            fwrite(line, 1, row + pad, f);
        }
        free(line);
    }
    fclose(f);
}

static void SetTitle(const char *text) {
    SDL_Window *win = SDL_GetKeyboardFocus();
    if (!win) return;
    if (!s_title[0]) snprintf(s_title, sizeof s_title, "%s", SDL_GetWindowTitle(win));
    SDL_SetWindowTitle(win, text ? text : s_title);
}

/* ---- public ----------------------------------------------------------- */

void FfmqPlaytestInitialize(void) {
    const char *env = getenv("FFMQ_DIAG_DIR");
    if (env && *env) {
        snprintf(s_dir, sizeof s_dir, "%s", env);
        ffmq_mkdir(s_dir);
        s_on = 1;
    } else {
        char on[1100];
        if (snesrecomp_exe_dir_path("diagnostics/on.txt", on, sizeof on)) {
            FILE *probe = fopen(on, "r");
            if (probe) {
                fclose(probe);
                s_on = 1;
                snesrecomp_exe_dir_path("diagnostics", s_dir, sizeof s_dir);
            }
        }
    }
    if (!s_on) return;
    s_session = (long long)time(NULL);
    char path[1200], leaf[64];
    snprintf(leaf, sizeof leaf, "session-%lld.txt", s_session);
    DiagPath(path, sizeof path, leaf);
    s_log = fopen(path, "w");
    if (s_log) fprintf(s_log, "# frame event map x y facing [mark files]\n");
    if (!getenv("FFMQ_DIAG_NOGAPS")) {
        s_gaps = calloc(kSlots, sizeof *s_gaps);
        if (s_gaps) {
            s_prev_pc_hook = g_interp_bridge_pc_hook;
            g_interp_bridge_pc_hook = GapHook;
            atexit(GapsWrite);
        }
    }
    fprintf(stderr, "[ffmq-diag] playtest logging on: %s\n", s_dir);
}

void FfmqPlaytestBeforeFrame(void) {
    if (!s_on) return;
    static int map = -1, held;
    if (g_ram[0x0E88] != map) {
        map = g_ram[0x0E88];
        if (s_log) {
            fprintf(s_log, "%d MAP %02X %02X %02X %02X\n", snes_frame_counter, map, g_ram[0x0E89], g_ram[0x0E8A], g_ram[0x0E8B]);
            fflush(s_log);
        }
    }
#if SNESRECOMP_SDL3
    const bool *keys = SDL_GetKeyboardState(NULL);
#else
    const Uint8 *keys = SDL_GetKeyboardState(NULL);
#endif
    int down = keys && keys[SDL_SCANCODE_B];
    /* FFMQ_DIAG_MARK_AT=N: a mark at frame N, for headless tests of this path. */
    static long mark_at = -2;
    if (mark_at == -2) { const char *e = getenv("FFMQ_DIAG_MARK_AT"); mark_at = e ? atol(e) : -1; }
    if (mark_at >= 0 && snes_frame_counter == mark_at) down = 1;
    if (down && !held) {
        unsigned id = (unsigned)time(NULL);
        if (id <= s_mark_id) id = s_mark_id + 1;
        s_mark_id = id;
        char path[1200], leaf[64];
        snprintf(leaf, sizeof leaf, "mark-%u.sav", id);
        DiagPath(path, sizeof path, leaf);
        RtlSaveSnapshot(path);
        s_mark_pending = 1; /* the screenshot is this frame, once drawn */
        if (s_log) {
            fprintf(s_log, "%d MARK %02X %02X %02X %02X mark-%u.sav mark-%u.bmp\n", snes_frame_counter, g_ram[0x0E88],
                    g_ram[0x0E89], g_ram[0x0E8A], g_ram[0x0E8B], id, id);
            fflush(s_log);
        }
        GapsWrite();
        char t[96];
        snprintf(t, sizeof t, "FFMQ - MARKED #%u (map %02X)", id, g_ram[0x0E88]);
        SetTitle(t);
        s_title_frames = 120;
    }
    held = down;
    if (s_title_frames && --s_title_frames == 0) SetTitle(NULL);
    if (snes_frame_counter - s_last_write >= 1800 || snes_frame_counter < s_last_write) {
        s_last_write = snes_frame_counter;
        GapsWrite();
    }
}

void FfmqPlaytestAfterDraw(void) {
    if (!s_on || !s_mark_pending) return;
    s_mark_pending = 0;
    char path[1200], leaf[64];
    snprintf(leaf, sizeof leaf, "mark-%u.bmp", s_mark_id);
    DiagPath(path, sizeof path, leaf);
    WriteBmp(path);
}
