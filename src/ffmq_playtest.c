/*
 * Playtest diagnostics, after Illusion of Gaia's owner-playtest method.
 *
 * Off unless a file "diagnostics/on.txt" exists beside the executable, or
 * FFMQ_DIAG_DIR names an output folder (the gap sweep uses that). When on:
 *
 *   B key      a bug mark: saves diagnostics/mark-<id>.sav (a save state of
 *              this moment), diagnostics/mark-<id>.bmp (the frame on screen)
 *              and a MARK line with map and position in the session log.
 *              Marks are numbered from 1 in each session: "MARK 3" shows on
 *              screen for 1.5 s and the log line ends in "#3", so a note that
 *              says "mark 3" finds its files. Play is not paused.
 *   session    diagnostics/session-<t>.txt: a header (build: exe size, date
 *              and MD5; run button; the start SRAM; config.ini), then one
 *              line per map change (frame, map id $0E88, x $0E89, y $0E8A,
 *              facing $0E8B), every mark, resume and checkpoint.
 *   start SRAM diagnostics/start-<t>.srm: saves/save.srm as it was at launch,
 *              which a power-on replay of the session starts from.
 *   gaps       diagnostics/gaps-<t>.txt: every opcode the interpreter ran,
 *              keyed by pc/m/x, with a count, the first frame, the map it was
 *              first seen on, how it was entered (call / native / jump /
 *              return / cont) and the interpreted pc that ran before it.
 *              tools/playtest_gaps.py sorts these against the build's
 *              program manifest into real native gaps and expected LLE.
 *
 *   inputs     diagnostics/inputs-<t>.txt: player 1's buttons, one line per
 *              change, in --input-script format ("<frame> BUTTONS"). With the
 *              saves the session started from, a run from power-on replays
 *              the session exactly. After a rewind, state load or reset the
 *              first normal frame saves resume-<t>-<frame>.sav and starts
 *              inputs-<t>-from-<frame>.txt (frames counted from that load),
 *              so every stretch of play replays, however it was started.
 *
 *   pad reads  diagnostics/polls-<t>.txt: "frame pad" for every frame whose
 *              input the game read ($00:8BA0's LDA $4218), the format the
 *              bsnes oracle writes with ORACLE_POLLS and reads with
 *              ORACLE_POLLS_IN, and the port reads with FFMQ_POLLS. A session
 *              started from power-on replays on bsnes read for read, which
 *              frame-fed input cannot do (sub-frame timing moves a game read
 *              across a frame boundary now and then; HANDOFF.md).
 *   hashes     diagnostics/hashes-<t>.txt: "frame fnv32(WRAM) map x y" once
 *              a second. A replay that writes its own hashes shows the first
 *              second it went somewhere else.
 *   checkpoints diagnostics/check-<t>-<frame>.sav every 10 minutes of play,
 *              so a replay can start near any moment.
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
#include "snes_runahead.h"
#include "cpu_state.h"
#include "ffmq_run.h"
#include "host_paths.h"
#include "snes/interp_bridge.h"
#include "snes/ppu.h"

extern Ppu *g_ppu;
extern void (*g_interp_bridge_pc_hook)(uint32_t pc24, int m_flag, int x_flag);
extern int g_interp_bridge_pc_hook_aot;

static int s_on;
static char s_dir[1100];
static long long s_session;
static FILE *s_log;

static void DiagPath(char *out, size_t n, const char *leaf) { snprintf(out, n, "%s/%s", s_dir, leaf); }

/* ---- input recording ------------------------------------------------ */

#include "snes/snes.h"
extern Snes *g_snes;

static FILE *s_inputs;
static FILE *s_polls;  /* pad reads */
static FILE *s_hashes; /* WRAM hash once a second */
static int s_jumping;  /* inside a rewind / state load: log nothing */

static void InputsOpen(void) {
    char path[1200], leaf[64];
    snprintf(leaf, sizeof leaf, "inputs-%lld.txt", s_session);
    DiagPath(path, sizeof path, leaf);
    s_inputs = fopen(path, "w");
    if (s_inputs)
        fprintf(s_inputs, "# player 1 buttons, --input-script format; replay from power-on\n"
                          "# with start-%lld.srm (the SRAM this session started from) as saves/save.srm\n", s_session);
}

static void InputsWrite(FILE *f, uint32_t label, uint16_t w) {
    static const char *const kNames[12] = {"B", "Y", "SELECT", "START", "UP", "DOWN",
                                           "LEFT", "RIGHT", "A", "X", "L", "R"};
    fprintf(f, "%u ", label);
    if (!w) fputc('-', f);
    for (int i = 0, first = 1; i < 12; i++)
        if (w & (1u << i)) { fprintf(f, "%s%s", first ? "" : "+", kNames[i]); first = 0; }
    fputc('\n', f);
}

/* After a rewind, state load or reset the power-on replay is broken, so the
 * first normal frame after one saves resume-<t>-<frame>.sav (this moment)
 * and starts inputs-<t>-from-<frame>.txt, whose frames count from that
 * load: script `loadstate` of the .sav, then that file as --input-script.
 * A rewind jumps every frame while F12 is held; only the point where play
 * carries on is saved. */
static FILE *s_seg;
static uint32_t s_seg_base;

static void InputsResume(uint32_t frame, uint32_t from) {
    char path[1200], sav[96], seg[96];
    snprintf(sav, sizeof sav, "resume-%lld-%u.sav", s_session, frame);
    snprintf(seg, sizeof seg, "inputs-%lld-from-%u.txt", s_session, frame);
    DiagPath(path, sizeof path, sav);
    RtlSaveSnapshot(path);
    if (s_seg) fclose(s_seg);
    DiagPath(path, sizeof path, seg);
    s_seg = fopen(path, "w");
    s_seg_base = frame;
    if (s_seg)
        fprintf(s_seg, "# player 1 buttons from frame %u, counted from the load:\n"
                       "# script `loadstate` of %s, then this file as --input-script\n", frame, sav);
    fprintf(s_inputs, "# JUMP %u -> %u (rewind, state load or reset); continued in %s from %s\n",
            from, frame, seg, sav);
    if (s_polls) fprintf(s_polls, "# JUMP %u -> %u: reads after this follow %s, not power-on\n", from, frame, sav);
    if (s_log) { fprintf(s_log, "%u RESUME from %u %s %s\n", frame, from, sav, seg); fflush(s_log); }
}

/* Called before each frame: the pad word the engine latched for the frame
 * that just ran is still in input1_currentState. The script numbers that
 * frame snes_frame_counter + 1 (checked: record, replay, identical WRAM). */
static void InputsRecord(void) {
    static int have_last, jumped;
    static uint16_t last;
    static uint32_t last_frame, jump_from;
    if (!s_inputs || !g_snes) return;
    const uint32_t frame = (uint32_t)snes_frame_counter;
    if (frame == 0) return;
    if (last_frame && frame != last_frame + 1) {
        if (!jumped) jump_from = last_frame;
        jumped = 1;
        have_last = 0;
    } else if (jumped) {
        jumped = 0;
        InputsResume(frame, jump_from);
    }
    last_frame = frame;
    s_jumping = jumped;
    if (jumped) return;
    const uint16_t w = (uint16_t)(g_snes->input1_currentState & 0xFFF);
    if (have_last && w == last) return;
    have_last = 1;
    last = w;
    InputsWrite(s_inputs, frame + 1, w);  /* the script counts that frame as counter + 1 */
    if (s_seg) InputsWrite(s_seg, frame + 1 - s_seg_base, w);
    static unsigned lines;
    if ((++lines & 63) == 0) { fflush(s_inputs); if (s_seg) fflush(s_seg); }
}

static void InputsClose(void) {
    if (s_polls) { fclose(s_polls); s_polls = NULL; }
    if (s_hashes) { fclose(s_hashes); s_hashes = NULL; }
    if (s_seg) { fclose(s_seg); s_seg = NULL; }
    if (s_inputs) { fflush(s_inputs); fclose(s_inputs); s_inputs = NULL; }
}

/* ---- pad reads ------------------------------------------------------- */

/* The game reads the pad in one routine, $00:8BA0, through one of three
 * LDA $4218 (ffmq_bridge.c). One line per read, labelled with the frame it
 * happened in (the oracle's 0-based movie frame). The bridge registers its
 * own hook on the same PCs first, so under FFMQ_POLLS this logs what it fed. */

static void PollHook(CpuState *cpu, uint32_t pc24) {
    (void)cpu; (void)pc24;
    if (!s_polls || !g_snes || s_jumping || RtlSpeculativeFrame()) return;
    fprintf(s_polls, "%u %x\n", (uint32_t)snes_frame_counter, (unsigned)(g_snes->input1_currentState & 0xFFF));
}

static void PollsOpen(void) {
    char path[1200], leaf[64];
    snprintf(leaf, sizeof leaf, "polls-%lld.txt", s_session);
    DiagPath(path, sizeof path, leaf);
    s_polls = fopen(path, "w");
    if (!s_polls) return;
    interp_bridge_add_pre_opcode_hook(0x008BC2, PollHook);
    interp_bridge_add_pre_opcode_hook(0x008BC7, PollHook);
    interp_bridge_add_pre_opcode_hook(0x008BDF, PollHook);
}

/* ---- hashes and checkpoints ------------------------------------------- */

static uint32_t WramHash(void) {
    uint32_t h = 2166136261u;
    for (uint32_t i = 0; i < 0x20000; i++) h = (h ^ g_ram[i]) * 16777619u;
    return h;
}

static void HashesAndChecks(void) {
    static int last_hash = -1, last_check = -1;
    const int f = snes_frame_counter;
    if (s_jumping || f <= 0) return;
    if (last_hash < 0 || f < last_hash) last_hash = f - (f % 60);
    if (last_check < 0 || f < last_check) last_check = f;
    if (s_hashes && f - last_hash >= 60) {
        last_hash = f - (f % 60);
        fprintf(s_hashes, "%d %08X %02X %02X %02X\n", f, WramHash(), g_ram[0x0E88], g_ram[0x0E89], g_ram[0x0E8A]);
    }
    static int every; /* FFMQ_DIAG_CHECK_EVERY=frames, for tests of this path */
    if (!every) { const char *e = getenv("FFMQ_DIAG_CHECK_EVERY"); every = e && atoi(e) > 0 ? atoi(e) : 36000; }
    if (f - last_check >= every) { /* 10 minutes */
        last_check = f;
        char path[1200], leaf[96];
        snprintf(leaf, sizeof leaf, "check-%lld-%d.sav", s_session, f);
        DiagPath(path, sizeof path, leaf);
        RtlSaveSnapshot(path);
        if (s_log) { fprintf(s_log, "%d CHECK %02X %02X %02X %02X %s\n", f, g_ram[0x0E88], g_ram[0x0E89], g_ram[0x0E8A], g_ram[0x0E8B], leaf); fflush(s_log); }
    }
}

/* ---- session header --------------------------------------------------- */

#ifdef _WIN32
#include <windows.h>
#include <wincrypt.h>
static int FileMd5(const char *path, char out[33]) {
    HCRYPTPROV prov = 0; HCRYPTHASH hash = 0; int ok = 0;
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    if (CryptAcquireContextA(&prov, NULL, NULL, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT) &&
        CryptCreateHash(prov, CALG_MD5, 0, 0, &hash)) {
        static unsigned char buf[1 << 16];
        size_t n;
        ok = 1;
        while ((n = fread(buf, 1, sizeof buf, f)) > 0)
            if (!CryptHashData(hash, buf, (DWORD)n, 0)) { ok = 0; break; }
        unsigned char d[16]; DWORD dl = 16;
        if (ok && CryptGetHashParam(hash, HP_HASHVAL, d, &dl, 0))
            for (int i = 0; i < 16; i++) snprintf(out + i * 2, 3, "%02x", d[i]);
        else ok = 0;
    }
    if (hash) CryptDestroyHash(hash);
    if (prov) CryptReleaseContext(prov, 0);
    fclose(f);
    return ok;
}
#else
static int FileMd5(const char *path, char out[33]) { (void)path; (void)out; return 0; }
#endif

static long CopyFileBytes(const char *from, const char *to) {
    FILE *a = fopen(from, "rb");
    if (!a) return -1;
    FILE *b = fopen(to, "wb");
    long total = 0;
    if (b) {
        char buf[8192]; size_t n;
        while ((n = fread(buf, 1, sizeof buf, a)) > 0) { fwrite(buf, 1, n, b); total += (long)n; }
        fclose(b);
    }
    fclose(a);
    return b ? total : -1;
}

static long s_start_srm = -2; /* bytes copied, -1 none */

static void StartSramCopy(void) {
    char from[1100], to[1200], leaf[64];
    snprintf(leaf, sizeof leaf, "start-%lld.srm", s_session);
    DiagPath(to, sizeof to, leaf);
    s_start_srm = snesrecomp_exe_dir_path("saves/save.srm", from, sizeof from) ? CopyFileBytes(from, to) : -1;
}

static void HeaderFile(const char *leaf) {
    char path[1100];
    if (!snesrecomp_exe_dir_path(leaf, path, sizeof path)) return;
    FILE *f = fopen(path, "r");
    if (!f) { fprintf(s_log, "# %s: none\n", leaf); return; }
    char line[512];
    while (fgets(line, sizeof line, f)) {
        size_t n = strlen(line);
        while (n && (line[n - 1] == '\n' || line[n - 1] == '\r' || line[n - 1] == ' ')) line[--n] = 0;
        if (!n || line[0] == '#' || line[0] == ';') continue;
        fprintf(s_log, "# %s: %s\n", leaf, line);
    }
    fclose(f);
}

/* Written at the first frame, once the run button and config are read. */
static void SessionHeader(void) {
    if (!s_log) return;
    time_t now = (time_t)s_session;
    char when[64]; strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", localtime(&now));
    fprintf(s_log, "# session %lld, started %s\n", s_session, when);
#ifndef SNES_GAME_VERSION
#define SNES_GAME_VERSION "dev"
#endif
    char exe[1100] = "", md5[33] = "?";
#ifdef _WIN32
    GetModuleFileNameA(NULL, exe, sizeof exe);
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (exe[0] && GetFileAttributesExA(exe, GetFileExInfoStandard, &fa)) {
        SYSTEMTIME st; FileTimeToSystemTime(&fa.ftLastWriteTime, &st);
        FileMd5(exe, md5);
        fprintf(s_log, "# build %s, exe %lu bytes, written %04u-%02u-%02u %02u:%02u:%02u UTC, md5 %s\n", SNES_GAME_VERSION,
                (unsigned long)fa.nFileSizeLow, st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, md5);
    } else
#endif
        fprintf(s_log, "# build %s\n", SNES_GAME_VERSION);
    fprintf(s_log, "# run button: %s\n", FfmqRunButtonName());
    if (s_start_srm >= 0) fprintf(s_log, "# start SRAM: start-%lld.srm (%ld bytes, saves/save.srm at launch)\n", s_session, s_start_srm);
    else fprintf(s_log, "# start SRAM: none (no saves/save.srm at launch)\n");
    HeaderFile("config.ini");
    HeaderFile("run_button.txt");
    fprintf(s_log, "# frame event map x y facing [files] [#mark]\n");
    fflush(s_log);
}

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
    /* A region-paced compiled instruction reports here too: not interpreter
     * work. The next interpreted opcode then counts as entered from compiled
     * code. */
    if (g_interp_bridge_pc_hook_aot) { s_last_pc = 0xFFFFFFFF; return; }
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
static unsigned s_mark_n; /* 1, 2, 3 ... in this session */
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

/* ---- sampling profiler (FFMQ_PROF=path) ---------------------------------
 * Diagnostic only. A thread samples the main thread's instruction pointer
 * about every millisecond; at exit it writes "rva count" lines, which
 * tools/prof_report.py maps to function names with llvm-nm. */
#ifdef _WIN32
#include <windows.h>
static HANDLE s_prof_thread_target;
static volatile LONG s_prof_stop;
static uint64_t *s_prof_rva;
static uint32_t *s_prof_cnt;
enum { kProfSlots = 1 << 20 };
static char s_prof_path[1100];
static DWORD WINAPI ProfThread(LPVOID arg) {
    (void)arg;
    uintptr_t base = (uintptr_t)GetModuleHandleA(NULL);
    while (!s_prof_stop) {
        Sleep(1);
        if (SuspendThread(s_prof_thread_target) == (DWORD)-1) continue;
        CONTEXT c; memset(&c, 0, sizeof c); c.ContextFlags = CONTEXT_FULL;
        if (GetThreadContext(s_prof_thread_target, &c)) {
            uint64_t ip = (uint64_t)c.Rip;
            uint64_t rva = ip >= base && ip - base < 0x7FFFFFFF ? ip - base : ip | (1ull << 63);
            if (rva >> 63) {
                /* Outside the exe: unwind to the first exe frame and charge
                 * the sample to it (bit 62 marks "time spent in a callee DLL"). */
                CONTEXT u = c;
                for (int d = 0; d < 32; d++) {
                    DWORD64 img = 0; PVOID hd; DWORD64 est[2];
                    PRUNTIME_FUNCTION fe = RtlLookupFunctionEntry(u.Rip, &img, NULL);
                    if (!fe) { u.Rip = *(DWORD64 *)u.Rsp; u.Rsp += 8; }
                    else RtlVirtualUnwind(UNW_FLAG_NHANDLER, img, u.Rip, fe, &u, &hd, est, NULL);
                    if (!u.Rip) break;
                    if (u.Rip >= base && u.Rip - base < 0x7FFFFFFF) { rva = (u.Rip - base) | (1ull << 62); break; }
                }
            }
            uint32_t h = (uint32_t)((rva ^ (rva >> 29)) * 2654435761u) & (kProfSlots - 1);
            while (s_prof_cnt[h] && s_prof_rva[h] != rva) h = (h + 1) & (kProfSlots - 1);
            s_prof_rva[h] = rva; s_prof_cnt[h]++;
        }
        ResumeThread(s_prof_thread_target);
    }
    return 0;
}
/* Frame-time histogram, host time between BeforeFrame calls (ms buckets). */
static int s_prof_on;
static unsigned s_ft_hist[64];
static double s_ft_max;
static int s_ft_max_frame, s_ft_frame;
static void ProfFrame(void) {
    static LARGE_INTEGER last, freq;
    LARGE_INTEGER now; QueryPerformanceCounter(&now);
    if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
    s_ft_frame++;
    if (last.QuadPart && s_ft_frame > 130) {
        double ms = 1000.0 * (double)(now.QuadPart - last.QuadPart) / (double)freq.QuadPart;
        s_ft_hist[ms < 63 ? (int)ms : 63]++;
        if (ms > s_ft_max) { s_ft_max = ms; s_ft_max_frame = s_ft_frame; }
    }
    last = now;
}
static void ProfWrite(void) {
    s_prof_stop = 1;
    Sleep(5);
    FILE *f = fopen(s_prof_path, "w");
    if (!f) return;
    fprintf(f, "# frametime max %.2f ms at frame %d; hist", s_ft_max, s_ft_max_frame);
    for (int i = 0; i < 64; i++) if (s_ft_hist[i]) fprintf(f, " %d:%u", i, s_ft_hist[i]);
    fprintf(f, "\n");
    for (unsigned i = 0; i < kProfSlots; i++)
        if (s_prof_cnt[i]) {
            uint64_t r = s_prof_rva[i];
            if (!(r >> 63)) { fprintf(f, "%08X %u\n", (unsigned)r, s_prof_cnt[i]); continue; }
            HMODULE m = NULL; char name[MAX_PATH] = "?";
            if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                   (LPCSTR)(uintptr_t)(r & ~(1ull << 63)), &m))
                GetModuleFileNameA(m, name, sizeof name);
            const char *leaf = strrchr(name, '\\');
            fprintf(f, "MOD %s %u\n", leaf ? leaf + 1 : name, s_prof_cnt[i]);
        }
    fclose(f);
}
static void ProfStart(void) {
    const char *p = getenv("FFMQ_PROF");
    if (!p || !*p) return;
    snprintf(s_prof_path, sizeof s_prof_path, "%s", p);
    s_prof_rva = calloc(kProfSlots, sizeof *s_prof_rva);
    s_prof_cnt = calloc(kProfSlots, sizeof *s_prof_cnt);
    if (!s_prof_rva || !s_prof_cnt) return;
    s_prof_on = 1;
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &s_prof_thread_target,
                    THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, 0);
    atexit(ProfWrite);
    CreateThread(NULL, 0, ProfThread, NULL, 0, NULL);
}
#else
static void ProfStart(void) {}
#endif

/* ---- public ----------------------------------------------------------- */

void FfmqPlaytestInitialize(void) {
    ProfStart();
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
    StartSramCopy(); /* the header is written at the first frame */
    if (!getenv("FFMQ_DIAG_NOGAPS")) {
        s_gaps = calloc(kSlots, sizeof *s_gaps);
        if (s_gaps) {
            s_prev_pc_hook = g_interp_bridge_pc_hook;
            g_interp_bridge_pc_hook = GapHook;
            atexit(GapsWrite);
        }
    }
    InputsOpen();
    PollsOpen();
    snprintf(leaf, sizeof leaf, "hashes-%lld.txt", s_session);
    DiagPath(path, sizeof path, leaf);
    s_hashes = fopen(path, "w");
    if (s_hashes) fprintf(s_hashes, "# frame fnv1a32(WRAM 128 KiB) map x y, once a second\n");
    atexit(InputsClose);
    fprintf(stderr, "[ffmq-diag] playtest logging on: %s\n", s_dir);
}

/* FFMQ_RAMDUMP="first last path": append WRAM $0000-$1FFF of each frame in
 * [first, last] to path (8 KiB per frame). Research aid. */
static void RamDumpFrame(void) {
    static int init, first, last, frame; static FILE *f;
    if (!init) {
        init = 1;
        const char *e = getenv("FFMQ_RAMDUMP");
        char path[1100];
        if (e && sscanf(e, "%d %d %1099[^\n]", &first, &last, path) == 3) f = fopen(path, "wb");
    }
    frame++;
    if (f && frame >= first && frame <= last) { fwrite(g_ram, 1, 0x2000, f); fflush(f); }
}

void FfmqPlaytestBeforeFrame(void) {
    RamDumpFrame();
#ifdef _WIN32
    if (s_prof_on) ProfFrame();
#endif
    if (!s_on) return;
    static int header;
    if (!header) { header = 1; SessionHeader(); }
    InputsRecord();
    HashesAndChecks();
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
    /* (a comma list marks at each frame) */
    static const char *mark_at;
    static int mark_init;
    if (!mark_init) { mark_init = 1; mark_at = getenv("FFMQ_DIAG_MARK_AT"); }
    for (const char *e = mark_at; e && *e; ) {
        if (atol(e) == snes_frame_counter) { down = 1; held = 0; break; }
        e = strchr(e, ','); if (e) e++;
    }
    if (down && !held) {
        unsigned id = (unsigned)time(NULL);
        if (id <= s_mark_id) id = s_mark_id + 1;
        s_mark_id = id;
        s_mark_n++;
        char path[1200], leaf[64];
        snprintf(leaf, sizeof leaf, "mark-%u.sav", id);
        DiagPath(path, sizeof path, leaf);
        RtlSaveSnapshot(path);
        s_mark_pending = 1; /* the screenshot is this frame, once drawn */
        if (s_log) {
            fprintf(s_log, "%d MARK %02X %02X %02X %02X mark-%u.sav mark-%u.bmp #%u\n", snes_frame_counter, g_ram[0x0E88],
                    g_ram[0x0E89], g_ram[0x0E8A], g_ram[0x0E8B], id, id, s_mark_n);
            fflush(s_log);
        }
        GapsWrite();
        if (s_inputs) fflush(s_inputs);
        if (s_polls) fflush(s_polls);
        if (s_hashes) fflush(s_hashes);
        char t[96];
        snprintf(t, sizeof t, "FFMQ - MARK %u (map %02X)", s_mark_n, g_ram[0x0E88]);
        SetTitle(t);
        s_title_frames = 120;
    }
    held = down;
    if (s_title_frames && --s_title_frames == 0) SetTitle(NULL);
    if (snes_frame_counter - s_last_write >= 1800 || snes_frame_counter < s_last_write) {
        s_last_write = snes_frame_counter;
        GapsWrite();
        if (s_inputs) fflush(s_inputs);
        if (s_polls) fflush(s_polls);
        if (s_hashes) fflush(s_hashes);
    }
}

/* On-screen confirmation: "MARK n" in a yellow-bordered box at the top of
 * the picture for 1.5 s (the window title is invisible in fullscreen). Drawn
 * into the frame after the screenshot is taken, so the screenshot is clean. */
static int s_banner;
static unsigned s_banner_n;
static const uint8_t kGlyphs[14][7] = { /* 5x7: M A R K, then 0-9 */
    {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11}, {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11},
    {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11}, {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11},
    {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}, {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E},
    {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F}, {0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E},
    {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}, {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E},
    {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E}, {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08},
    {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}, {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C}};
static void Px(int x, int y, uint32_t c) {
    const int w = 256 + g_ppu->extraFrameLeft + g_ppu->extraFrameRight;
    if (x < 0 || y < 0 || x >= w || y >= 224) return;
    memcpy(g_ppu->renderBuffer + (size_t)y * g_ppu->renderPitch + (size_t)x * 4, &c, 4);
}
static void DrawBanner(void) {
    if (!g_ppu || !g_ppu->renderBuffer) return;
    int text[16], len = 0; /* glyph indexes; -1 is a space */
    for (int i = 0; i < 4; i++) text[len++] = i;
    text[len++] = -1;
    char digits[12];
    snprintf(digits, sizeof digits, "%u", s_banner_n);
    for (const char *d = digits; *d && len < 16; d++) text[len++] = 4 + (*d - '0');
    const int scale = 2, bw = len * 6 * scale + 10, bh = 7 * scale + 10;
    const int x0 = (256 + g_ppu->extraFrameLeft + g_ppu->extraFrameRight - bw) / 2, y0 = 6;
    const uint32_t yellow = 0x00FFD400, dark = 0x00101010;
    for (int y = 0; y < bh; y++)
        for (int x = 0; x < bw; x++)
            Px(x0 + x, y0 + y, (x < 2 || y < 2 || x >= bw - 2 || y >= bh - 2) ? yellow : dark);
    for (int g = 0; g < len; g++) {
        if (text[g] < 0) continue;
        for (int r = 0; r < 7; r++)
            for (int c = 0; c < 5; c++)
                if (kGlyphs[text[g]][r] & (0x10 >> c))
                    for (int dy = 0; dy < scale; dy++)
                        for (int dx = 0; dx < scale; dx++)
                            Px(x0 + 5 + (g * 6 + c) * scale + dx, y0 + 5 + r * scale + dy, yellow);
    }
}

void FfmqPlaytestAfterDraw(void) {
    if (!s_on) return;
    /* With run-ahead on, the real frame's draw is discarded and the picture
     * is the speculative one drawn next: take the screenshot from that. */
    if (s_mark_pending && !(snes_runahead_active() && !RtlSpeculativeFrame())) {
        s_mark_pending = 0;
        char path[1200], leaf[64];
        snprintf(leaf, sizeof leaf, "mark-%u.bmp", s_mark_id);
        DiagPath(path, sizeof path, leaf);
        WriteBmp(path);
        s_banner = 90;
        s_banner_n = s_mark_n;
    }
    if (s_banner > 0) {
        if (!RtlSpeculativeFrame()) s_banner--;   /* counts real frames */
        DrawBanner();
        /* FFMQ_DIAG_BANNER_SHOT: headless proof the banner reaches the frame */
        if (s_banner == 60 && getenv("FFMQ_DIAG_BANNER_SHOT")) {
            char path[1200];
            DiagPath(path, sizeof path, "banner-test.bmp");
            WriteBmp(path);
        }
    }
}
