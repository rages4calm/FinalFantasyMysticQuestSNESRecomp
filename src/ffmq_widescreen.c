/* Widescreen for the field, the world map and battles.
 *
 * The PPU rasterizes a field wider than 256 columns (native_widescreen).
 * What the margins show comes from the game's own room data, not from VRAM:
 * BG1/BG2 are 64x32 rings fed by a column/row streamer that keeps only the
 * native view (plus 8-24 px ahead) valid, so the ring's off-screen columns
 * are stale. The room builder at $01:FC8E is reproduced here exactly:
 *
 *   map      $7F:8000, stride $1924 (room width in metatiles), height $1925;
 *            coordinates wrap at the room size, as the builder does ($01:FD50)
 *   layer 2  present when $1A4C = 1: same map at +$1A4A, offset ($1A56,$1A57)
 *   byte b   metatile 0 if (b ^ flag) & $80, else b & $7F;
 *            flag = ($19B4 << 4) & $80 for BG1, 0 for BG2
 *   tiles    $7F:CEF4 + 4*id: TL, TR, BL, BR (8-bit character numbers)
 *   prop     $7F:D0F4 + id: bits 0-3 H-flip per corner; bit 7 set: palette
 *            (prop & $70) >> 2, else $7F:F274[tile] << 2
 *   high     $40 flip | palette | $1A52 (BG1) or $1A53 (BG2) priority
 *
 * Camera (there is no world-pixel camera word; $1900/$1902 are the BG1
 * scroll mirrors): X = ($0E89-8)*16+8 - dx*c, Y = ($0E8A-6)*16+8 - dy*c,
 * c = $1926 while a step is in progress (< 16), dx/dy from facing $0E8B;
 * then snapped to the layer's actual scroll phase. Measured 2026-12-07 on
 * rooms 0E, 21, 14, 1E, 62 and the world map: 100% of native BG1/BG2 cells
 * match in steady state (HANDOFF.md, "widescreen step 0").
 *
 * Margins are recomputed every frame from the camera. FFMQ's camera never
 * stops at a room edge (walk past one and the picture itself shows the
 * wrapped far side), so the margins show the wrapped room as well; cutting
 * them to black at the edge, as Illusion of Gaia and zelda3 do, left a black
 * band sliding with the camera in every small room (FFMQ_WS_EDGE=black).
 * Every frame is also proven before it is widened: sampled native cells of
 * the picture being drawn must match the resolver, so room changes, fades
 * and menus (whose BG maps are something else) stay pillarboxed. Battles
 * have their own policy (BattlePolicy): the backdrop is a tiled ring that
 * VRAM already holds whole.
 *
 * The beam frame driver draws from the last completed field's snapshot, not
 * the live PPU, so the policy is set from its raster observer at line 8:
 * FFMQ force-blanks lines 0-7 ($00:B86C; the IRQ at VTIME 7 turns the display
 * on), so the scroll, maps and VRAM read there are the picture's own.
 *
 * Nothing here writes PPU registers or game state. The sprite hooks below
 * (field objects, world-map markers) do write the game's OAM staging buffer
 * ($0C00-$0E1F) while widescreen is on, so WRAM-comparing gates and oracle
 * sweeps run at 4:3 (or mask that range). */
#include "ffmq_widescreen.h"
#include "ffmq_bridge.h"

#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "beam_frame_driver.h"
#include "common_rtl.h"
#include "config.h"
#include "host_main.h"
#include "host_paths.h"
#include "mod_hook.h"
#include "snes/ppu.h"
#include "snes/snes.h"
#include "snes/ws_shadow.h"
#include "widescreen_mod.h"

enum {
    kFirstLine = 8,        /* first displayed line in the field */
    kHudLine = 184,        /* BG1 from here down is the window system's */
    kLastLine = 224,       /* (display off from 216; 216 itself still draws) */
};

extern int snes_frame_counter;

static int s_aspect = SNES_WIDESCREEN_FIT;
static int s_log = -1;
/* The one-plane map's void metatile this frame (-1: none); see WrapAxes. */
static int s_map_void = -1;
/* World zoom out, percent (100, 125, 150): see "zoomed-out field" below. */
static int s_zoom = 100;
static int s_zoom_frame;      /* the frame size asked for is zoomed */
static int s_void_fill;       /* fill empty map cells off screen (FFMQ_WS_VOIDS=fill; experimental) */
/* BG2 blended over the room (colour math adds the subscreen's BG2 to BG1 at
 * half: the volcano's heat haze, room $38). An empty cell has no BG1 to blend
 * with, so it shows the haze at full strength, a bright patch the game keeps
 * off screen; the margins showed them as "water in the wall" (2026-12-08
 * playtest 2, marks 14-17). There the margins draw empty cells as the room's
 * commonest metatile. Not where BG2 is plain scenery behind BG1 (lava, sky):
 * an empty cell is a window onto it. */
static int s_blend_voids;
static int s_trunk_room;   /* $1A4C = 8: the giant tree (see RoomEntry) */
static int s_frozen;       /* see Src */
/* The proven camera less the one from the hero's tile, in metatiles. Taking
 * Pazuzu's Tower's stairs, the game puts the hero on the next floor (20 and
 * 25 metatiles away in the same map) a few frames before the picture
 * follows; the isolation grown from that cell hid the floor still on screen
 * while its monsters went on drawing in the black (2026-12-08 sweep). The
 * hero cell for the picture is the tile plus this. */
static int s_cam_cell[2];
static int MetatileBlank(unsigned id);
/* MetatileBlank, remembered for the frame (it scans VRAM). */
static int BlankCached(unsigned id)
{
    static int frame = -1;
    static int8_t memo[128];
    /* Frozen (an exit wipe), VRAM may already hold the next room's tiles:
     * keep the last live frame's answers. */
    if (frame != snes_frame_counter && !s_frozen) { frame = snes_frame_counter; memset(memo, -1, sizeof memo); }
    if (s_frozen && memo[id & 0x7F] < 0) return 0;
    if (memo[id & 0x7F] < 0) memo[id & 0x7F] = (int8_t)MetatileBlank(id & 0x7F);
    return memo[id & 0x7F];
}
int FfmqWideZoomWanted(void);

/* ---- settings ------------------------------------------------------------ */

static const char *const kAspectNames[4] = {"fit", "16:9", "21:9", "32:9"};

static int ParseAspect(const char *s)
{
    for (int i = 0; i < 4; i++)
        if (!FfmqStrCaseCmp(s, kAspectNames[i])) return i;
    return -1;
}

void FfmqWideAfterConfig(void)
{
    char path[1100], word[32] = "";
    if (snesrecomp_exe_dir_path("widescreen.txt", path, sizeof path)) {
        FILE *f = fopen(path, "r");
        if (f) {
            if (fscanf(f, "%31s", word) == 1 && ParseAspect(word) >= 0)
                s_aspect = ParseAspect(word);
            /* Second word: world zoom out, "zoom=125" or "zoom=150". */
            int z = 0;
            if (fscanf(f, " zoom=%d", &z) == 1) s_zoom = z == 125 || z == 150 ? z : 100;
            fclose(f);
        }
    }
    /* Test overrides; never saved. */
    const char *e = getenv("FFMQ_WS");
    if (e && *e) g_config.widescreen = e[0] != '0';
    e = getenv("FFMQ_WS_ASPECT");
    if (e && ParseAspect(e) >= 0) s_aspect = ParseAspect(e);
    e = getenv("FFMQ_WS_VOIDS");
    s_void_fill = e && !strcmp(e, "fill");
    e = getenv("FFMQ_WS_ZOOM");
    if (e && *e) {
        const int z = atoi(e);
        s_zoom = z == 125 || z == 150 ? z : 100;
    }
}

static void ModGet(void *context, SnesWidescreenSettings *out)
{
    (void)context;
    out->enabled = g_config.widescreen;
    out->aspect = s_aspect;
    out->hud_anchored = 0;
}

static int ModApply(void *context, const SnesWidescreenSettings *settings)
{
    (void)context;
    g_config.widescreen = settings->enabled != 0;
    if (settings->aspect >= 0 && settings->aspect < 4) s_aspect = settings->aspect;
    return 1;
}

static int ModSave(void *context);
int FfmqWideSaveSettings(void) { return ModSave(NULL); }
static int ModSave(void *context)
{
    (void)context;
    snesrecomp_desktop_set_widescreen(g_config.widescreen);
    char path[1100];
    if (!snesrecomp_exe_dir_path("widescreen.txt", path, sizeof path)) return 0;
    FILE *f = fopen(path, "w");
    if (!f) return 0;
    fprintf(f, "%s\n", kAspectNames[s_aspect]);
    if (s_zoom > 100) fprintf(f, "zoom=%d\n", s_zoom);
    return fclose(f) == 0;
}

static const char *ModError(void *context)
{
    (void)context;
    return "Unable to save the widescreen setting";
}

const struct SnesWidescreenMod *FfmqWideMod(void)
{
    static const SnesWidescreenMod mod = {
        .package_id = "ffmq", .feature_id = "widescreen", .context = NULL,
        .hud_option = 0, .get = ModGet, .apply = ModApply, .save = ModSave,
        .last_error = ModError,
    };
    return &mod;
}

void FfmqWidePrepareFrame(int drawable_w, int drawable_h, int *frame_w, int *frame_h)
{
    *frame_h = 224;
    if (!g_config.widescreen) { *frame_w = 256; return; }
    /* The picture's shape on screen depends on the pixel shape too: at
     * square 8:7 pixels a 16:9 picture needs ~398 columns, not the ~342 of
     * TV-shaped ones, or the screen shows bars on both sides. */
    static const double kRatio[4] = {0, 16.0 / 9.0, 21.0 / 9.0, 32.0 / 9.0};
    double ratio = kRatio[s_aspect];
    if (s_aspect == SNES_WIDESCREEN_FIT)
        ratio = drawable_w > 0 && drawable_h > 0 ? (double)drawable_w / drawable_h : 4.0 / 3.0;
    if (ratio > 32.0 / 9.0) ratio = 32.0 / 9.0;
    const SnesDisplayFrame f = SnesDisplayAspect_ComputeAdaptiveFrame(
        256, 224, kPpuMaxFrameWidth, ratio, SnesDisplayAspect_Clamp(g_config.display_aspect));
    *frame_w = f.width;
    s_zoom_frame = 0;
    if (FfmqWideZoomWanted()) {
        int w = (f.width * s_zoom / 100) & ~1;
        if (w > kPpuMaxFrameWidth) w = kPpuMaxFrameWidth & ~1;
        *frame_w = w;
        *frame_h = (224 * s_zoom / 100) & ~1;
        s_zoom_frame = 1;
    }
}

/* ---- the room resolver ----------------------------------------------------- */

static inline uint8_t Ram(uint32_t a) { return g_ram[a]; }

/* What the resolver reads: live WRAM, or (s_frozen) the copy taken on the
 * last proven frame. Leaving a room the game loads the next room's data while
 * the old picture is still being wiped out; the copy still matches it. */
static int s_snap_valid;
static uint8_t s_snap_lo[0x200];    /* $1900-$1AFF: size, layer bases, flags */
static uint8_t s_snap_hi[0x8000];   /* $7F:8000-$7F:FFFF: map, tiles, palettes */

static inline uint8_t Src(uint32_t a)
{
    if (!s_frozen) return g_ram[a];
    return a >= 0x18000 ? s_snap_hi[a - 0x18000] : s_snap_lo[(a - 0x1900) & 0x1FF];
}

static void Snapshot(void)
{
    memcpy(s_snap_lo, g_ram + 0x1900, sizeof s_snap_lo);
    memcpy(s_snap_hi, g_ram + 0x18000, sizeof s_snap_hi);
    s_snap_valid = 1;
}

/* One 8x8 BG entry of layer 0 (BG1) or 1 (BG2) at room pixel (px, py), any
 * non-negative value: the room wraps as the builder wraps it. */
/* Interiors: FFMQ keeps several of them on one map (the tavern shares its
 * map with other houses), separated by one wall metatile. Zoomed out or at
 * 21:9 the margins would show the neighbours, which the game never scrolls
 * to. On a map that is mostly that wall, the cells reachable from the hero
 * without crossing it are this room; every other cell off screen is drawn
 * as the wall. Computed each proven frame (64x64 at most). */
static uint8_t s_iso[0x1000 / 8];
static unsigned s_iso_dbg[5];   /* fill, n_fill, n_zero, blank0, seen (debug dump) */
static int s_iso_on;
static int s_iso_void = -1;   /* one-plane map: hidden cells draw this blank id */
static int s_bg2_wide;   /* BG2 drawn in the margins this frame (second map layer or backdrop) */
static unsigned s_iso_fill;
/* The isolation each level last had in this room ($19B4's bit). After a
 * level change the game leaves rows drawn with the old level until the
 * camera streams them again, and the margins carry such a row on (see
 * s_row_xor); it is the old level's place, so it is cut by the old level's
 * isolation. With the current one (often none: entering the little cave
 * above frozen Aquaria, the town is the other level) the old rows ran across
 * the whole map and showed its hidden summer half beside the town for the
 * frames of the camera pan (2026-12-12 report). */
typedef struct { uint8_t bits[0x1000 / 8]; int on, vd, valid; unsigned fill; } IsoSet;
static IsoSet s_iso_lvl[2];
static unsigned s_iso_key = ~0u;
static void IsoRemember(unsigned flag)
{
    const unsigned key = Src(0x1924) | Src(0x1925) << 8 | (unsigned)Ram(0x0E91) << 16;
    if (key != s_iso_key) { s_iso_lvl[0].valid = s_iso_lvl[1].valid = 0; s_iso_key = key; }
    IsoSet *t = &s_iso_lvl[flag ? 1 : 0];
    memcpy(t->bits, s_iso, sizeof t->bits);
    t->on = s_iso_on; t->vd = s_iso_void; t->fill = s_iso_fill; t->valid = 1;
}
static unsigned RoomFiller(void);
/* Whether metatile 0's four tiles are empty in BG1's character data: black
 * on screen, as between the houses of an interiors map. */
/* "Blank" means it draws nothing but black: every pixel is either colour 0
 * (transparent) or a palette entry that is black. Windia's and the Ice
 * Pyramid's maps both fill their voids with metatile 0, but Windia's has
 * pixel data (black ink), so a test on the pixel data alone switched the
 * house isolation off there (2026-12-08 playtest 2, marks 1-7, 32-34). */
static int MetatileBlank(unsigned id)
{
    const unsigned base = (g_ppu->bgTileAdr & 0xF) << 12;
    const unsigned prop = Src(0x1D0F4 + id);
    for (unsigned c = 0; c < 4; c++) {
        const unsigned tile = Src(0x1CEF4 + 4 * id + c);
        const unsigned pal = (prop & 0x80 ? (prop & 0x70) >> 4 : Src(0x1F274 + tile)) & 7;
        for (unsigned k = 0; k < 8; k++) {
            const uint16_t lo = g_ppu->vram[(base + tile * 16 + k) & 0x7FFF];
            const uint16_t hi = g_ppu->vram[(base + tile * 16 + k + 8) & 0x7FFF];
            for (unsigned bit = 0; bit < 8; bit++) {
                const unsigned px = ((lo >> bit) & 1) | ((lo >> (bit + 8)) & 1) << 1 |
                                    ((hi >> bit) & 1) << 2 | ((hi >> (bit + 8)) & 1) << 3;
                if (px && (g_ppu->cgram[(pal * 16 + px) & 0xFF] & 0x7FFF)) return 0;
            }
        }
    }
    return 1;
}
static int Metatile0Blank(void) { return MetatileBlank(0); }

/* Isolation for any field map, from the game's own walkability: $7F:D174 holds
 * two bytes per metatile, and 7 in the low bits of the first is a cell nobody
 * walks on (rock, lava, cliff, the maze walls). A cell that draws nothing
 * on BG1 (open water, sky, the void: only BG2 or black shows there) separates
 * too: Aquaria keeps its frozen and its thawed town on one map with open
 * water between them. The cells the hero can
 * walk to are this area; every cell the normal 256x224 view could show from
 * one of them (8 metatiles either side, 6 above, 5 below) is kept, and only
 * what lies beyond is drawn as the commonest wall, so nothing the 4:3 picture
 * can show is ever hidden and nothing pops in at its edges. Before, other
 * areas of the map filled the margins: the second half of a lava maze, the
 * frozen copy of Aquaria beside the thawed one, the next pool of Falls Basin
 * (2026-12-08 playtest 2, marks 24, 26, 29, 30). Not on the world map, where
 * an island across the sea is scenery. */
static int FloorAttr(unsigned id);
static unsigned HeroCell(int axis, unsigned n)
{
    const int t = Ram(axis ? 0x0E8A : 0x0E89) + s_cam_cell[axis];
    return (unsigned)((t % (int)n + (int)n) % (int)n);
}
static int RoomIsolateWalk(unsigned w, unsigned h, unsigned flag)
{
    s_iso_void = -1;
    if (Ram(0x0E91) == 0) return 0;
    static uint8_t pass[0x1000], row[0x1000];
    uint8_t blank[128];
    for (unsigned id = 0; id < 128; id++) blank[id] = 2;
    unsigned wall_n[128] = {0}, npass = 0;
    for (unsigned i = 0; i < w * h; i++) {
        const unsigned b = Src(0x18000 + i), id = b & 0x7F;
        int wall = 0;
        if (!((b ^ flag) & 0x80)) {
            const unsigned attr = Src(0x1D174 + 2 * id) & 7;
            wall = attr == 7;
            /* A blank cell is open water or sky only if the game does not
             * call it floor: where BG2 draws the floor ($1A4C = 4: Aquaria's
             * streets, the Bone Dungeon, Falls Basin, the Pazuzu shore...),
             * BG1's floor cells draw nothing (FloorAttr), and counting them
             * as water walled the hero into one cell, which kept only the
             * 4:3 view and filled the rest (2026-12-08 playtest 3, marks 3,
             * 11-13, 16, 24-26). */
            if (!wall && !FloorAttr(id)) {
                if (blank[id] == 2) blank[id] = (uint8_t)MetatileBlank(id);
                wall = blank[id];
            }
        }
        pass[i] = (uint8_t)!wall;
        if (wall) wall_n[id]++; else npass++;
    }
    /* One plane where most cells carry the other $19B4 bit: they draw
     * metatile 0 (the Ice Pyramid's ice), the void its small rooms float
     * in. They are not floor; walked over, every room joined the next
     * across the map's wrapping edge and the margins showed a neighbouring
     * room, people and all (2026-12-09 playtest 4, mark 1796829356). */
    int fvoid = 0;
    if (Src(0x1A4C) == 0) {
        unsigned nfor = 0;
        for (unsigned i = 0; i < w * h; i++) nfor += ((Src(0x18000 + i) ^ flag) & 0x80) != 0;
        if (nfor * 2 >= w * h) {
            fvoid = 1;
            for (unsigned i = 0; i < w * h; i++)
                if (((Src(0x18000 + i) ^ flag) & 0x80) && pass[i]) { pass[i] = 0; npass--; }
        }
    }
    const unsigned hx = HeroCell(0, w), hy = HeroCell(1, h), h0 = hy * w + hx;
    if (s_log > 2) {
        static unsigned cnt[128]; memset(cnt, 0, sizeof cnt);
        for (unsigned i = 0; i < w * h; i++) if (!((Src(0x18000 + i) ^ flag) & 0x80)) cnt[Src(0x18000 + i) & 0x7F]++;
        for (unsigned id = 0; id < 128; id++) if (cnt[id]) fprintf(stderr, "[iso_attr] %02X n=%u a=%02X %02X blank=%d\n", id, cnt[id], Src(0x1D174 + 2 * id), Src(0x1D175 + 2 * id), blank[id] == 2 ? MetatileBlank(id) : blank[id]);
    }
    if (!pass[h0]) { pass[h0] = 1; npass++; }
    static uint16_t stack[0x1000];
    memset(s_iso, 0, sizeof s_iso);
    unsigned sp = 0, seen = 0;
    stack[sp++] = (uint16_t)h0;
    s_iso[h0 >> 3] |= 1u << (h0 & 7);
    while (sp) {
        const unsigned i = stack[--sp], x = i % w, y = i / w;
        seen++;
        const unsigned nb[4] = {y * w + (x + 1) % w, y * w + (x + w - 1) % w,
                                ((y + 1) % h) * w + x, ((y + h - 1) % h) * w + x};
        for (int k = 0; k < 4; k++) {
            const unsigned j = nb[k];
            if (!pass[j] || (s_iso[j >> 3] & (1u << (j & 7)))) continue;
            s_iso[j >> 3] |= 1u << (j & 7);
            stack[sp++] = (uint16_t)j;
        }
    }
    s_iso_dbg[4] = seen;
    /* One plane ($1A4C = 0) and a void metatile on much of the map: the
     * places are plates of floor and wall floating in black (the Focus
     * Tower keeps its floors side by side in one map, and the next floor
     * showed in the margins beside and below this one; 2026-12-09
     * playtest 4, marks 3-6). Keep the plate the hero is on, everything
     * joined to it without crossing the void or the map's edge, and draw
     * the void everywhere else. */
    if (Src(0x1A4C) == 0) {
        static unsigned all_n[128];
        memset(all_n, 0, sizeof all_n);
        for (unsigned k = 0; k < w * h; k++) {
            const unsigned c = Src(0x18000 + k);
            if (!((c ^ flag) & 0x80)) all_n[c & 0x7F]++;
        }
        int v = -1;
        for (unsigned k = 0; k < 128; k++)
            if (all_n[k] * 8 >= w * h && (v < 0 || all_n[k] > all_n[v]) && MetatileBlank(k) == 1) v = (int)k;
        if (v < 0 && fvoid) v = 0x80;   /* the foreign cells: drawn as metatile 0 */
        if (v >= 0) {
            static uint8_t pl[0x1000], rowv[0x1000];
            memset(pl, 0, sizeof pl);
            sp = 0; unsigned plate = 0;
            stack[sp++] = (uint16_t)h0;
            pl[h0] = 1;
            while (sp) {
                const unsigned i = stack[--sp], x = i % w, y = i / w;
                plate++;
                const int nx[4] = {(int)x + 1, (int)x - 1, (int)x, (int)x};
                const int ny[4] = {(int)y, (int)y, (int)y + 1, (int)y - 1};
                for (int k = 0; k < 4; k++) {
                    if (nx[k] < 0 || ny[k] < 0 || nx[k] >= (int)w || ny[k] >= (int)h) continue;
                    const unsigned j = (unsigned)ny[k] * w + (unsigned)nx[k];
                    if (pl[j]) continue;
                    const unsigned c = Src(0x18000 + j);
                    if (v == 0x80 ? ((c ^ flag) & 0x80) || !(c & 0x7F)
                                  : !((c ^ flag) & 0x80) && (int)(c & 0x7F) == v) continue;
                    pl[j] = 1;
                    stack[sp++] = (uint16_t)j;
                }
            }
            if (s_log > 1) fprintf(stderr, "[ffmq_ws] iso plate void %02X plate %u of %u\n", v, plate, w * h);
            if (plate * 2 < w * h) {
                /* ... and whatever the 4:3 picture can show from where the
                 * hero can walk (8 cells either side, 5 above, 6 below; not
                 * past the map's edge): the plate alone hid pieces of the
                 * Doom Castle floor the native picture shows beside it. */
                for (unsigned y = 0; y < h; y++)
                    for (unsigned x = 0; x < w; x++) {
                        unsigned on = 0;
                        for (int d = -8; d <= 8 && !on; d++) {
                            const int xx = (int)x + d;
                            if (xx >= 0 && xx < (int)w) on = (s_iso[(y * w + (unsigned)xx) >> 3] >> ((y * w + (unsigned)xx) & 7)) & 1;
                        }
                        rowv[y * w + x] = (uint8_t)on;
                    }
                memset(s_iso, 0, sizeof s_iso);
                for (unsigned y = 0; y < h; y++)
                    for (unsigned x = 0; x < w; x++) {
                        unsigned on = pl[y * w + x];
                        for (int d = -5; d <= 6 && !on; d++) {
                            const int yy = (int)y + d;
                            if (yy >= 0 && yy < (int)h) on = rowv[(unsigned)yy * w + x];
                        }
                        if (on) s_iso[(y * w + x) >> 3] |= 1u << ((y * w + x) & 7);
                    }
                /* A plate that range reaches shows whole. Cut at the range,
                 * the next room on Doom Castle's ice floor left one row of
                 * its floor above the picture and one of its wall below,
                 * floating in the void beside the room the hero had just
                 * walked back into (2026-12-12 report: "the wall strip
                 * remains"). Plates are this level's cells that are not the
                 * void, joined side to side. */
                static uint8_t done[0x1000];
                memset(done, 0, sizeof done);
                for (unsigned s0 = 0; s0 < w * h; s0++) {
                    const unsigned c0 = Src(0x18000 + s0);
                    if (done[s0] || ((c0 ^ flag) & 0x80) || (int)(c0 & 0x7F) == v || (v == 0x80 && !(c0 & 0x7F))) continue;
                    unsigned lit = 0;
                    sp = 0; stack[sp++] = (uint16_t)s0; done[s0] = 1;
                    while (sp) {
                        const unsigned i = stack[--sp], x = i % w, y = i / w;
                        lit |= (s_iso[i >> 3] >> (i & 7)) & 1;
                        const int nx[4] = {(int)x + 1, (int)x - 1, (int)x, (int)x};
                        const int ny[4] = {(int)y, (int)y, (int)y + 1, (int)y - 1};
                        for (int k = 0; k < 4; k++) {
                            if (nx[k] < 0 || ny[k] < 0 || nx[k] >= (int)w || ny[k] >= (int)h) continue;
                            const unsigned j = (unsigned)ny[k] * w + (unsigned)nx[k];
                            const unsigned c = Src(0x18000 + j);
                            if (done[j] || ((c ^ flag) & 0x80) || (int)(c & 0x7F) == v || (v == 0x80 && !(c & 0x7F))) continue;
                            done[j] = 1;
                            stack[sp++] = (uint16_t)j;
                        }
                    }
                    if (!lit) continue;
                    /* Second pass over the same plate to light it. */
                    sp = 0; stack[sp++] = (uint16_t)s0; done[s0] = 2;
                    while (sp) {
                        const unsigned i = stack[--sp], x = i % w, y = i / w;
                        s_iso[i >> 3] |= 1u << (i & 7);
                        const int nx[4] = {(int)x + 1, (int)x - 1, (int)x, (int)x};
                        const int ny[4] = {(int)y, (int)y, (int)y + 1, (int)y - 1};
                        for (int k = 0; k < 4; k++) {
                            if (nx[k] < 0 || ny[k] < 0 || nx[k] >= (int)w || ny[k] >= (int)h) continue;
                            const unsigned j = (unsigned)ny[k] * w + (unsigned)nx[k];
                            if (done[j] != 1) continue;
                            done[j] = 2;
                            stack[sp++] = (uint16_t)j;
                        }
                    }
                }
                s_iso_void = v; s_iso_on = 1; return 1;
            }
        }
    }
    if (seen >= npass) return 0;   /* one area: nothing to hide */
#define ISO_IN(j) (s_iso[(j) >> 3] & (1u << ((j) & 7)))
    for (unsigned y = 0; y < h; y++)
        for (unsigned x = 0; x < w; x++) {
            unsigned on = 0;
            for (int d = -8; d <= 8 && !on; d++) on = ISO_IN(y * w + (x + w + d) % w) != 0;
            row[y * w + x] = (uint8_t)on;
        }
    unsigned hidden = 0;
    static uint8_t keep[0x1000];
    for (unsigned y = 0; y < h; y++)
        for (unsigned x = 0; x < w; x++) {
            unsigned on = 0;   /* cell row y is seen from hero rows y-5 .. y+6 */
            for (int d = -5; d <= 6 && !on; d++) on = row[((y + h + d) % h) * w + x];
            keep[y * w + x] = (uint8_t)on;
            hidden += !on;
        }
    /* Walkable cells of other areas that the 4:3 view already shows from
     * this one. A map of separate places (the lava maze's halves, the two
     * Aquarias) shows few, at most 104 in playtest 2's marks 8-30; one place
     * cut into paths by cliffs shows many (563 on the mountain path, loc
     * $32), and hiding the rest of it left half a plateau, a stray monster
     * and holes of background forest in the margins (2026-12-08 playtest,
     * marks 1796751511 and 1796771372); 146 from a ledge of it, where the
     * walk reaches 9 cells (playtest 3, mark 3). */
    unsigned foreign = 0;
    for (unsigned i = 0; i < w * h; i++) foreign += keep[i] && pass[i] && !ISO_IN(i);
    if (s_log > 1) fprintf(stderr, "[ffmq_ws] iso walk seen %u foreign %u hidden %u hero %u,%u ram %u,%u cam %d,%d ids %02X [%02X %02X %02X %02X] pass [%u %u %u %u]\n", seen, foreign, hidden, hx, hy, Ram(0x0E89), Ram(0x0E8A), s_cam_cell[0], s_cam_cell[1],
        Src(0x18000 + h0) & 0x7F, Src(0x18000 + hy * w + (hx + 1) % w) & 0x7F, Src(0x18000 + hy * w + (hx + w - 1) % w) & 0x7F,
        Src(0x18000 + ((hy + 1) % h) * w + hx) & 0x7F, Src(0x18000 + ((hy + h - 1) % h) * w + hx) & 0x7F,
        pass[hy * w + (hx + 1) % w], pass[hy * w + (hx + w - 1) % w], pass[((hy + 1) % h) * w + hx], pass[((hy + h - 1) % h) * w + hx]);
#undef ISO_IN
    /* With one plane (no BG2 between the pieces, $1A4C = 0) the gaps are
     * the black void: the Focus Tower keeps its floors side by side in one
     * map, and the next floor showed in the margins beside and below this
     * one (2026-12-09 playtest 4, marks 3-6). There the many walkable cells
     * of other places are just as hidden. */
    if (!hidden || (foreign >= 128 && foreign * 2 > seen)) return 0;
    for (unsigned i = 0; i < w * h; i++)
        if (keep[i]) s_iso[i >> 3] |= 1u << (i & 7);
    /* Drawn as the commonest separator (rock, lava, Aquaria's open water);
     * under a blended haze, the commonest one that draws something. */
    unsigned best = 0, best_any = 0;
    for (unsigned i = 0; i < 128; i++) {
        if (wall_n[i] && blank[i] == 2) blank[i] = (uint8_t)MetatileBlank(i);
        if (wall_n[i] > wall_n[best_any]) best_any = i;
        if (blank[i] != 1 && wall_n[i] > wall_n[best]) best = i;
    }
    s_iso_fill = s_blend_voids && wall_n[best] && blank[best] != 1 ? best : best_any;
    s_iso_on = 1;
    return 1;
}

static void RoomIsolate(void)
{
    s_iso_on = 0; s_iso_void = -1;
    const unsigned w = Src(0x1924), h = Src(0x1925);
    if (!w || !h || w * h > 0x1000) return;
    const unsigned flag = (Src(0x19B4) << 4) & 0x80;
    unsigned fill = RoomFiller();
    unsigned n_fill = 0, n_zero = 0;
    for (unsigned i = 0; i < w * h; i++) {
        unsigned b = Src(0x18000 + i);
        if ((b ^ flag) & 0x80) b = 0x80;
        n_fill += (b & 0x7F) == fill;
        n_zero += !(b & 0x7F);
    }
    /* Interiors are kept apart either by one wall metatile (the tavern's
     * map) or by empty cells, metatile 0, which draw black (most houses). */
    int empty_sep = 0;
    s_iso_dbg[0] = fill; s_iso_dbg[1] = n_fill; s_iso_dbg[2] = n_zero; s_iso_dbg[3] = Metatile0Blank(); s_iso_dbg[4] = 0;
    if (n_fill * 2 < w * h) {
        if (n_zero * 2 < w * h) { RoomIsolateWalk(w, h, flag); return; }   /* not an interiors map */
        /* ... and only if metatile 0 draws nothing. In the Ice Pyramid it is
         * the ice wall, on 58% of the map: the rule took the room's own
         * halls for other interiors and walled them off in the margins
         * (2026-12-08 playtest, marks 8-15). */
        if (!Metatile0Blank()) { RoomIsolateWalk(w, h, flag); return; }
        fill = 0; empty_sep = 1;
    }
    static uint16_t stack[0x1000];
    memset(s_iso, 0, sizeof s_iso);
    const unsigned hx = HeroCell(0, w), hy = HeroCell(1, h);
    unsigned sp = 0, seen = 0;
    stack[sp++] = (uint16_t)(hy * w + hx);
    s_iso[(hy * w + hx) >> 3] |= 1u << ((hy * w + hx) & 7);
    while (sp) {
        const unsigned i = stack[--sp], x = i % w, y = i / w;
        seen++;
        const unsigned nb[4] = {y * w + (x + 1) % w, y * w + (x + w - 1) % w,
                                ((y + 1) % h) * w + x, ((y + h - 1) % h) * w + x};
        for (int k = 0; k < 4; k++) {
            const unsigned j = nb[k];
            if (s_iso[j >> 3] & (1u << (j & 7))) continue;
            unsigned b = Src(0x18000 + j);
            if ((b ^ flag) & 0x80) b = 0x80;
            if ((b & 0x7F) == fill) continue;
            s_iso[j >> 3] |= 1u << (j & 7);
            stack[sp++] = (uint16_t)j;
        }
    }
    /* A room that fills most of the map is not one interior among others. */
    s_iso_on = seen * 2 < w * h;
    s_iso_fill = fill;
    s_iso_dbg[4] = seen;
    if (s_iso_on && empty_sep) {
        /* Caves use empty cells too, and their other parts can come into
         * the normal 256x224 view as the hero walks. Keep every cell that
         * view could show from somewhere the hero can stand in this area:
         * 8 metatiles either side, 6 above, 5 below (the status bar hides
         * the rest; see Camera). Where the hero stands is taken as the
         * area less its outer three cells, so its walls do not stretch the
         * reach. Blank only what lies beyond, so nothing pops in. */
#define ISO_IN(j) (s_iso[(j) >> 3] & (1u << ((j) & 7)))
        static uint8_t seed[0x1000], row[0x1000], keep[0x1000];
        for (unsigned y = 0; y < h; y++)
            for (unsigned x = 0; x < w; x++) {
                unsigned on = ISO_IN(y * w + x) != 0;
                for (int d = -3; d <= 3 && on; d++)
                    on = ISO_IN(y * w + (x + w + d) % w) && ISO_IN(((y + h + d) % h) * w + x);
                seed[y * w + x] = (uint8_t)on;
            }
        for (unsigned y = 0; y < h; y++)
            for (unsigned x = 0; x < w; x++) {
                unsigned on = 0;
                for (int d = -8; d <= 8 && !on; d++) on = seed[y * w + (x + w + d) % w];
                row[y * w + x] = (uint8_t)on;
            }
        for (unsigned y = 0; y < h; y++)
            for (unsigned x = 0; x < w; x++) {
                unsigned on = 0;   /* cell row y is seen from hero rows y-5 .. y+6 */
                for (int d = -5; d <= 6 && !on; d++) on = row[((y + h + d) % h) * w + x];
                keep[y * w + x] = (uint8_t)on;
            }
#undef ISO_IN
        for (unsigned i = 0; i < w * h; i++)
            if (keep[i]) s_iso[i >> 3] |= 1u << (i & 7);
    }
}

/* A field object off the normal view standing in a part of the map that
 * RoomIsolate blanked (another interior) is not drawn either. sx, sy: its
 * screen position in the game's own 256x224 view. */
static void Camera(int layer, int *x, int *y);
static int s_edge_on, s_view_lo[2], s_view_hi[2];
static int s_wrap_axis[2];   /* see WrapAxes */
/* A metatile BG1 draws nothing for that the game still calls floor: BG2 draws
 * it. Its attribute is $x1 (Aquaria's streets $71, Doom Castle $01 $0B, the
 * floors of loc $2B's tower $01 $00); open water carries $03, the mountain's forest
 * void $02. Telling $01 $00 floor from $01 $00 black void by the second byte
 * cut that tower into small areas that showed only as the hero got
 * close (2026-12-08 playtest 3, marks 9, 10); black past a place's real
 * edge is drawn the same either way. */
static int FloorAttr(unsigned id)
{
    return (Src(0x1D174 + 2 * id) & 7) == 1;
}
static int EdgeDepth(int over);
static int IsoHidden(int sx, int sy)
{
    const unsigned w = Src(0x1924), h = Src(0x1925);
    if (!w || !h) return 0;
    /* Past a room edge the margins show the edge fill, not the far side:
     * an object there is the far side's, seen wrapped (an enemy from the top
     * of Pazuzu's Tower 5F floating in the black below it, 2026-12-08 sweep). */
    if (s_edge_on) {
        const int u = s_view_lo[0] + sx + 8, v = s_view_lo[1] + sy + 8;
        const int W = 16 * (int)w, H = 16 * (int)h;
        if ((!s_wrap_axis[0] && (u < 0 || u >= W)) || (!s_wrap_axis[1] && (v < 0 || v >= H))) return 1;
    }
    int cx, cy;
    Camera(0, &cx, &cy);
    cx += 16 * s_cam_cell[0]; cy += 16 * s_cam_cell[1];
    const unsigned mx = (unsigned)((cx + sx + 8) >> 4) % w, my = (unsigned)((cy + sy + 8) >> 4) % h;
    const unsigned i = my * w + mx;
    /* No rule for objects on cells that draw nothing: real ones stand
     * there (rocks in water, shopkeepers behind counters, jars; 0.3.4
     * sweep review). The Pazuzu's Tower monsters in the black were the
     * isolation grown from the wrong hero cell (s_cam_cell). */
    if (!s_iso_on) return 0;
    return !(s_iso[i >> 3] & (1u << (i & 7)));
}

/* The room's commonest BG1 metatile, for the empty cells (metatile 0) that
 * only the margins and the zoomed-out bands ever show: the game never
 * scrolls far enough to reveal them, so they would be black holes (Bone
 * Dungeon, the tavern). Counted when the room data changes. */
static int s_fill_voids;
static unsigned s_fill_id, s_fill_key;
/* The room's commonest metatile that draws something (blended rooms). */
static unsigned SolidFiller(void)
{
    static int frame = -1;
    static unsigned best;
    if (frame == snes_frame_counter) return best;
    frame = snes_frame_counter;
    const unsigned w = Src(0x1924), h = Src(0x1925);
    const unsigned flag = (Src(0x19B4) << 4) & 0x80;
    unsigned count[128] = {0};
    for (unsigned i = 0; i < w * h && i < 0x4000; i++) {
        const unsigned b = Src(0x18000 + i);
        if (!((b ^ flag) & 0x80)) count[b & 0x7F]++;
    }
    best = 0;
    unsigned n = 0;
    for (unsigned i = 0; i < 128; i++)
        if (count[i] > n && !BlankCached(i)) { n = count[i]; best = i; }
    return best;
}
static unsigned RoomFiller(void)
{
    const unsigned w = Src(0x1924), h = Src(0x1925);
    const unsigned flag = (Src(0x19B4) << 4) & 0x80;
    const unsigned key = w | h << 8 | flag << 16 | (unsigned)Src(0x18000) << 24 ^ Src(0x18000 + w * h / 2);
    if (key == s_fill_key && s_fill_id) return s_fill_id;
    unsigned count[128] = {0};
    for (unsigned i = 0; i < w * h && i < 0x4000; i++) {
        const unsigned b = Src(0x18000 + i);
        if (!((b ^ flag) & 0x80) && (b & 0x7F)) count[b & 0x7F]++;
    }
    unsigned best = 1;
    for (unsigned i = 1; i < 128; i++) if (count[i] > count[best]) best = i;
    s_fill_key = key; s_fill_id = best;
    return best;
}

static unsigned s_flag_xor;   /* Prove: try the other level's cells ($80) */
static int s_force_id = -1;   /* RoomEntry: draw this metatile (past a room edge) */
/* Two-level rooms (Aquaria's and the Ice Pyramid's ice, Bone Dungeon): the
 * game draws each row with the level the hero was on when it streamed in,
 * and a row stays that way until the camera streams it again. So a row of
 * the other level (a strip of ice) can sit across the picture long after a
 * hop. RowLevels() reads which level each visible row shows, and the margins
 * draw that row the same way: $80 = the other level. */
static uint8_t s_row_xor[256];
/* Set by RoomEntry when the metatile drawn is not the map's own (edge and
 * corner fill, isolation, void fill, the trunk): a deliberate substitution,
 * which the toolkit's margin audit (SNESRECOMP_WS_AUDIT) must not judge. */
static int s_substituted;
static uint16_t RoomEntry(int layer, uint32_t px, uint32_t py)
{
    const unsigned w = Src(0x1924), h = Src(0x1925);
    unsigned mx = px >> 4, my = py >> 4;
    if (layer) { mx += Src(0x1A56); my += Src(0x1A57); }
    mx %= w; my %= h;
    const unsigned base = layer ? (Src(0x1A4A) | Src(0x1A4B) << 8) : 0;
    unsigned flag = layer ? 0 : ((Src(0x19B4) << 4) & 0x80) ^ s_flag_xor;
    const uint8_t *iso = s_iso;
    int iso_on = s_iso_on, iso_void = s_iso_void;
    unsigned iso_fill = s_iso_fill;
    if (!layer && s_fill_voids && s_row_xor[my & 0xFF]) {
        flag ^= 0x80;
        const IsoSet *o = &s_iso_lvl[flag ? 1 : 0];
        if (o->valid) { iso = o->bits; iso_on = o->on; iso_void = o->vd; iso_fill = o->fill; }
    }
    unsigned b = Src(0x18000 + ((my * w + mx + base) & 0x7FFF));
    if ((b ^ flag) & 0x80) b = 0x80;
    const unsigned own = b & 0x7F;
    if (s_force_id >= 0 && !layer) b = (unsigned)s_force_id;
    else if (!layer && iso_on && iso_void >= 0 &&
             !(iso[(my * w + mx) >> 3] & (1u << ((my * w + mx) & 7))))
        b = (unsigned)iso_void;
    else if (s_fill_voids && !layer) {
        if (s_void_fill && !(b & 0x7F)) b = RoomFiller();
        else if (s_blend_voids && !(b & 0x7F)) b = SolidFiller();
        /* The giant tree ($1A4C = 8): the map draws the trunk only down to
         * the status bar, the lowest line the 4:3 picture shows, and leaves
         * the rest of the column empty. In the band below the picture the
         * trunk ended in mid-air (2026-12-08 playtest 2, mark 31). An empty
         * cell under a run of one metatile continues that run. */
        else if (s_trunk_room && (b & 0x7F) == RoomFiller()) {
            const unsigned fill = b & 0x7F;
            for (unsigned k = 1; k <= 24 && k < h; k++) {
                const unsigned up = (my + h - k) % h;
                const unsigned c = Src(0x18000 + ((up * w + mx) & 0x7FFF));
                if ((c & 0x7F) == fill || ((c ^ flag) & 0x80)) continue;
                const unsigned c2 = Src(0x18000 + ((((up + h - 1) % h) * w + mx) & 0x7FFF));
                if ((c2 & 0x7F) == (c & 0x7F)) b = c & 0x7F;
                break;
            }
        }
        /* Another interior on the same map: drawn as the wall around it. */
        /* ... except open sky over a backdrop drawn in the margins: Mount
         * Gale's sky became rock beside the picture (2026-12-09 playtest 4,
         * marks 17, 18). */
        else if (iso_on && !(iso[(my * w + mx) >> 3] & (1u << ((my * w + mx) & 7))) &&
                 (b & 0x7F) != iso_fill && !(s_bg2_wide && BlankCached(b & 0x7F)))
            b = iso_fill;
    }
    /* Under a blended haze any metatile that draws nothing is a hole. */
    if (!layer && s_fill_voids && s_blend_voids && BlankCached(b & 0x7F)) b = SolidFiller();
    const unsigned id = b & 0x7F;
    s_substituted = id != own;
    const unsigned corner = ((py >> 3) & 1) * 2 + ((px >> 3) & 1);
    const unsigned tile = Src(0x1CEF4 + 4 * id + corner);
    const unsigned prop = Src(0x1D0F4 + id);
    const unsigned pal = prop & 0x80 ? (prop & 0x70) >> 2 : (Src(0x1F274 + tile) << 2) & 0xFF;
    const unsigned high = ((prop >> corner) & 1 ? 0x40 : 0) |
                          (layer ? Src(0x1A53) : Src(0x1A52)) | pal;
    return (uint16_t)(tile | high << 8);
}

/* World keys given to WsShadow are room pixels plus two room widths/heights,
 * so the margins never go negative (WsShadowTile skips negative keys). */
static int s_band_override;   /* drawing the zoomed field's extra rows */
typedef struct { int bias_x, bias_y; } Bias;
static Bias s_bias;

/* Past a room edge, only as much of the wrapped far side as the native
 * picture itself shows (rounded up to whole 8 px tiles); beyond that, the
 * commonest metatile of the two columns (or rows) just inside that depth
 * fills the rest, which with nothing wrapped is the room's own border. A
 * fixed 2-metatile minimum showed a strip of the far side where the native
 * picture shows none: the bottom of a room's stairs in the band above the
 * picture, a gap of sky down the side of a cliff (2026-12-08 playtest 2,
 * marks 8, 12, 18, 20). FFMQ's
 * camera does not stop at an edge, so the game shows a little of the far
 * side, but full-width margins reached a long way into it: at Foresta's west
 * edge a second copy of the east side of town (2026-12-07 playtest).
 * Repeating the outermost pair instead striped any edge with a wall shadow
 * in it (the ice cave, 2026-12-08); a plain fill of the border's own ground
 * (trees, snow, rock) does not. lo/hi: the native view, room pixels; size:
 * the room's. Returns the folded coordinate, or sets *fill (side 0-3). */
static int s_edge_fill[4];   /* left, right, top, bottom */
/* Past an edge whose outermost lines repeat (one line: the ship's sea,
 * Windia's water above its cliffs; two: Foresta's tree border), the margin
 * continues them line by line instead of one fill: a single metatile put
 * deck around the ship, ground in Windia's water and grass past Foresta's
 * trees (2026-12-09 playtest 4, marks 9, 21-23, a3). 0: use the fill. */
static int s_edge_period[4];
/* A room whose floor runs across its edge is built to wrap: the volcano's
 * hall at the east edge goes on at the west edge, and the game scrolls right
 * through. Folding there cut the hall off at the room edge and it popped in a
 * column at a time as the hero walked into it (2026-12-08 playtest 2, marks
 * 21-22). Per axis: two or more lines with walkable cells of this level on
 * both sides of the seam. */
static int WalkCell(unsigned i, unsigned flag)
{
    const unsigned b = Src(0x18000 + (i & 0x7FFF));
    if ((b ^ flag) & 0x80) return 0;
    const unsigned attr = Src(0x1D174 + 2 * (b & 0x7F)) & 7;
    return attr != 7 && (FloorAttr(b & 0x7F) || !BlankCached(b & 0x7F));
}
/* A room narrower (or shorter) than the frame never wraps on that axis: the
 * margins would show its own far side, the same houses at both edges (Windia,
 * the ship, the ending's sea, 2026-12-08 playtest 3, marks 6, 7, 14, 20, 21). */
static int s_narrow[2];
static void WrapAxes(unsigned w, unsigned h, unsigned flag)
{
    s_wrap_axis[0] = s_wrap_axis[1] = 0; s_map_void = -1;
    if (Ram(0x0E91) == 0) return;   /* the world map: its cells are terrain, not walkability */
    /* One plane ($1A4C = 0): the blank metatile much of the map is made of is
     * the void around the place, even where its attribute says floor. Doom
     * Castle 7F's map has two columns of it at each side; counted as floor
     * across the seam, the room wrapped and its own east wall stood in the
     * west margin at 16:9, a slab beside black (2026-12-12, issue #3). */
    int v = -1;
    if (Src(0x1A4C) == 0) {
        static unsigned all_n[128];
        memset(all_n, 0, sizeof all_n);
        for (unsigned k = 0; k < w * h; k++) {
            const unsigned c = Src(0x18000 + k);
            if (!((c ^ flag) & 0x80)) all_n[c & 0x7F]++;
        }
        for (unsigned k = 0; k < 128; k++)
            if (all_n[k] * 8 >= w * h && (v < 0 || all_n[k] > all_n[v]) && MetatileBlank(k) == 1) v = (int)k;
    }
    s_map_void = v;
#define WRAP_WALK(i) (WalkCell((i), flag) && (v < 0 || (int)(Src(0x18000 + ((i) & 0x7FFF)) & 0x7F) != v))
    for (int vert = 0; vert < 2; vert++) {
        if (s_narrow[vert]) continue;
        const unsigned n = vert ? w : h;
        unsigned run = 0, best = 0;
        for (unsigned k = 0; k < n; k++) {
            const int both = vert ? WRAP_WALK(k) && WRAP_WALK((h - 1) * w + k)
                                  : WRAP_WALK(k * w) && WRAP_WALK(k * w + w - 1);
            run = both ? run + 1 : 0;
            if (run > best) best = run;
        }
        s_wrap_axis[vert] = best >= 2;
#undef WRAP_WALK
    }
}
static int EdgeDepth(int over) { return over <= 0 ? 0 : (over + 7) & ~7; }
/* Whole lines of nothing at a map's edge (Windia's black bottom rows) are a
 * border the status bar always covers: past what the picture shows, they are
 * outside the room, not a black strip under it (2026-12-08 playtest 3,
 * marks 6, 7). Pixels per side: left, right, top, bottom. */
static int s_trim[4];
static int EdgeFold(int u, int lo, int hi, int size, int side, int *fill)
{
    if (s_wrap_axis[side >> 1]) return u;
    if (u >= 0 && u < s_trim[side] && u < lo) { *fill = side; return u; }
    if (u < size && u >= size - s_trim[side + 1] && u >= hi) { *fill = side + 1; return u; }
    if (u < 0 && -u > EdgeDepth(-lo)) *fill = side;
    else if (u >= size && u - size >= EdgeDepth(hi - size)) *fill = side + 1;
    return u;
}

/* The commonest BG1 metatile of the two map columns (vertical: rows) just
 * inside the true-wrap depth on each side. Once per frame. */
/* Floors stacked in one map. Pazuzu's tower keeps each floor in its own
 * band of rows with whole blank rows between them; zoomed out, the band
 * above the picture showed the bottom of the next floor up, a piece of
 * tower floating in the clouds (2026-12-08 playtest 3, mark 8). A run of two
 * or more blank lines across the whole map, between the hero and a cell,
 * is a seam: the cell is another floor's and draws as the seam line in
 * its column (row) does. Only
 * where all of the far side lies outside the native picture, so the margins
 * never cut off what the picture itself shows. s_seam_keep[axis] = first
 * and last line kept (-1 / n: no seam that side). */
static int s_seam_keep[2][2], s_seam_id = -1;
/* The last line before each seam's blank run, and whether BG2 draws in the
 * margins this frame (set before the picture is drawn). With BG2 held to the
 * native 256 columns a blank seam line is black, not sky: past the Hill of
 * Destiny the margin repeated the blank seam column and drew a black band
 * down the right of the picture (2026-12-09 playtest 4, mark 7). There it
 * repeats the hill's own last column, its clouds. */
static int s_seam_inner[2][2], s_seam_edge[2][2];
static void FloorSeams(unsigned w, unsigned h, unsigned flag)
{
    s_seam_keep[0][0] = s_seam_keep[1][0] = s_seam_inner[0][0] = s_seam_inner[1][0] = -1;
    s_seam_keep[0][1] = s_seam_inner[0][1] = (int)w; s_seam_keep[1][1] = s_seam_inner[1][1] = (int)h;
    s_seam_id = -1;
    memset(s_seam_edge, 0, sizeof s_seam_edge);
    if (Ram(0x0E91) == 0 || w > 128 || h > 128) return;
    uint8_t blank[2][128];
    int id = -1;
    for (int vert = 0; vert < 2; vert++) {
        const unsigned n = vert ? h : w, across = vert ? w : h;
        for (unsigned line = 0; line < n; line++) {
            int all = 1;
            for (unsigned i = 0; i < across && all; i++) {
                unsigned b = Src(0x18000 + (vert ? line * w + i : i * w + line));
                if ((b ^ flag) & 0x80) continue;
                all = BlankCached(b & 0x7F);
                if (all && id < 0) id = (int)(b & 0x7F);
            }
            blank[vert][line] = (uint8_t)all;
        }
    }
    if (id < 0) return;
    for (int vert = 0; vert < 2; vert++) {
        const int n = (int)(vert ? h : w), hero = (int)HeroCell(vert, (unsigned)n);
        for (int dir = -1; dir <= 1; dir += 2) {
            int run = 0, line = hero + dir, solid = hero;
            for (; line >= 0 && line < n; line += dir) {
                if (blank[vert][line]) run++;
                else if (run >= 2) break;
                else { run = 0; solid = line; }
            }
            /* Blank to the map's edge: past it the margin wrapped round to
             * the far side of the map, another place (the Hill of Destiny's
             * left margin showed the pieces of hill kept in its right half;
             * 2026-12-09 playtest 4, mark 7). That edge is a seam too. */
            if (run >= 2 && (line < 0 || line >= n) && solid != hero) {
                s_seam_keep[vert][dir > 0] = dir < 0 ? 0 : n - 1;
                s_seam_inner[vert][dir > 0] = solid;
                s_seam_edge[vert][dir > 0] = 1;
                continue;
            }
            if (run < 2 || line < 0 || line >= n) continue;
            /* line: the first non-blank one beyond the seam. */
            const int far_px = dir < 0 ? (line + 1) * 16 : line * 16;
            if (dir < 0 ? far_px > s_view_lo[vert] : far_px < s_view_hi[vert]) continue;
            s_seam_keep[vert][dir > 0] = line - dir;
            s_seam_inner[vert][dir > 0] = solid;
        }
    }
    s_seam_id = id;
    if (s_log > 1 && (s_seam_keep[0][0] >= 0 || s_seam_keep[1][0] >= 0 || s_seam_keep[0][1] < (int)w || s_seam_keep[1][1] < (int)h))
        fprintf(stderr, "[ffmq_ws] seams cols %d..%d rows %d..%d id %02X\n",
                s_seam_keep[0][0], s_seam_keep[0][1], s_seam_keep[1][0], s_seam_keep[1][1], id);
}

/* 1 or 2 when the outermost lines past the trim repeat with that period
 * (90% of cells), made of metatiles that are a real part of the map. */
static int EdgePeriod(int side, unsigned w, unsigned h, unsigned flag)
{
    const int vert = side >= 2, n = (int)(vert ? h : w), across = (int)(vert ? w : h);
    const int base = s_trim[side] / 16;
    if (n - base < 4) return 0;
    unsigned ids[3][256];
    for (int k = 0; k < 3; k++) {
        const int line = side & 1 ? n - 1 - base - k : base + k;
        for (int i = 0; i < across && i < 256; i++) {
            unsigned b = Src(0x18000 + (vert ? (unsigned)line * w + (unsigned)i : (unsigned)i * w + (unsigned)line));
            if ((b ^ flag) & 0x80) b = 0;
            ids[k][i] = b & 0x7F;
        }
    }
    int same1 = 0, same2 = 0;
    for (int i = 0; i < across && i < 256; i++) { same1 += ids[0][i] == ids[1][i]; same2 += ids[0][i] == ids[2][i]; }
    const int period = same1 * 10 >= across * 9 ? 1 : same2 * 10 >= across * 9 ? 2 : 0;
    if (!period) return 0;
    /* Every metatile of those lines must be ground the map is made of (5%),
     * or blank: Aquaria's bar column is not (playtest 3, marks 11, 30). */
    unsigned count[128] = {0};
    for (unsigned i = 0; i < w * h; i++) count[Src(0x18000 + i) & 0x7F]++;
    /* A few odd cells are allowed: Windia's water column crosses the cliff
     * path in two rows (2026-12-09 playtest 4, marks 21, 22). */
    int odd = 0;
    for (int k = 0; k < period; k++)
        for (int i = 0; i < across && i < 256; i++)
            odd += !BlankCached(ids[k][i]) && count[ids[k][i]] * 20 < w * h;
    if (odd * 10 > across * period) return 0;
    return period;
}

static void EdgeFillers(void)
{
    const unsigned w = Src(0x1924), h = Src(0x1925);
    if (!w || !h) return;
    const unsigned flag = (Src(0x19B4) << 4) & 0x80;
    WrapAxes(w, h, flag);
    FloorSeams(w, h, flag);
    for (int side = 0; side < 4; side++) {
        const int vert = side >= 2, n = (int)(vert ? h : w), across = (int)(vert ? w : h);
        int t = 0;
        for (; t < 2; t++) {
            const int line = side & 1 ? n - 1 - t : t;
            int all = 1;
            for (int i = 0; i < across && all; i++) {
                unsigned b = Src(0x18000 + (vert ? line * w + i : i * w + line));
                if ((b ^ flag) & 0x80) b = 0;
                all = BlankCached(b & 0x7F);
            }
            if (!all) break;
        }
        s_trim[side] = 16 * t;
    }
    for (int side = 0; side < 4; side++) {
        const int vert = side >= 2, size = 16 * (vert ? h : w);
        const int lo = s_view_lo[vert], hi = s_view_hi[vert];
        /* Room pixel of the first of the two lines, then wrapped. */
        int u = side & 1 ? size + EdgeDepth(hi - size) - 32 : -EdgeDepth(-lo);
        if (!(side & 1) && lo >= s_trim[side]) u = s_trim[side];
        if ((side & 1) && hi <= size - s_trim[side]) u = size - s_trim[side] - 32;
        unsigned count[128] = {0};
        for (int k = 0; k < 2; k++) {
            const unsigned line = (unsigned)(((u / 16 + k) % (int)(vert ? h : w) + (int)(vert ? h : w)) % (int)(vert ? h : w));
            const unsigned n = vert ? w : h;
            for (unsigned i = 0; i < n; i++) {
                unsigned b = Src(0x18000 + (vert ? line * w + i : i * w + line));
                if ((b ^ flag) & 0x80) b = 0;
                count[b & 0x7F]++;
            }
        }
        unsigned best = 0, drawn = 0, total = 0;
        for (unsigned i = 1; i < 128; i++) if (count[i] > count[best]) best = i;
        /* A metatile that is not a real part of the map (under 5% of it) is
         * a feature along the edge, not ground: Aquaria's two blank (water)
         * east columns are trimmed, the lines sampled are the ones inside,
         * and the bar column there ($1D) repeated across the margin as
         * stripes (2026-12-08 playtest 3, marks 11, 30). The edge's own
         * outermost cell continues instead. */
        if (best) {
            unsigned n = 0;
            for (unsigned i = 0; i < w * h; i++) n += (Src(0x18000 + i) & 0x7F) == best;
            if (n * 20 < w * h) {
                unsigned e = Src(0x18000 + (vert ? ((side & 1) ? (h - 1) * w : 0) : ((side & 1) ? w - 1 : 0)));
                if ((e ^ flag) & 0x80) e = 0;
                best = e & 0x7F;
            }
        }
        for (unsigned i = 0; i < 128; i++) {
            total += count[i];
            if (!BlankCached(i) && (BlankCached(drawn) || count[i] > count[drawn])) drawn = i;
        }
        /* Blank there is BG2 showing through, which past the edge is BG2's
         * own far side: the forest under the mountain path drawn below and
         * above the plateau (2026-12-08 playtest 3, marks 2, 4). The edge's
         * own ground, when it is a fair part of those lines, continues it.
         * Not metatile 0: on an interiors map that is the black around the
         * rooms, and a house's wall continued as a column beside it. */
        if (best && BlankCached(best) && !BlankCached(drawn) && count[drawn] * 4 >= total) {
            /* Only ground the map is made of: Aquaria's east edge is one
             * column of a bar metatile ($1D), and repeating it filled the
             * margin with stripes (playtest 3, marks 11, 30). */
            unsigned n = 0;
            for (unsigned i = 0; i < w * h; i++) n += (Src(0x18000 + i) & 0x7F) == drawn;
            if (n * 20 >= w * h) best = drawn;
        }
        if (s_blend_voids && BlankCached(best)) best = SolidFiller();
        s_edge_fill[side] = (int)best;
        s_edge_period[side] = s_wrap_axis[vert] ? 0 : EdgePeriod(side, w, h, flag);
    }
    if (s_log > 1) fprintf(stderr, "[ffmq_ws] edge wrap %d,%d narrow %d,%d fill %02X %02X %02X %02X view %d..%d,%d..%d trim %d %d %d %d period %d %d %d %d\n",
                           s_wrap_axis[0], s_wrap_axis[1], s_narrow[0], s_narrow[1], s_edge_fill[0], s_edge_fill[1],
                           s_edge_fill[2], s_edge_fill[3], s_view_lo[0], s_view_hi[0], s_view_lo[1], s_view_hi[1],
                           s_trim[0], s_trim[1], s_trim[2], s_trim[3], s_edge_period[0], s_edge_period[1], s_edge_period[2], s_edge_period[3]);
}

/* The commonest metatile of one wrapped map row (vert) or column across the
 * span the native picture shows of it: a margin corner continues that line
 * the way the picture shows it (a black row stays black). Cached per frame. */
static int CornerFill(int vert, int u, int w, int h)
{
    static int cache_frame[2] = {-1, -1};
    static int16_t cache[2][256];
    if (cache_frame[vert] != snes_frame_counter) {
        cache_frame[vert] = snes_frame_counter;
        for (int i = 0; i < 256; i++) cache[vert][i] = -1;
    }
    const int size = vert ? h : w;
    const int line = ((u % size + size) % size) / 16;
    if (cache[vert][line & 0xFF] >= 0) return cache[vert][line & 0xFF];
    const unsigned flag = (Src(0x19B4) << 4) & 0x80, W = (unsigned)w / 16;
    unsigned count[128] = {0};
    const int lo = s_view_lo[!vert], hi = s_view_hi[!vert], span = vert ? w : h;
    for (int v = lo; v < hi; v += 16) {
        const unsigned k = (unsigned)(((v % span + span) % span) / 16);
        unsigned b = Src(0x18000 + (vert ? line * W + k : k * W + line));
        if ((b ^ flag) & 0x80) b = 0x80;
        count[b & 0x7F]++;
    }
    unsigned best = 0;
    for (unsigned i = 1; i < 128; i++) if (count[i] > count[best]) best = i;
    cache[vert][line & 0xFF] = (int16_t)best;
    return (int)best;
}

/* A seam the wrap crosses with nothing on one side: the native picture shows
 * black above Hill of Destiny's top row where its bottom row carries the
 * plateau on, so wrapping put pieces of that plateau in the sky (2026-12-08
 * playtest 3, mark 23). k: the column (vert) or row along the seam. */
static int SeamVoid(int vert, int k, unsigned w, unsigned h)
{
    const unsigned flag = (Src(0x19B4) << 4) & 0x80;
    const unsigned n = vert ? w : h;
    const unsigned at = (unsigned)((k % (int)n + (int)n) % (int)n);
    unsigned a = Src(0x18000 + (vert ? at : at * w)), b = Src(0x18000 + (vert ? (h - 1) * w + at : at * w + w - 1));
    if ((a ^ flag) & 0x80) a = 0;
    if ((b ^ flag) & 0x80) b = 0;
    const int va = BlankCached(a & 0x7F);
    const int vb = BlankCached(b & 0x7F);
    return va != vb;
}

/* A room pixel with its bias (see Bias). Sets s_force_id past a far edge. */
static void FoldPixel(int layer, uint32_t *px, uint32_t *py)
{
    s_force_id = -1;
    if (!s_edge_on) return;
    const int w = 16 * Src(0x1924), h = 16 * Src(0x1925);
    /* BG2 that scrolls with BG1 (Aquaria's water) is part of the same room:
     * past an edge that does not wrap, it repeats its edge line instead of
     * wrapping into the far side of its data, which drew Aquaria's eastern
     * margin as stripes (2026-12-08 playtest 3, marks 11, 30). */
    if (layer) {
        if (g_ppu->hScroll[1] != g_ppu->hScroll[0] || g_ppu->vScroll[1] != g_ppu->vScroll[0]) return;
        const int ux = (int)*px - s_bias.bias_x, uy = (int)*py - s_bias.bias_y;
        /* Mac's ship keeps its two layers in two halves of one map: BG1's
         * deck in columns 0-31, BG2's (offset $1A56 = 32) in 32-63. Past
         * its half, BG2 wrapped into BG1's and drew the deck a second time
         * across the sea beside the ship (2026-12-08 playtest 3, mark 15).
         * In that layout BG2's own half ends there. */
        const int halves = !(Src(0x1A4A) | Src(0x1A4B));
        const int lw = halves && Src(0x1A56) && 2 * Src(0x1A56) == Src(0x1924) ? w / 2 : w;
        const int lh = halves && Src(0x1A57) && 2 * Src(0x1A57) == Src(0x1925) ? h / 2 : h;
        if (!s_wrap_axis[0] && ux < 0) *px = (uint32_t)(s_bias.bias_x + (ux & 15));
        if (!s_wrap_axis[0] && ux >= lw) *px = (uint32_t)(s_bias.bias_x + lw - 16 + (ux & 15));
        if (!s_wrap_axis[1] && uy < 0) *py = (uint32_t)(s_bias.bias_y + (uy & 15));
        if (!s_wrap_axis[1] && uy >= lh) *py = (uint32_t)(s_bias.bias_y + lh - 16 + (uy & 15));
        return;
    }
    int fill = -1;
    EdgeFold((int)*px - s_bias.bias_x, s_view_lo[0], s_view_hi[0], w, 0, &fill);
    EdgeFold((int)*py - s_bias.bias_y, s_view_lo[1], s_view_hi[1], h, 2, &fill);
    /* The native picture shows the far side only across its own width (or
     * height): beside it, the corner of a margin past an edge is fill too.
     * The Ice Pyramid's ice paths run into the bottom edge; with the
     * picture at the top, the wrapped bottom row put a stub of ice floor in
     * the top corner of the margin, where the picture itself shows wall
     * (v0.3.4 carryover). */
    if (fill < 0) {
        const int ux = (int)*px - s_bias.bias_x, uy = (int)*py - s_bias.bias_y;
        const int past_x = ux < 0 || ux >= w, past_y = uy < 0 || uy >= h;
        if (past_y && s_wrap_axis[1] && SeamVoid(1, (ux >> 4), w >> 4, h >> 4)) {
            s_force_id = s_edge_fill[uy < 0 ? 2 : 3]; return;
        }
        if (past_x && s_wrap_axis[0] && SeamVoid(0, (uy >> 4), w >> 4, h >> 4)) {
            s_force_id = s_edge_fill[ux < 0 ? 0 : 1]; return;
        }
        if (s_seam_id >= 0) {
            /* Drawn as the seam line draws in that column (row): its cells
             * may be another level's, which the room shows as its rock. */
            const int cx = ux >> 4, cy = uy >> 4;
            /* Not on a one-plane map with a void metatile: blank there is
             * the void, and repeating the last solid column put a column of
             * Doom Castle 7F's wall in the black beside the picture at 16:9
             * (2026-12-12, issue #3). */
            const int (*to)[2] = s_bg2_wide || s_map_void >= 0 ? s_seam_keep : s_seam_inner;
            if ((cx >= 0 || s_seam_edge[0][0]) && (cx < w >> 4 || s_seam_edge[0][1])) {
                if (cx < to[0][0]) *px = (uint32_t)(s_bias.bias_x + to[0][0] * 16 + (ux & 15));
                else if (cx > to[0][1]) *px = (uint32_t)(s_bias.bias_x + to[0][1] * 16 + (ux & 15));
            }
            if ((cy >= 0 || s_seam_edge[1][0]) && (cy < h >> 4 || s_seam_edge[1][1])) {
                if (cy < to[1][0]) *py = (uint32_t)(s_bias.bias_y + to[1][0] * 16 + (uy & 15));
                else if (cy > to[1][1]) *py = (uint32_t)(s_bias.bias_y + to[1][1] * 16 + (uy & 15));
            }
        }
        /* The Focus Tower packs four floors into one 64x64 map, each
         * marked by its cells' level bit. Wrapping past the edge of one
         * landed on a piece of another and put a strip of its wall in the
         * margin beside this floor (2026-12-08 walk of playtest 3 mark 9). */
        if ((past_x && s_wrap_axis[0]) || (past_y && s_wrap_axis[1])) {
            const int W = w >> 4, H = h >> 4;
            const int cx = (((ux >> 4) % W) + W) % W, cy = (((uy >> 4) % H) + H) % H;
            if ((Src(0x18000 + cy * W + cx) ^ ((Src(0x19B4) << 4) & 0x80)) & 0x80) {
                s_force_id = s_edge_fill[past_x ? (ux < 0 ? 0 : 1) : (uy < 0 ? 2 : 3)]; return;
            }
        }
        const int out_x = ux < s_view_lo[0] || ux >= s_view_hi[0];
        const int out_y = uy < s_view_lo[1] || uy >= s_view_hi[1];
        if (past_y && out_x && !s_wrap_axis[1]) { s_force_id = CornerFill(1, uy, w, h); return; }
        if (past_x && out_y && !s_wrap_axis[0]) { s_force_id = CornerFill(0, ux, w, h); return; }
    }
    if (fill >= 0 && s_edge_period[fill]) {
        const int ux = (int)*px - s_bias.bias_x, uy = (int)*py - s_bias.bias_y;
        const int vert = fill >= 2, size = vert ? h : w, u = vert ? uy : ux;
        if (u < 0 || u >= size) {
            const int P = s_edge_period[fill], cells = size >> 4, base = s_trim[fill] >> 4;
            const int first = fill & 1 ? cells - base - P : base;
            const int c = u >> 4, col = first + (((c - first) % P) + P) % P;
            const uint32_t v = (uint32_t)((vert ? s_bias.bias_y : s_bias.bias_x) + col * 16 + (u & 15));
            if (vert) *py = v; else *px = v;
            /* the other axis past its edge too: that side's own rule */
            const int o = vert ? ux : uy, osize = vert ? w : h, oside = (vert ? 0 : 2) + (o >= osize);
            if ((o < 0 || o >= osize) && !s_wrap_axis[!vert]) {
                if (!s_edge_period[oside]) { s_force_id = s_edge_fill[oside]; return; }
                const int OP = s_edge_period[oside], ocells = osize >> 4, ob = s_trim[oside] >> 4;
                const int of = oside & 1 ? ocells - ob - OP : ob, oc = o >> 4, ocol = of + (((oc - of) % OP) + OP) % OP;
                const uint32_t ov = (uint32_t)((vert ? s_bias.bias_x : s_bias.bias_y) + ocol * 16 + (o & 15));
                if (vert) *px = ov; else *py = ov;
            }
            return;
        }
    }
    if (fill >= 0) s_force_id = s_edge_fill[fill];
}

static WsShadowSource Provide(void *context, uint32_t tx, uint32_t ty, uint16_t *entry)
{
    const int layer = (int)(intptr_t)context;
    uint32_t px = tx * 8, py = ty * 8;
    const uint32_t px0 = px, py0 = py;
    FoldPixel(layer, &px, &py);
    /* One-plane map of separate places (the Focus Tower): past its edge is
     * the void, not the floor folded back in from the edge. */
    if (!layer && s_iso_on && s_iso_void >= 0 && ((px >> 4) != (px0 >> 4) || (py >> 4) != (py0 >> 4)))
        s_force_id = s_iso_void;
    s_fill_voids = 1;
    *entry = RoomEntry(layer, px, py);
    s_force_id = -1;
    s_fill_voids = 0;
    if (s_band_override) return kWsShadowOverride;
    return s_substituted ? kWsShadowMarginOverride : kWsShadowExact;
}

/* The room pixel at the picture's screen (0,0) for this layer, from WRAM,
 * snapped to the 16 px phase of the scroll the picture uses. */
static void Camera(int layer, int *x, int *y)
{
    const int count = Ram(0x1926), facing = Ram(0x0E8B);
    const int rem = count > 15 ? 0 : count;
    const int dx = facing == 1 ? 1 : facing == 3 ? -1 : 0;
    const int dy = facing == 2 ? 1 : facing == 0 ? -1 : 0;
    int cx = (Ram(0x0E89) - 8) * 16 + 8 - dx * rem;
    int cy = (Ram(0x0E8A) - 6) * 16 + 8 - dy * rem;
    cx += ((g_ppu->hScroll[layer] - cx + 8) & 15) - 8;
    cy += ((g_ppu->vScroll[layer] - cy + 8) & 15) - 8;
    *x = cx; *y = cy;
}

/* Sampled native cells of the picture against the resolver: 40 cells, 8
 * across by 5 down. A run starts with at most kProofStart misses (a column
 * upload can be in flight at the edge) and goes on with at most kProofKeep:
 * in play a few cells legitimately differ from the room data for a while
 * (a row the streamer drew before the hero changed level, a tile an event
 * changed in VRAM only), and the old rule (one miss in 16) dropped the
 * picture to 4:3 for seconds at a time there (2026-12-07 playtest, Bone
 * Dungeon and Aquaria; the stale row is one whole sample row, 8 cells).
 * A wrong camera or another room misses far more. */
typedef struct { int misses, distinct; } Proof;
enum { kProofCells = 40, kProofStart = 2, kProofKeep = 10 };

static Proof Prove(int layer, int cam_x, int cam_y)
{
    static const uint8_t kX[8] = {4, 36, 68, 100, 132, 164, 196, 228};
    static const uint8_t kRow[5] = {16, 56, 96, 136, 176};
    const unsigned base = PPU_bgTilemapAdr(g_ppu, layer);
    const int tall = (g_ppu->bgXsc[layer] & 3) == 3;
    const unsigned h = g_ppu->hScroll[layer], v = g_ppu->vScroll[layer];
    Proof p = {0, 0};
    uint16_t first = 0;
    for (int i = 0; i < kProofCells; i++) {
        const int r = i >> 3, x = kX[i & 7] + (r & 1) * 16, row = kRow[r];
        /* 64x32 maps ($41/$49): right half at +$400. 64x64 ($4B): also the
         * bottom half at +$800. */
        const unsigned cx = ((x + h) >> 3) & 63, cy = ((row + v) >> 3) & (tall ? 63 : 31);
        const unsigned addr = base + ((cx & 32) << 5) + ((cy & 32) << 6) + ((cy & 31) << 5) + (cx & 31);
        const uint16_t native = g_ppu->vram[addr & 0x7FFF];
        const uint32_t wx = (uint32_t)(cam_x + s_bias.bias_x + x), wy = (uint32_t)(cam_y + s_bias.bias_y + row);
        uint16_t mine = RoomEntry(layer, wx, wy);
        if (native != mine && !layer) {
            /* Rooms with two levels ($19B4 bit 3: Aquaria's ice, Bone
             * Dungeon): a hop between them flips the level at once, but the
             * picture is only redrawn as rows stream in, so for a while
             * cells of the other level are still on screen. They prove
             * this room as well as current ones do. */
            s_flag_xor = 0x80;
            const uint16_t other = RoomEntry(layer, wx, wy);
            s_flag_xor = 0;
            if (native == other) mine = other;
        }
        if (native != mine) {
            p.misses++;
            if (s_log > 2)
                fprintf(stderr, "[ffmq_ws]   miss L%d x=%d row=%d native=%04X mine=%04X\n", layer, x, row, native, mine);
        }
        if (i == 0) first = native;
        else if (native != first) p.distinct = 1;
    }
    return p;
}

static uint16_t NativeEntry(int layer, int x, int row)
{
    const unsigned base = PPU_bgTilemapAdr(g_ppu, layer);
    const int tall = (g_ppu->bgXsc[layer] & 3) == 3;
    const unsigned cx = ((x + g_ppu->hScroll[layer]) >> 3) & 63, cy = ((row + g_ppu->vScroll[layer]) >> 3) & (tall ? 63 : 31);
    const unsigned addr = base + ((cx & 32) << 5) + ((cy & 32) << 6) + ((cy & 31) << 5) + (cx & 31);
    return g_ppu->vram[addr & 0x7FFF];
}

/* Per visible BG1 row: the level its cells were drawn with (see s_row_xor).
 * A row switches only when most of its sampled cells match the other level
 * and fewer match the current one, so rooms whose levels agree never flip. */
static void RowLevels(int cam_x, int cam_y)
{
    memset(s_row_xor, 0, sizeof s_row_xor);
    const unsigned h = Src(0x1925);
    if (!h) return;
    for (int sy = 8; sy < kHudLine; sy += 16) {
        int cur = 0, oth = 0;
        const uint32_t wy = (uint32_t)(cam_y + s_bias.bias_y + sy);
        for (int sx = 8; sx < 256; sx += 16) {
            const uint16_t native = NativeEntry(0, sx, sy);
            const uint32_t wx = (uint32_t)(cam_x + s_bias.bias_x + sx);
            const uint16_t a = RoomEntry(0, wx, wy);
            s_flag_xor = 0x80;
            const uint16_t b = RoomEntry(0, wx, wy);
            s_flag_xor = 0;
            if (a == b) continue;
            cur += native == a;
            oth += native == b;
        }
        if (oth >= 3 && oth > 2 * cur) {
            s_row_xor[((wy >> 4) % h) & 0xFF] = 0x80;
            if (s_log > 2)
                fprintf(stderr, "[ffmq_ws] f=%d row %u drawn as the other level (%d/%d)\n",
                        snes_frame_counter, (wy >> 4) % h, oth, cur);
        }
    }
}

/* ---- the frame ----------------------------------------------------------- */

static int s_streak;          /* consecutive proven frames */
/* The cameras the last proven frame used (BG1, and BG2 if it was proven). */
static int s_last_cam_x, s_last_cam_y, s_last_cam1_x, s_last_cam1_y, s_last_second;
static int s_last_scroll[2][2];   /* and the scroll registers it was drawn with */

/* How far a layer's scroll moved since the last proven frame (10-bit regs). */
static int ScrollDelta(int layer, int axis)
{
    const int now = axis ? g_ppu->vScroll[layer] : g_ppu->hScroll[layer];
    const int d = (now - s_last_scroll[layer][axis]) & 0x3FF;
    return d >= 0x200 ? d - 0x400 : d;
}
/* Margins of the last widened picture, for the field objects (below). */
static int s_obj_left, s_obj_right;
static void SyncFieldObjectHook(void);
static void ZoomNoteField(int ok);
static void ZoomDrawBands(void);
static int s_zoom_ok;
static int s_zoom_wipe, s_zoom_battle, s_wipe_open;     /* this frame: the battle box wipe / a battle */
static int16_t s_win_l[225], s_win_r[225];  /* window 1 per line, this frame */
static int MapMarkerFullX(unsigned slot, int raw);

static int Clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* ---- the floor badge -------------------------------------------------------
 *
 * In dungeons the game shows the floor ("B1", "3F") in a small BG3 box at the
 * bottom right of the field: frame tiles $F7-$FC, three rows high. Widened,
 * it belongs at the bottom right of the wide (and zoomed) picture, not of the
 * 4:3 one. BG3's vertical scroll is set per line by HDMA, so the box's lines
 * come from the scroll each line was drawn with on the previous frame (the
 * box does not move). Width and height limits keep a dialog window, which
 * uses other tiles anyway, from ever matching. */
static uint16_t s_bg3_v[225], s_bg3_h[225], s_bg3_vn[225], s_bg3_hn[225];
static struct { int on, x0, x1, y0, y1, c0, r0; } s_badge;
static uint16_t s_badge_cells[3][8];
static int s_badge_zoomed;

static unsigned Bg3Cell(int cx, int cy)
{
    const unsigned sc = g_ppu->bgXsc[2], base = PPU_bgTilemapAdr(g_ppu, 2);
    const int w64 = sc & 1, h64 = (sc >> 1) & 1;
    cx &= w64 ? 63 : 31; cy &= h64 ? 63 : 31;
    unsigned a = base + (cy & 31) * 32 + (cx & 31);
    if (cx & 32) a += 0x400;
    if (cy & 32) a += w64 ? 0x800 : 0x400;
    return g_ppu->vram[a & 0x7FFF];
}

static void BadgeFind(void)
{
    s_badge.on = 0;
    if (!((g_ppu->screenEnabled[0] | g_ppu->screenEnabled[1]) & 4)) return;
    const unsigned sc = g_ppu->bgXsc[2];
    const int cols = sc & 1 ? 64 : 32, rows = sc & 2 ? 64 : 32;
    for (int r = 0; r < rows - 2; r++)
        for (int c = 0; c < cols - 2; c++) {
            if ((Bg3Cell(c, r) & 0x3FF) != 0xF7 || (Bg3Cell(c + 1, r) & 0x3FF) != 0xFC) continue;
            int c1 = c + 1;
            while (c1 < c + 7 && (Bg3Cell(c1, r) & 0x3FF) == 0xFC) c1++;
            if ((Bg3Cell(c1, r) & 0x3FF) != 0xF9 || (Bg3Cell(c, r + 2) & 0x3FF) != 0xF8) continue;
            /* Its lines, from last frame's per-line scroll. */
            int y0 = -1, y1 = -1;
            for (int y = 1; y < kHudLine; y++) {
                const int my = ((y + s_bg3_v[y]) & (rows * 8 - 1)) >> 3;
                if (my >= r && my <= r + 2) { if (y0 < 0) y0 = y; y1 = y + 1; }
                else if (y0 >= 0) break;
            }
            if (y0 < 0 || y1 - y0 > 24) return;
            const int x0 = ((c * 8 - s_bg3_h[y0]) & (cols * 8 - 1));
            const int x1 = x0 + (c1 + 1 - c) * 8;
            if (x1 > 256) return;
            s_badge.on = 1; s_badge.x0 = x0; s_badge.x1 = x1; s_badge.y0 = y0; s_badge.y1 = y1;
            s_badge.c0 = c; s_badge.r0 = r;
            return;
        }
}

/* Move it: unclamp BG3 and give every line an elastic band, an identity copy
 * except on the badge's lines, where its columns go to the right margin
 * (zoomed: nowhere; ZoomDrawBadge draws it in the frame instead). */
static void BadgePlace(int right)
{
    PpuSetWidescreenBg3Widen(g_ppu, 0);
    for (uint8_t sl = 3; sl < 6; sl++) PpuSetWidescreenLayerElasticBandSlot(g_ppu, sl, 2, 0, 0, NULL, 0);
    if (!s_badge.on || right <= 0) { s_badge.on = 0; return; }
    const int zoom = s_zoom > 100 && s_zoom_frame;
    s_badge_zoomed = zoom;
    if (zoom)
        for (int cy = 0; cy < 3; cy++)
            for (int cx = 0; cx < (s_badge.x1 - s_badge.x0) / 8 && cx < 8; cx++)
                s_badge_cells[cy][cx] = (uint16_t)Bg3Cell(s_badge.c0 + cx, s_badge.r0 + cy);
    const PpuWsElasticSeg id = {0, 256, 0, 256};
    PpuWsElasticSeg segs[3];
    int n = 0;
    segs[n++] = (PpuWsElasticSeg){0, (int16_t)s_badge.x0, 0, (int16_t)s_badge.x0};
    if (s_badge.x1 < 256) segs[n++] = (PpuWsElasticSeg){(int16_t)s_badge.x1, 256, (int16_t)s_badge.x1, 256};
    if (!zoom) {
        if (s_badge.x0 + right < 256) { s_badge.on = 0; return; }   /* would overlap: leave it native */
        segs[n++] = (PpuWsElasticSeg){(int16_t)s_badge.x0, (int16_t)s_badge.x1,
                                      (int16_t)(s_badge.x0 + right), (int16_t)(s_badge.x1 + right)};
    }
    PpuSetWidescreenLayerClamp(g_ppu, g_ppu->wsLayerClamp & ~4);
    PpuSetWidescreenBg3Widen(g_ppu, 1);
    PpuSetWidescreenLayerElasticBandSlot(g_ppu, 3, 2, 1, (uint8_t)s_badge.y0, &id, 1);
    PpuSetWidescreenLayerElasticBandSlot(g_ppu, 4, 2, (uint8_t)s_badge.y0, (uint8_t)s_badge.y1, segs, (uint8_t)n);
    PpuSetWidescreenLayerElasticBandSlot(g_ppu, 5, 2, (uint8_t)s_badge.y1, 225, &id, 1);
}

static void FieldPolicy(void)
{
    int w = Ram(0x1924), h = Ram(0x1925);
    const unsigned shown = g_ppu->screenEnabled[0] | g_ppu->screenEnabled[1];
    const int picture = (g_ppu->bgmode & 7) == 1 && !(g_ppu->inidisp & 0x80) &&
        g_ppu->bgXsc[0] == 0x41 && (g_ppu->bgXsc[1] == 0x49 || g_ppu->bgXsc[1] == 0x4B) &&
        (shown & 1);
    int field = picture && w >= 32 && w <= 64 && h >= 32 && h <= 64;
    int cam_x = 0, cam_y = 0, second = 0, ox = 0, oy = 0, cam1_x = 0, cam1_y = 0;
    Proof p0 = {kProofCells, 0}, p1 = {0, 1};
    s_frozen = 0;
    /* Not over the resident backdrop ($4B): it is drawn in the margins too,
     * so a cell that draws nothing shows its sky and mountains, not a hole.
     * Made solid, Mount Gale's sky stopped at the picture's edge against a
     * slab of rock (2026-12-09 playtest 4, marks 17, 18). */
    s_blend_voids = (g_ppu->cgadsub & 0x01) && PPU_addSubscreen(g_ppu) && (g_ppu->screenEnabled[1] & 2) &&
                    g_ppu->bgXsc[1] != 0x4B;
    if (field) {
        s_bias.bias_x = 2 * 16 * w;
        s_bias.bias_y = 2 * 16 * h;
        int limit = s_streak ? kProofKeep : kProofStart;
        int tile_x, tile_y;
        Camera(0, &tile_x, &tile_y);
        /* Candidates, best proof wins (ties: the earlier one).
         * - The camera from the hero's tile and step counter (Camera).
         * - The last proven camera moved by the scroll since: right through
         *   moves Camera cannot model (turtle and stepping-stone jumps, the
         *   $01:95E8 hop with its own counter and arc, scripted walks).
         * - WRAM can be a frame ahead of the picture: on the frame a step is
         *   decided the hero's tile ($0E89/$0E8A) has moved while the picture
         *   has not, a whole metatile off; the neighbouring metatiles. */
        int cand[7][2], nc = 0;
        cand[nc][0] = tile_x; cand[nc][1] = tile_y; nc++;
        if (s_streak) {
            cand[nc][0] = s_last_cam_x + ScrollDelta(0, 0);
            cand[nc][1] = s_last_cam_y + ScrollDelta(0, 1);
            nc++;
        }
        static const int8_t kTry[4][2] = {{-16, 0}, {16, 0}, {0, -16}, {0, 16}};
        for (int i = 0; i < 4; i++) {
            cand[nc][0] = tile_x + kTry[i][0]; cand[nc][1] = tile_y + kTry[i][1]; nc++;
        }
        int pick = 0;
        for (int i = 0; i < nc; i++) {
            Proof p = Prove(0, cand[i][0], cand[i][1]);
            if (i == 0 || p.misses < p0.misses) { p0 = p; cam_x = cand[i][0]; cam_y = cand[i][1]; pick = i; }
            if (p0.misses == 0) break;
        }
        /* Some rooms never match their map exactly: events draw into VRAM
         * only (Bone Dungeon's sand path and bones, 8 of 40 cells). The
         * camera straight from the hero's tile may start a run with as many
         * misses as a running one keeps; a guessed neighbour must be nearly
         * exact. */
        if (pick == 0) limit = kProofKeep;
        ox = cam_x - tile_x; oy = cam_y - tile_y;
        second = Ram(0x1A4C) == 1 && (shown & 2);
        if (second) {
            Camera(1, &cam1_x, &cam1_y);
            cam1_x += ox; cam1_y += oy;
            p1 = Prove(1, cam1_x, cam1_y);
            if (p1.misses > 0 && s_streak && s_last_second) {
                const int kx = s_last_cam1_x + ScrollDelta(1, 0), ky = s_last_cam1_y + ScrollDelta(1, 1);
                const Proof q = Prove(1, kx, ky);
                if (q.misses < p1.misses) { p1 = q; cam1_x = kx; cam1_y = ky; }
            }
            /* A second layer that cannot be proven stays inside 256. */
            if (p1.misses > limit) second = 0;
        }
        /* A uniform screen proves nothing; it may only continue a run. */
        field = p0.misses <= limit && (p0.distinct || s_streak);
    }
    /* Leaving a room (stairs, doors, out to the world map) the game moves
     * the hero and loads the next room's data on the same frame, then wipes
     * the old picture out over a dozen frames. A run proven up to the last
     * frame goes on from the copy of that frame's room data and its cameras,
     * as long as the picture still proves them. */
    if (!field && picture && s_streak >= 2 && s_snap_valid) {
        s_frozen = 1;
        w = Src(0x1924); h = Src(0x1925);
        s_bias.bias_x = 2 * 16 * w;
        s_bias.bias_y = 2 * 16 * h;
        /* The picture can still scroll that frame (the step finishing). */
        const int fx = s_last_cam_x + ScrollDelta(0, 0), fy = s_last_cam_y + ScrollDelta(0, 1);
        p0 = Prove(0, fx, fy);
        field = p0.misses <= kProofKeep;
        if (s_log > 1)
            fprintf(stderr, "[ffmq_ws] f=%d frozen last=%d,%d misses=%d w=%d h=%d scroll=%d,%d live w=%d h=%d\n",
                    snes_frame_counter, s_last_cam_x, s_last_cam_y, p0.misses, w, h,
                    g_ppu->hScroll[0], g_ppu->vScroll[0], Ram(0x1924), Ram(0x1925));
        if (field) {
            cam_x = fx; cam_y = fy;
            second = s_last_second;
            if (second) {
                cam1_x = s_last_cam1_x + ScrollDelta(1, 0);
                cam1_y = s_last_cam1_y + ScrollDelta(1, 1);
                p1 = Prove(1, cam1_x, cam1_y);
                if (p1.misses > kProofKeep) second = 0;
            }
        } else {
            s_frozen = 0;
            w = Ram(0x1924); h = Ram(0x1925);
        }
    }
    /* BG2 at $4B (64x64, on the subscreen too) is a resident backdrop. */
    /* BG2 is a resident pattern the margins can repeat straight from VRAM:
     * the 64x64 backdrop ($4B), or $1A4C = 3, where it is the floor pattern
     * under the room (the tavern's: without it, the edges of furniture showed
     * black in the margins). */
    /* Src, not Ram: frozen, WRAM already holds the next room's $1A4C. Read live
     * it dropped this room's floor pattern from the margins for the frames of
     * the exit wipe, or let a BG2 that is not a pattern in (2026-12-27). */
    const unsigned kind = Src(0x1A4C);
    const int backdrop = !second && (g_ppu->bgXsc[1] == 0x4B || kind == 3 || kind == 4);
    s_bg2_wide = second || backdrop;
    s_streak = field ? s_streak + 1 : 0;
    const int active = s_streak >= 2;
    if (field) {
        s_last_cam_x = cam_x; s_last_cam_y = cam_y;
        s_last_cam1_x = cam1_x; s_last_cam1_y = cam1_y; s_last_second = second;
        for (int l = 0; l < 2; l++) {
            s_last_scroll[l][0] = g_ppu->hScroll[l];
            s_last_scroll[l][1] = g_ppu->vScroll[l];
        }
        /* Frozen, the hero ($0E89/$0E8A) is already in the next room, so
         * the isolation would grow from the wrong cell and let a piece of a
         * neighbouring interior into the margins for the frames of the wipe
         * (v0.3.4 carryover, the teleport and exit wipes). The last proven
         * frame's isolation still fits the snapshot. */
        if (!s_frozen) {
            s_cam_cell[0] = (ox + 8) >> 4; s_cam_cell[1] = (oy + 8) >> 4;
            Snapshot(); RoomIsolate();
            IsoRemember((Src(0x19B4) << 4) & 0x80);
        }
    }
    const int budget = g_ppu->extraLeftRight;
    int left = 0, right = 0;
    if (active) {
        /* The room wraps (the builder wraps it, and so does the picture
         * when the hero walks past an edge), so the margins show the wrapped
         * map too instead of a black band that slides with the camera.
         * FFMQ_WS_EDGE=black restores the cut at the room edge. */
        static int edge_black = -1;
        if (edge_black < 0) { const char *e = getenv("FFMQ_WS_EDGE"); edge_black = e && !strcmp(e, "black"); }
        /* Never wider than the room itself, or the same columns would show
         * at both edges (a 32-metatile room is 512 px; zoomed out, 21:9 and
         * 32:9 frames are wider). The rest stays black, fixed at the frame
         * edges. */
        const int room_budget = (16 * w - 256) / 2;
        static int edge_wrap0 = -1;
        if (edge_wrap0 < 0) { const char *e = getenv("FFMQ_WS_EDGE"); edge_wrap0 = e && !strcmp(e, "wrap"); }
        /* With the edge fill on, a narrow room's margins run past its edges
         * into that fill instead of stopping at black bars. */
        s_narrow[0] = 16 * (int)w <= 256 + 2 * budget;
        s_narrow[1] = 16 * (int)h <= (224 * s_zoom / 100);
        if (s_log > 1) fprintf(stderr, "[ffmq_ws] narrow budget %d room %dx%d zoom %d frame %d\n", budget, w, h, s_zoom, s_zoom_frame);
        const int side = budget < room_budget || (!edge_wrap0 && !edge_black) ? budget : room_budget;
        left = edge_black ? Clamp(cam_x, 0, side) : side;
        right = edge_black ? Clamp(16 * w - (cam_x + 256), 0, side) : side;
        /* Everywhere, the world map included (its top edge showed the far
         * south as a black slab, 2026-12-08 playtest 2, mark 19); not with
         * FFMQ_WS_EDGE=wrap. */
        static int edge_wrap = -1;
        if (edge_wrap < 0) { const char *e = getenv("FFMQ_WS_EDGE"); edge_wrap = e && !strcmp(e, "wrap"); }
        s_edge_on = !edge_wrap;
        s_view_lo[0] = cam_x; s_view_hi[0] = cam_x + 256;
        /* The status bar hides BG1 below line 176: the game never shows
         * those rows, so they are not the picture's (with them, the zoomed
         * band under the mountain path drew the map's far side, its forest,
         * 2026-12-08 playtest 3, marks 2, 4). Nor the first 8 lines, blank
         * in the field: at the top of the Lava Dome they hold the map's
         * bottom row wrapped round, its lava, which the zoomed band drew as
         * an orange line across the whole width (2026-12-08 walk of
         * playtest 2, marks 19, 20). */
        s_view_lo[1] = cam_y + 8; s_view_hi[1] = cam_y + 176;
        s_trunk_room = kind == 8;
        if (s_edge_on) EdgeFillers(); else s_map_void = -1;
        if (!s_frozen) RowLevels(cam_x, cam_y);
        for (int layer = 0; layer < 1 + second; layer++) {
            const int x = layer ? cam1_x : cam_x, y = layer ? cam1_y : cam_y;
            WsShadowSetWorld(layer, (uint32_t)(x + s_bias.bias_x), (uint32_t)(y + s_bias.bias_y));
            WsShadowSetScroll(layer, g_ppu->hScroll[layer], g_ppu->vScroll[layer]);
            WsShadowSetWorldProvider(layer, Provide, (void *)(intptr_t)layer, false);
            WsShadowSetBlankTile(layer, -1);
        }
        /* The resident backdrop ($4B) is one 512 px picture: the sky, the
         * distant mountains and the forest of Mount Gale cover only the part
         * the native picture shows, and past it the margins drew the rest of
         * that VRAM, rock, as slabs on both sides of the sky (2026-12-09
         * playtest 4, marks 17, 18). Its rows repeat; fold them. */
        if (backdrop && g_ppu->bgXsc[1] == 0x4B && kind == 2) WsShadowSetPeriodicFold(1);
        WsShadowFrame(g_ppu);
        PpuSetExtraSideSpace(g_ppu, left, right, 0);
        /* The wipe into a battle is a box closing on the hero (then a mosaic
         * zoom), and the way back opens one: window 1 on every layer, clip
         * to black outside it ($2130 bits 6-7 = 01; $40 going in, $50 coming
         * out), edges from HDMA. Scaled across the widened frame about the
         * box's centre, it covers the whole picture on the same point
         * instead of cutting the margins off. Only that set-up: other
         * window uses keep their native edges. */
        s_wipe_open = 0;
        if (g_ppu->windowsel == 0x00222222 && (g_ppu->cgwsel & 0xC0) == 0x40) {
            /* Zoomed out the frame is taller too, and a box scaled only
             * across it went flat, with the bands above and below cut off
             * on its first frame (the bone tunnel's doors, 2026-12-09
             * playtest 4). There the PPU leaves the window open and
             * FfmqWideDrawFrame applies the box to the finished frame,
             * scaled about its centre both ways. */
            if (s_zoom_frame && active) { PpuSetWidescreenWindowOpen(g_ppu, 0x3F); s_wipe_open = 1; }
            else PpuSetWidescreenWindowScale(g_ppu, 0x3F, 0x01);
        }
        /* BG3 (status and dialog windows) stays inside 256, and so does BG2
         * when it is not this room's second map layer. */
        static int clamp_env = -2;
        if (clamp_env == -2) { const char *e = getenv("FFMQ_WS_CLAMP"); clamp_env = e ? (int)strtol(e, NULL, 16) : -1; }
        PpuSetWidescreenLayerClamp(g_ppu, clamp_env >= 0 ? clamp_env : second || backdrop ? 0x0C : 0x0E);
        /* Below line 184 BG1/BG2 belong to the window system, not the room. */
        PpuSetWidescreenLayerClampBand(g_ppu, 0, kHudLine, kLastLine);
        PpuSetWidescreenLayerClampBand(g_ppu, 1, kHudLine, kLastLine);
        BadgeFind();
        BadgePlace(right);
        if (clamp_env >= 0 && !(clamp_env & 4)) PpuSetWidescreenBg3Widen(g_ppu, 1);
        /* OAM X is nine bits, so a parked sprite (X $180, or anything the
         * game pushed off one side) reads as a margin position once the
         * margins are wide. Decode strictly, like hardware, except for the
         * field-object slots ($01:A639: sprites $20-$2F and $38-$7F) that
         * hold a position rather than the parked $80/$E0: only the game's
         * visible tiles and FfmqWideFieldObjects' margin tiles do. Taken
         * from the OAM being drawn, so it matches the picture exactly. */
        uint8_t hints[16] = {0};
        memset(g_ppu->wsOamFullXValid, 0, sizeof g_ppu->wsOamFullXValid);
        if (s_frozen) {
            /* The objects in WRAM may already be the next room's: no
             * sprite goes in the margins while the old picture is wiped. */
        } else if (Ram(0x0E91) == 0) {
            /* The world map: its markers ($01:E633, sprites $40-$7F) are
             * the only sprites that belong in the margins. Their X comes
             * from the list FfmqWideMapMarkersEnd built. */
            for (unsigned s = 0x40; s < 0x80; s++) {
                const uint16_t xy = g_ppu->oam[2 * s];
                const int raw = (xy & 0xFF) | ((g_ppu->highOam[s >> 2] >> ((s & 3) * 2)) & 1) << 8;
                const int x = MapMarkerFullX(s - 0x40, raw);
                if (x == INT16_MIN) continue;
                hints[s >> 3] |= (uint8_t)(1u << (s & 7));
                PpuWsSetOamFullX(g_ppu, s, (int16_t)x);
            }
        } else {
            /* Nine bits cannot tell a left-margin tile (raw X = 512 + x) from a
             * right-margin one (raw X = x) once the margins total more than 248
             * (21:9 and wider), so every margin tile gets its full X
             * (PpuWsSetOamFullX). The side comes from its object's position in
             * WRAM: that can run a frame ahead of the picture, a few pixels,
             * while the two candidates are 512 apart. Set here, for the OAM
             * being drawn, so the coordinate and the picture always agree; the
             * PPU still checks the low nine bits against OAM. */
            for (unsigned s = 0x20; s < 0x80; s++) {
                if (s >= 0x30 && s < 0x38) continue;
                const uint16_t xy = g_ppu->oam[2 * s];
                if (xy == 0xE080) continue;                       /* parked */
                hints[s >> 3] |= (uint8_t)(1u << (s & 7));
                const int raw = (xy & 0xFF) | ((g_ppu->highOam[s >> 2] >> ((s & 3) * 2)) & 1) << 8;
                if (raw < 256) continue;                          /* plainly on screen */
                const unsigned n = s < 0x30 ? (s - 0x20) >> 2 : 4 + ((s - 0x38) >> 2);
                const uint32_t o = 0x1A62 + n * 0x1A;
                int ox = ((Ram(o + 0x23) | Ram(o + 0x24) << 8) + (int8_t)Ram(o + 0x19)) & 0x3FF;
                if (ox >= 0x200) ox -= 0x400;
                const int near = ox + (int)(s & 1) * 8;
                const int rx = raw, lx = raw - 512;
                PpuWsSetOamFullX(g_ppu, s, (int16_t)(abs(rx - near) <= abs(lx - near) ? rx : lx));
            }
        }
        PpuWsEnableOamFullX(g_ppu, true);
        PpuWsSetOamLeftHints(g_ppu, hints);
        PpuWsSetOamRightHints(g_ppu, hints);
        g_ppu->wsOamMotionGraceOn = 0;
    } else {
        PpuWsEnableOamFullX(g_ppu, false);
        PpuWsSetOamLeftHints(g_ppu, NULL);
        PpuWsSetOamRightHints(g_ppu, NULL);
        g_ppu->wsOamMotionGraceOn = 1;
    }
    /* The box wipe into a battle stays zoomed: ZoomDrawBands blacks the
     * bands once the box no longer spans the whole native picture. */
    s_zoom_wipe = g_ppu->windowsel == 0x00222222 && (g_ppu->cgwsel & 0xC0) == 0x40;
    /* Frozen (leaving: the next room is loading while the old picture is
     * wiped) the bands draw from the snapshot like the margins, without the
     * objects; dropping the zoom there showed the 4:3 picture blown up. */
    ZoomNoteField(active);
    /* With full X the objects reach the whole margin on both sides. */
    s_obj_left = active && !s_frozen ? left : 0;
    s_obj_right = active && !s_frozen ? right : 0;
    if (s_log) {
        static int last_active = -1;
        static unsigned n;
        if (s_log > 1 || active != last_active || !(n++ % 120))
            fprintf(stderr, "[ffmq_ws] f=%d room=%dx%d cam=%d,%d miss=%d/%d second=%d 1a4c=%d "
                    "off=%d,%d streak=%d active=%d L=%d R=%d bgsc=%02X/%02X mode=%d ini=%02X tm=%02X/%02X "
                    "win=%08X tmw=%02X/%02X w1=%d,%d w2=%d,%d cgw=%02X mos=%02X hero=%d,%d\n",
                    snes_frame_counter, w, h, cam_x, cam_y, p0.misses, p1.misses, second, Ram(0x1A4C),
                    ox, oy, s_streak, active, left, right, g_ppu->bgXsc[0], g_ppu->bgXsc[1],
                    g_ppu->bgmode & 7, g_ppu->inidisp, g_ppu->screenEnabled[0], g_ppu->screenEnabled[1],
                    (unsigned)g_ppu->windowsel, g_ppu->screenWindowed[0], g_ppu->screenWindowed[1],
                    g_ppu->window1left, g_ppu->window1right, g_ppu->window2left, g_ppu->window2right,
                    g_ppu->cgwsel, g_ppu->mosaic, Ram(0x0E89), Ram(0x0E8A));
        last_active = active;
    }
}

/* Battles: mode 1, BG1 the enemies at $4000 (32x64), BG2 the backdrop at
 * $4800 (32x64), BG3 the menus and status. The backdrop is a 256 px ring
 * drawn as tiled pattern, so it repeats seamlessly into the margins straight
 * from VRAM; the enemies would repeat too, so BG1 stays inside 256. */
/* The ending (room $05: the ship at sea, the staff roll, "The End") is a
 * scene, not a room. Its sea and cloud bank are BG1/BG2 maps that wrap and
 * scroll line by line; as a room, the margins drew the cloud bank from one
 * camera (a jagged edge), and the zoom kept its bottom lines native-size, a
 * second "The End" in a 4:3 box (2026-12-08 playtest 3, marks 20-22). Here
 * the layers fill the margins themselves, like a battle; BG3 (the
 * staff roll, "The End", the status bar) stays in the native picture, and
 * the field zoom stays off. */
static int s_ending;
static int EndingPolicy(void)
{
    if (Ram(0x0E91) != 0x05 || (g_ppu->bgmode & 7) != 1 || (g_ppu->inidisp & 0x80)) return 0;
    static const uint8_t none[16];
    s_ending = 1;
    s_streak = 0;
    s_frozen = 0;
    s_obj_left = s_obj_right = 0;
    const int budget = g_ppu->extraLeftRight;
    PpuSetExtraSideSpace(g_ppu, budget, budget, 0);
    /* The scene is 32 metatiles wide and seamless: each line repeats its
     * own 256 pixels. Past that the layers' maps hold leftovers. */
    PpuSetWidescreenLayerClamp(g_ppu, 0x04);
    PpuSetWidescreenLayerRepeat(g_ppu, 0x03);
    /* No status-bar band: under "The End" the sea runs to the bottom. */
    PpuSetWidescreenLayerClampBand(g_ppu, 0, 0, 0);
    PpuSetWidescreenLayerClampBand(g_ppu, 1, 0, 0);
    PpuWsEnableOamFullX(g_ppu, false);
    PpuWsSetOamLeftHints(g_ppu, none);
    PpuWsSetOamRightHints(g_ppu, none);
    g_ppu->wsOamMotionGraceOn = 0;
    return 1;
}

static int BattlePolicy(void)
{
    const unsigned shown = g_ppu->screenEnabled[0] | g_ppu->screenEnabled[1];
    /* The way out of a battle is the field's box wipe (window 1 on every
     * layer, clip to black outside, $2130 = $40) closing on the party, then
     * a mosaic zoom inside it. Mosaic is otherwise the battle intro's, which
     * stays 4:3. */
    const int wipe = g_ppu->windowsel == 0x00222222 && (g_ppu->cgwsel & 0xC0) == 0x40;
    static int mosaic_ok = -1;   /* FFMQ_WS_BATTLE_MOSAIC=0: the old rule, mosaic frames at 4:3 */
    if (mosaic_ok < 0) { const char *e = getenv("FFMQ_WS_BATTLE_MOSAIC"); mosaic_ok = !(e && *e == '0'); }
    if ((g_ppu->bgmode & 7) != 1 || (g_ppu->inidisp & 0x80) || (!mosaic_ok && g_ppu->mosaic & 0x0F && !wipe) ||
        g_ppu->bgXsc[0] != 0x42 || g_ppu->bgXsc[1] != 0x4A || !(shown & 1)) {
        if (s_log > 1 && g_ppu->bgXsc[0] == 0x42)
            fprintf(stderr, "[ffmq_ws] f=%d battle no: mode=%d ini=%02X mos=%02X bgsc=%02X/%02X tm=%02X/%02X win=%08X cgw=%02X\n",
                    snes_frame_counter, g_ppu->bgmode & 7, g_ppu->inidisp, g_ppu->mosaic, g_ppu->bgXsc[0], g_ppu->bgXsc[1],
                    g_ppu->screenEnabled[0], g_ppu->screenEnabled[1], (unsigned)g_ppu->windowsel, g_ppu->cgwsel);
        return 0;
    }
    static int mode = -1;
    if (mode < 0) mode = getenv("FFMQ_WS_BATTLE") ? atoi(getenv("FFMQ_WS_BATTLE")) : 1;
    s_streak = 0;
    s_obj_left = s_obj_right = 0;
    s_zoom_battle = 1;
    if (!mode) return 1;
    const int budget = g_ppu->extraLeftRight;
    PpuSetExtraSideSpace(g_ppu, budget, budget, 0);
    PpuSetWidescreenLayerClamp(g_ppu, 0x0D);
    /* Dark King's arena ($0A9C = 0) has its floating platform in the
     * backdrop, lines 112-183; repeated it would float two more beside it.
     * Those lines keep only the native backdrop: empty space in the margins.
     * (Repeating an edge strip instead smears the nebula streaks.) */
    PpuSetWidescreenLayerClampBand(g_ppu, 1, Ram(0x0A9C) == 0x00 ? 112 : kHudLine, kLastLine);
    /* Scaled about the box's centre, the wipe covers the whole widened
     * picture instead of cutting the margins off on its first frame. */
    if (wipe) PpuSetWidescreenWindowScale(g_ppu, 0x3F, 0x01);
    static const uint8_t none[16];
    PpuWsEnableOamFullX(g_ppu, false);
    PpuWsSetOamLeftHints(g_ppu, none);
    PpuWsSetOamRightHints(g_ppu, none);
    g_ppu->wsOamMotionGraceOn = 0;
    return 1;
}

static void Observe(const struct Ppu *ppu, unsigned line, void *context)
{
    (void)context;
    if (line < 225) {
        s_bg3_vn[line] = ppu->vScroll[2]; s_bg3_hn[line] = ppu->hScroll[2];
        s_win_l[line] = ppu->window1left; s_win_r[line] = ppu->window1right;
        if (s_log > 4)
            fprintf(stderr, "[ffmq_ws] line %u bg1=%d,%d bg2=%d,%d tm=%02X ts=%02X cgw=%02X cga=%02X mos=%02X ini=%02X\n", line,
                    ppu->hScroll[0], ppu->vScroll[0], ppu->hScroll[1], ppu->vScroll[1], ppu->screenEnabled[0],
                    ppu->screenEnabled[1], ppu->cgwsel, ppu->cgadsub, ppu->mosaic, ppu->inidisp);
    }
    if (line == 224) { memcpy(s_bg3_v, s_bg3_vn, sizeof s_bg3_v); memcpy(s_bg3_h, s_bg3_hn, sizeof s_bg3_h); }
    if (line == kFirstLine && !EndingPolicy() && !BattlePolicy()) FieldPolicy();
}

/* ---- debug: FFMQ_WS_DUMP=<frame> ------------------------------------------
 * Writes ws_room.ppm (the whole BG1 room from the resolver, the native view
 * outlined red, cells RoomIsolate hides tinted), ws_bg1.ppm and ws_bg2.ppm
 * (the BG1/BG2 tilemaps as VRAM holds them, scroll window outlined), and
 * ws_dump.txt (registers and state) into the working folder. */
static uint32_t DumpPixel(int layer, uint16_t e, unsigned px, unsigned py)
{
    const unsigned base = PPU_bgTileAdr(g_ppu, layer);
    unsigned tx = px & 7, ty = py & 7;
    if (e & 0x4000) tx = 7 - tx;
    if (e & 0x8000) ty = 7 - ty;
    const unsigned t = base + (e & 0x3FF) * 16;
    const uint16_t lo = g_ppu->vram[(t + ty) & 0x7FFF], hi = g_ppu->vram[(t + ty + 8) & 0x7FFF];
    const unsigned bit = 7 - tx;
    const unsigned c = ((lo >> bit) & 1) | ((lo >> (bit + 8)) & 1) << 1 | ((hi >> bit) & 1) << 2 | ((hi >> (bit + 8)) & 1) << 3;
    if (!c) return 0x000000;
    const uint16_t col = g_ppu->cgram[(((e >> 10) & 7) * 16 + c) & 0xFF];
    return ((col & 31) << 19) | (((col >> 5) & 31) << 11) | (((col >> 10) & 31) << 3);
}

static void DumpWrite(const char *name, const uint32_t *px, int w, int h)
{
    FILE *f = fopen(name, "wb");
    if (!f) return;
    fprintf(f, "P6 %d %d 255\n", w, h);
    for (int i = 0; i < w * h; i++) { fputc(px[i] >> 16 & 255, f); fputc(px[i] >> 8 & 255, f); fputc(px[i] & 255, f); }
    fclose(f);
}

static void DumpLayerVram(const char *name, int layer)
{
    const int tw = (g_ppu->bgXsc[layer] & 1) ? 64 : 32, th = (g_ppu->bgXsc[layer] & 2) ? 64 : 32;
    const unsigned base = PPU_bgTilemapAdr(g_ppu, layer);
    const int W = tw * 8, H = th * 8;
    uint32_t *px = calloc((size_t)W * H, 4);
    if (!px) return;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            const unsigned cx = x >> 3, cy = y >> 3;
            const unsigned addr = base + ((cx & 32) << 5) + ((cy & 32) << (tw == 64 ? 6 : 5)) + ((cy & 31) << 5) + (cx & 31);
            px[y * W + x] = DumpPixel(layer, g_ppu->vram[addr & 0x7FFF], (unsigned)x, (unsigned)y);
        }
    /* the native window (FFMQ_WS_DUMP_CLEAN=1: the layer alone, for a picture) */
    const int sx = g_ppu->hScroll[layer] % W, sy = g_ppu->vScroll[layer] % H;
    if (!getenv("FFMQ_WS_DUMP_CLEAN")) {
        for (int i = 0; i < 256; i++) { px[(sy % H) * W + (sx + i) % W] = 0xFF0000; px[((sy + 223) % H) * W + (sx + i) % W] = 0xFF0000; }
        for (int i = 0; i < 224; i++) { px[((sy + i) % H) * W + sx % W] = 0xFF0000; px[((sy + i) % H) * W + (sx + 255) % W] = 0xFF0000; }
    }
    DumpWrite(name, px, W, H);
    free(px);
}

static void DumpRoom(void)
{
    const int w = Src(0x1924), h = Src(0x1925);
    if (!w || !h) return;
    const int W = 16 * w, H = 16 * h;
    uint32_t *px = calloc((size_t)W * H, 4);
    if (!px) return;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            uint32_t c = DumpPixel(0, RoomEntry(0, (uint32_t)x, (uint32_t)y), (unsigned)x, (unsigned)y);
            const unsigned i = (unsigned)((y >> 4) * w + (x >> 4));
            if (s_iso_on && !(s_iso[i >> 3] & (1u << (i & 7)))) c = (c >> 1 & 0x7F7F7F) | 0x400040;
            px[y * W + x] = c;
        }
    for (int k = 0; k < 2; k++) {
        const int x0 = s_view_lo[0], y0 = s_view_lo[1];
        for (int i = 0; i < 256; i++) for (int t = 0; t < 2; t++) {
            const int yy = ((y0 + t * 223) % H + H) % H, xx = ((x0 + i) % W + W) % W;
            px[yy * W + xx] = 0xFF0000;
        }
        for (int i = 0; i < 224; i++) for (int t = 0; t < 2; t++) {
            const int yy = ((y0 + i) % H + H) % H, xx = ((x0 + t * 255) % W + W) % W;
            px[yy * W + xx] = 0xFF0000;
        }
    }
    DumpWrite("ws_room.ppm", px, W, H);
    free(px);
}

static void DumpMaybe(void)
{
    static int at = -2;
    if (at == -2) { const char *e = getenv("FFMQ_WS_DUMP"); at = e ? atoi(e) : -1; }
    if (at < 0 || snes_frame_counter < at) return;
    at = -1;
    DumpRoom();
    DumpLayerVram("ws_bg1.ppm", 0);
    DumpLayerVram("ws_bg2.ppm", 1);
    FILE *f = fopen("ws_dump.txt", "w");
    if (!f) return;
    fprintf(f, "frame %d room %02X %dx%d 19b4=%02X 1a4c=%d hero %d,%d view %d,%d edge_on %d iso_on %d fill %u\n",
            snes_frame_counter, Ram(0x0E91), Src(0x1924), Src(0x1925), Src(0x19B4), Ram(0x1A4C), Ram(0x0E89), Ram(0x0E8A),
            s_view_lo[0], s_view_lo[1], s_edge_on, s_iso_on, s_iso_fill);
    fprintf(f, "bgmode %02X bgXsc %02X %02X %02X tm %02X ts %02X cgw %02X cga %02X scroll bg1 %d,%d bg2 %d,%d bg3 %d,%d tileadr %04X\n",
            g_ppu->bgmode, g_ppu->bgXsc[0], g_ppu->bgXsc[1], g_ppu->bgXsc[2], g_ppu->screenEnabled[0], g_ppu->screenEnabled[1],
            g_ppu->cgwsel, g_ppu->cgadsub, g_ppu->hScroll[0], g_ppu->vScroll[0], g_ppu->hScroll[1], g_ppu->vScroll[1],
            g_ppu->hScroll[2], g_ppu->vScroll[2], g_ppu->bgTileAdr);
    fprintf(f, "iso fill %u n_fill %u n_zero %u blank0 %u seen %u\n", s_iso_dbg[0], s_iso_dbg[1], s_iso_dbg[2], s_iso_dbg[3], s_iso_dbg[4]);
    fprintf(f, "1a4a %02X%02X 1a56 %d 1a57 %d 1a52 %02X 1a53 %02X clamp %02X\n", Src(0x1A4B), Src(0x1A4A), Src(0x1A56), Src(0x1A57),
            Src(0x1A52), Src(0x1A53), g_ppu->wsLayerClamp);
    fclose(f);
}

void FfmqWideDrawPpuFrame(void)
{
    SyncFieldObjectHook();
    DumpMaybe();
    if (!g_ppu || !g_ppu->extraLeftRight) {
        s_streak = 0;
        snes_beam_frame_driver_draw_ppu_frame();
        return;
    }
    /* A frame that draws no pixels (run-ahead's hidden frames) says nothing
     * about the picture: keep the proof streak and the margins as they are. */
    if (!PpuPixelsRequested()) {
        snes_beam_frame_driver_draw_ppu_frame();
        return;
    }
    if (s_log < 0) s_log = getenv("FFMQ_WS_LOG") ? atoi(getenv("FFMQ_WS_LOG")) : 0;
    /* The toolkit's margin audit (SNESRECOMP_WS_AUDIT) keys tiles by room
     * pixel, so two rooms share keys; it forgets its history only after two
     * resets between frames. On a room change, break its run, or it
     * judges one room's margins against the next room's picture. Only with
     * the audit on: WsShadowAuditBreak changes nothing it does not log. */
    {
        static int audit = -1;
        static unsigned key = ~0u;
        if (audit < 0) audit = getenv("SNESRECOMP_WS_AUDIT") && atoi(getenv("SNESRECOMP_WS_AUDIT")) > 0;
        const unsigned k = (unsigned)Ram(0x0E91) << 16 | (unsigned)Src(0x1924) << 8 | Src(0x1925);
        if (audit && k != key) WsShadowAuditBreak();
        key = k;
        /* Only the field rows are the game's own picture: below line 176 the
         * status bar hides BG1, and FFMQ leaves those rows blank-filled, so
         * judging them flagged right margins (rooms $06, $60). Set every
         * frame: enabling the audit clears it. */
        if (audit) { WsShadowAuditSetJudgedRows(0, 0, 176); WsShadowAuditSetJudgedRows(1, 0, 176); }
    }
    /* Start every frame pillarboxed with no world history; the observer
     * widens it once the picture is proven. */
    WsShadowReset();
    PpuSetExtraSideSpace(g_ppu, 0, 0, 0);
    PpuSetWidescreenLayerRepeat(g_ppu, 0);   /* the ending's (EndingPolicy) */
    const int budget = g_ppu->extraLeftRight;
    /* The renderer writes only each line's live span; clear the rest. */
    if (g_ppu->renderBuffer)
        for (int y = 0; y < 224; y++) {
            uint32_t *row = (uint32_t *)&g_ppu->renderBuffer[(size_t)y * g_ppu->renderPitch];
            memset(row, 0, sizeof(uint32_t) * (size_t)budget);
            memset(row + budget + 256, 0, sizeof(uint32_t) * (size_t)budget);
        }
    s_zoom_ok = s_zoom_wipe = s_zoom_battle = 0;
    s_ending = 0;
    s_badge.on = 0;
    snes_beam_frame_driver_draw_ppu_frame_observed(Observe, NULL);
    ZoomDrawBands();
    /* The status band (lines 184-223) is the window system's in the field
     * and in battle: its layers are clamped, but colour math on the backdrop
     * (battle flashes, fades) would still light the margins beside it. */
    if (g_ppu->renderBuffer && (g_ppu->extraLeftCur || g_ppu->extraRightCur) && !s_ending)
        for (int y = kHudLine; y < 224; y++) {
            uint32_t *row = (uint32_t *)&g_ppu->renderBuffer[(size_t)y * g_ppu->renderPitch];
            memset(row, 0, sizeof(uint32_t) * (size_t)budget);
            memset(row + budget + 256, 0, sizeof(uint32_t) * (size_t)budget);
        }
    /* Line 7: FFMQ force-blanks lines 0-7 and its IRQ at VTIME 7 turns the
     * display on partway into line 7, so the native picture has a row 7 but
     * the margins (widened from line 8, where the picture is proven) do not.
     * That left a one-pixel step at the top of both margins (#6). Blank the
     * native span of that row too while the margins beside it are blank. */
    if (g_ppu->renderBuffer && (g_ppu->extraLeftCur || g_ppu->extraRightCur) && !s_ending) {
        const int cut = kFirstLine - 1;
        uint32_t *row = (uint32_t *)&g_ppu->renderBuffer[(size_t)cut * g_ppu->renderPitch];
        int blank = 1;
        for (int x = 0; x < budget && blank; x++) blank = !(row[x] & 0xFFFFFF) && !(row[budget + 256 + x] & 0xFFFFFF);
        if (blank) memset(row + budget, 0, sizeof(uint32_t) * 256);
    }
}

/* ---- zoomed-out field (prototype) ----------------------------------------
 *
 * World zoom out shows more of the room around the hero: the frame is
 * 1.25x or 1.5x wider AND taller, and the presenter scales it to the same
 * window, so everything is smaller. Only the proven field is drawn zoomed.
 *
 * Columns come for free: the PPU budget follows the wider frame and the room
 * resolver fills the margins as it already does. Rows above and below the
 * native picture are drawn from a copy of the PPU taken at line 8 (the
 * picture's own registers), with BG1/BG2 scrolled up or down and every tile
 * taken from the room resolver (the VRAM ring holds only the native view):
 * PpuDrawDetachedLine with the WS shadow on. Sprites in those rows are the
 * game's own, moved with the scroll; objects the game parked because they
 * were off screen do not appear there yet (prototype).
 *
 * Frames that are not a proven field (menus, battles, wipes, room changes)
 * ask for the normal frame size; the frame size follows a frame later, and
 * a zoomed-size frame without bands is the native picture scaled up. */
static Ppu s_zcopy;
static uint16_t s_zcopy_v[2], s_zcopy_oam[128];
static uint8_t s_zcopy_high[sizeof(((Ppu *)0)->highOam)];
static int s_zoom_live, s_zoom_miss;
static uint8_t s_band_top[kPpuMaxFrameWidth * 4 * 240];
static uint8_t s_band_bot[kPpuMaxFrameWidth * 4 * 240];
static int s_band_t, s_band_rows, s_band_valid;

int FfmqWideZoom(void) { return s_zoom; }
void FfmqWideSetZoom(int percent)
{
    s_zoom = percent == 125 || percent == 150 ? percent : 100;
    if (s_zoom == 100) s_zoom_live = 0;
}

int FfmqWideZoomWanted(void)
{
    return g_config.widescreen && s_zoom > 100 && s_zoom_live;
}

static void ZoomNoteField(int ok)
{
    s_zoom_ok = ok;
    if (ok && s_zoom > 100) memcpy(&s_zcopy, g_ppu, sizeof s_zcopy);
}

/* World-map markers (towers, caves, towns: 16x16 sprites from the $07:EB44
 * table, see FfmqWideMapMarkersEnd) in the zoomed-out bands. The game draws
 * only its row window, one past the native view, so a tower whose top rows
 * lie in a band was cut off until the hero walked closer (2026-12-08
 * playtest, mark 1). The band's rows get their markers here, into marker
 * slots the game left parked, the way the margin hook writes them. */
static void ZoomBandMarkers(Ppu *c, int d, int r0, int r1)
{
    const uint32_t dp = 0x1CAE;
    const int x0 = (int8_t)Ram(dp + 0x0A), y0 = (int8_t)Ram(dp + 0x0B);
    const int ox = (int16_t)(Ram(dp + 2) | Ram(dp + 3) << 8);
    const int oy = (int16_t)(Ram(dp + 4) | Ram(dp + 5) << 8);
    const int mr0 = Ram(dp + 8), mr1 = Ram(dp + 9);
    const int L = c->extraLeftCur, R = c->extraRightCur;
    unsigned sl = 0x40;
    for (const uint8_t *t = RomPtr(0x07EB44); !(t[0] & 0x80); t += 5) {
        const int row = t[0], col = t[1], flag = t[2];
        if (row >= mr0 && row < mr1) continue;               /* the game's own */
        if (flag && !(Ram(0x0EA8 + (flag >> 3)) & (0x80 >> (flag & 7)))) continue;
        const int x = (col - x0) * 16 + ox, y = (row - y0) * 16 + oy, ny = y - d;
        if (x + 16 <= -L || x >= 256 + R) continue;
        if (ny + 16 <= r0 || ny > r1 + 1 || ny < -16 || ny >= 240) continue;
        while (sl < 0x80 && s_zcopy_oam[sl] != 0x0101) sl++;
        if (sl >= 0x80) break;
        c->oam[2 * sl] = (uint16_t)((x & 0xFF) | (ny & 0xFF) << 8);
        c->oam[2 * sl + 1] = (uint16_t)(t[3] | t[4] << 8);
        const unsigned sh = (sl & 3) * 2;
        c->highOam[sl >> 2] = (uint8_t)((c->highOam[sl >> 2] & ~(3u << sh)) | (2u | ((unsigned)(x >> 8) & 1)) << sh);
        PpuWsSetOamFullX(c, sl, (int16_t)x);
        c->wsOamLeftHint[sl >> 3] |= (uint8_t)(1u << (sl & 7));
        c->wsOamRightHint[sl >> 3] |= (uint8_t)(1u << (sl & 7));
        sl++;
    }
}

/* A BG2 picture that is not a repeating pattern (sky over a forest, mountains
 * over a plain) ends at its map's top and bottom: past them the band read the
 * map's other end, the forest above the sky (2026-12-08 playtest 3, mark 5).
 * A pattern repeats its own rows top to bottom (Pazuzu's clouds, floors), so
 * this keeps to maps whose top and bottom tile rows share few tiles. The rows
 * the band would read past an end get that end's row instead. */
static void ZoomClampBackdrop(Ppu *c, int d, int r0, int r1)
{
    const unsigned base = PPU_bgTilemapAdr(c, 1);
    const int tall = (c->bgXsc[1] & 3) == 3, rows = tall ? 64 : 32;
#define BG2_AT(cx, cy) (base + (((cx) & 32) << 5) + (((cy) & 32) << 6) + (((cy) & 31) << 5) + ((cx) & 31))
    if (Src(0x1A4C) == 3 || Src(0x1A4C) == 4) return;
    unsigned shared = 0;
    for (int cx = 0; cx < 64; cx++) {
        const uint16_t t = c->vram[BG2_AT(cx, 0) & 0x7FFF] & 0x3FF;
        int hit = 0;
        for (int k = 0; k < 64 && !hit; k++) hit = (c->vram[BG2_AT(k, rows - 1) & 0x7FFF] & 0x3FF) == t;
        shared += hit;
    }
    if (shared * 4 >= 64) return;
    const int H = rows * 8, vm = (int)(s_zcopy_v[1] & 0x3FF) % H;
    const int top = vm + d + r0, bot = vm + d + r1 + 8;   /* BG2 pixel rows read */
    for (int y = top & ~7; y < bot; y += 8) {
        int src;
        if (y < 0) src = 0;
        else if (y >= H) src = rows - 1;
        else continue;
        const int cy = ((y % H) + H) % H / 8;
        for (int cx = 0; cx < 64; cx++)
            c->vram[BG2_AT(cx, cy) & 0x7FFF] = c->vram[BG2_AT(cx, src) & 0x7FFF];
    }
#undef BG2_AT
}

/* One band: native rows [r0, r1) of the copy, BG1/BG2 scrolled by d, so
 * row r shows the room row r + d of the picture. */
static void ZoomBand(uint8_t *dst, int d, int r0, int r1)
{
    Ppu *c = &s_zcopy;
    c->renderBuffer = dst;
    for (int l = 0; l < 1 + s_last_second; l++) {
        const unsigned v = (s_zcopy_v[l] + d) & 0x3FF;
        c->vScroll[l] = (uint16_t)v;
        /* The ring holds only the native view: write the room's own entries
         * for these rows into the copy's map (the margins stay the WS
         * shadow's). Camera and scroll agree mod 16 (Camera), so a ring cell
         * and its room cell share the tile grid. */
        const unsigned base = PPU_bgTilemapAdr(c, l), h = c->hScroll[l];
        const int tall = (c->bgXsc[l] & 3) == 3;
        const int cx0 = l ? s_last_cam1_x : s_last_cam_x, cy0 = l ? s_last_cam1_y : s_last_cam_y;
        for (int r = (r0 - 8) & ~7; r < r1 + 8; r += 8)
            for (int x = -8; x < 264; x += 8) {
                const unsigned cx = ((unsigned)(x + (int)h) >> 3) & 63;
                const unsigned cy = ((unsigned)(r + (int)v) >> 3) & (tall ? 63 : 31);
                const unsigned addr = base + ((cx & 32) << 5) + ((cy & 32) << 6) + ((cy & 31) << 5) + (cx & 31);
                /* Folded at the room edge like the margins: rows above an
                 * interior near the top of its map otherwise wrap to the
                 * bottom row, another interior's furniture. */
                uint32_t px = (uint32_t)(cx0 + s_bias.bias_x + x), py = (uint32_t)(cy0 + s_bias.bias_y + r + d);
                FoldPixel(l, &px, &py);
                s_fill_voids = 1;
                c->vram[addr & 0x7FFF] = RoomEntry(l, px, py);
                s_fill_voids = 0;
                s_force_id = -1;
            }
    }
    /* BG2 when it is not the room's second map layer (a backdrop pattern, or
     * a parallax picture: mountains and sky, a cave's stalactites, the
     * giant tree's trunk) is scenery on the same screen, so row r of the
     * band shows its row r + d as well. The game's own scroll already holds
     * the parallax; only the screen row moves. Left unshifted, the rows
     * below the picture repeated the top of the backdrop (a sky strip under
     * the mountains) and the rows above repeated its top again (2026-12-08
     * playtest 2, marks 8-31). */
    if (!s_last_second) {
        c->vScroll[1] = (uint16_t)((s_zcopy_v[1] + d) & 0x3FF);
        ZoomClampBackdrop(c, d, r0, r1);
    }
    /* Sprites move with the room; whatever would wrap or leave is parked
     * (Y $E0 never reaches the band's rows). */
    for (unsigned sl = 0; sl < 128; sl++) {
        const uint16_t xy = s_zcopy_oam[sl];
        int y = xy >> 8;
        if (xy == 0xE080) { c->oam[2 * sl] = xy; continue; }
        if (y >= 0xF0) y -= 256;
        const int ny = y - d;
        /* The status bar's own sprites (its weapon icons) are not the room's:
         * below line 184 only the field objects' slots ($20-$2F, $38-$7F)
         * are kept. */
        const int object = sl >= 0x20 && !(sl >= 0x30 && sl < 0x38);
        const int keep = (y < 184 || object) && ny >= -32 && ny < 240;
        c->oam[2 * sl] = (uint16_t)((xy & 0xFF) | (keep ? (ny & 0xFF) : 0xE0) << 8);
    }
    memcpy(c->highOam, s_zcopy_high, sizeof s_zcopy_high);
    /* Field objects the game parked because they were above or below its
     * view ($01:A08A culls Y outside [-8, 232)): placed here the way it
     * places visible ones, from their positions in WRAM (as the margin hook
     * does for the sides). Their tile and attribute words are the game's. */
    if (!s_frozen && Ram(0x0E91) >= 2)
        for (int n = 0; n < 22; n++) {
            const uint32_t o = 0x1A62 + n * 0x1A;
            const uint8_t state = Ram(o + 0x10);
            if (state == 0xFF || state == 0x04) continue;
            if ((Ram(o + 0x1E) ^ Ram(0x19B4)) & 0x08) continue;
            int x = ((Ram(o + 0x23) | Ram(o + 0x24) << 8) + (int8_t)Ram(o + 0x19)) & 0x3FF;
            int y = ((Ram(o + 0x25) | Ram(o + 0x26) << 8) + (int8_t)Ram(o + 0x1A)) & 0x3FF;
            if (x >= 0x200) x -= 0x400;
            if (y >= 0x200) y -= 0x400;
            if (IsoHidden(x, y)) continue;
            if (s_log > 2) fprintf(stderr, "[ffmq_ws] f=%d band obj n=%d x=%d y=%d d=%d\n", snes_frame_counter, n, x, y, d);
            const unsigned s0 = (n < 4 ? 0x80 + 16 * n : 0xE0 + 16 * (n - 4)) / 4;
            for (int k = 0; k < 4; k++) {
                const unsigned sl = s0 + k;
                if (s_zcopy_oam[sl] != 0xE080) continue;          /* the game drew it */
                const int tx = x + (k & 1) * 8, ty = y + (k >> 1) * 8, ny = ty - d;
                if (ny < -8 || ny >= 240) continue;
                if (tx < -8 - (int)c->extraLeftCur || tx >= 256 + (int)c->extraRightCur) continue;
                c->oam[2 * sl] = (uint16_t)((tx & 0xFF) | (ny & 0xFF) << 8);
                const unsigned sh = (sl & 3) * 2;
                c->highOam[sl >> 2] = (uint8_t)((c->highOam[sl >> 2] & ~(1u << sh)) | ((unsigned)(tx >> 8) & 1) << sh);
                PpuWsSetOamFullX(c, sl, (int16_t)tx);
                c->wsOamLeftHint[sl >> 3] |= (uint8_t)(1u << (sl & 7));
                c->wsOamRightHint[sl >> 3] |= (uint8_t)(1u << (sl & 7));
            }
        }
    if (!s_frozen && Ram(0x0E91) == 0) ZoomBandMarkers(c, d, r0, r1);
    for (int r = r0; r < r1; r++) PpuDrawDetachedLine(c, r + 1);
}


static void ZoomDrawBands(void)
{
    s_band_valid = 0;
    if (s_zoom <= 100 || !g_config.widescreen) { s_zoom_live = 0; return; }
    /* The frame size asked for next follows the field, with two frames of
     * grace so a lone unproven frame does not change the zoom. */
    /* A battle drops the zoom at once (its picture is never zoomed); a dark
     * frame (fades between rooms, the black after the wipe) holds whatever
     * size is showing, so the size changes while nothing is visible rather
     * than showing the 4:3 picture blown up for a moment. */
    const int dark = (g_ppu->inidisp & 0x80) || !(g_ppu->inidisp & 0x0F);
    if (s_zoom_ok) { s_zoom_live = 1; s_zoom_miss = 0; }
    else if (s_zoom_battle) s_zoom_live = 0;
    else if (dark) { }
    else if (++s_zoom_miss >= 2) s_zoom_live = 0;
    if (!s_zoom_ok || !s_zoom_frame) return;
    const int H = (224 * s_zoom / 100) & ~1;
    const int T = (H - 224) / 2;
    Ppu *c = &s_zcopy;
    c->extraObjects = NULL; c->extraObjectCount = 0;
    c->hiresBuffer = NULL; c->hdFrame = NULL; c->hdCapture = NULL;
    for (int i = 0; i < kPpuOverlaySource_Count; i++) c->overlayRenderBuffer[i] = NULL;
    c->wsOamMotionGraceOn = 0;
    /* BG3 is the window system's: never repeated into the bands. */
    c->screenEnabled[0] &= ~4; c->screenEnabled[1] &= ~4;
    s_zcopy_v[0] = c->vScroll[0]; s_zcopy_v[1] = c->vScroll[1];
    for (unsigned sl = 0; sl < 128; sl++) s_zcopy_oam[sl] = c->oam[2 * sl];
    memcpy(s_zcopy_high, c->highOam, sizeof s_zcopy_high);
    /* Draw from a private map: the picture's, or live VRAM if none. */
    if (c->renderVram) { memcpy(c->vram, c->renderVram, sizeof c->vram); c->renderVram = NULL; }
    PpuSetDetachedWsShadow(true);     /* margins: the room resolver */
    const int top = T + 8;                 /* room rows -T .. 7: drawn at 8 .. T+15 */
    const int bot = H - T - 183;           /* room rows 183 .. H-T-1: drawn at 8 .. */
    /* In the battle wipe a band shows the room only while the box still
     * spans the native picture's edge line; then it is outside the box. */
    int top_on = 1, bot_on = 1;
    if (s_zoom_wipe) {
        top_on = s_wipe_open || (s_win_l[8] <= 8 && s_win_r[8] >= 247);
        bot_on = s_wipe_open || (s_win_l[182] <= 8 && s_win_r[182] >= 247);
        c->screenWindowed[0] = c->screenWindowed[1] = 0;
        c->cgwsel &= 0x3F;
    }
    const size_t bp = g_ppu->renderPitch;
    if (top_on) ZoomBand(s_band_top, -top, 8, 8 + top);
    else for (int r = 8; r < 8 + top; r++) memset(s_band_top + (size_t)r * bp, 0, bp);
    if (bot_on) ZoomBand(s_band_bot, 175, 8, 8 + bot);
    else for (int r = 8; r < 8 + bot; r++) memset(s_band_bot + (size_t)r * bp, 0, bp);
    PpuSetDetachedWsShadow(false);
    s_band_t = T; s_band_rows = bot;
    s_band_valid = 1;
}

/* The floor badge, zoomed: BadgePlace left a hole where it was; draw its
 * tiles (BG3, 2bpp) at the same distance from the zoomed field's bottom right
 * as it sits from the native one's. */
static void ZoomDrawBadge(uint8_t *dst, size_t pitch, int frame_w, int frame_h)
{
    if (!s_badge.on || !s_badge_zoomed || s_zoom_wipe) return;
    const Ppu *c = &s_zcopy;
    const unsigned chr = ((c->bgTileAdr >> 8) & 0xF) << 12;
    const int ox = frame_w - 256 + s_badge.x0, oy = s_badge.y0 + (frame_h - 224);
    const int cw = (s_badge.x1 - s_badge.x0) / 8;
    for (int cy = 0; cy < 3; cy++)
        for (int cx = 0; cx < cw; cx++) {
            const unsigned e = s_badge_cells[cy][cx];
            const unsigned t = e & 0x3FF, pal = (e >> 10) & 7;
            for (int py = 0; py < 8; py++) {
                const int fy = oy + cy * 8 + py;
                if (fy < 0 || fy >= frame_h) continue;
                const int ry = e & 0x8000 ? 7 - py : py;
                const uint16_t wd = c->vram[(chr + t * 8 + ry) & 0x7FFF];
                uint32_t *d = (uint32_t *)(dst + (size_t)fy * pitch);
                for (int px = 0; px < 8; px++) {
                    const int bit = e & 0x4000 ? px : 7 - px;
                    const unsigned ci = ((wd >> bit) & 1) | ((wd >> (bit + 8)) & 1) << 1;
                    if (!ci) continue;
                    const int fx = ox + cx * 8 + px;
                    if (fx < 0 || fx >= frame_w) continue;
                    const uint16_t col = c->cgram[pal * 4 + ci];
                    d[fx] = (uint32_t)c->brightnessMult[col & 0x1F] << 16 |
                            (uint32_t)c->brightnessMult[(col >> 5) & 0x1F] << 8 |
                            c->brightnessMult[(col >> 10) & 0x1F];
                }
            }
        }
}

/* The wipe box (window 1, clip to black outside) applied to the finished
 * zoomed frame. Native row L's window is s_win_l/r[L + 1]. Field rows: the
 * box's native rows [t, b] stretch about their centre so that the native
 * field (rows 8-182) would fill the frame's field (rows -T .. frame_h-42),
 * each frame row taking the window of the native row it maps back to; the
 * status rows keep their own lines. Columns scale about the box's centre
 * across the widened line, as PpuSetWidescreenWindowScale does. */
static void WipeMask(uint8_t *dst, size_t pitch, int frame_w, int frame_h, int T)
{
    const int EL = g_ppu->extraLeftCur, ER = frame_w - 256 - EL;
    int t = -1, b = -1;
    for (int L = 8; L < 183; L++)
        if (s_win_l[L + 1] <= s_win_r[L + 1]) { if (t < 0) t = L; b = L; }
    const double lo = 8, hi = 183, lo2 = -T, hi2 = frame_h - 41 - T;
    const double c = t < 0 ? 0 : (t + b + 1) / 2.0;
    for (int y = 0; y < frame_h; y++) {
        uint32_t *d = (uint32_t *)(dst + (size_t)y * pitch);
        int src;
        if (y >= frame_h - 41) src = 224 - (frame_h - y);
        else if (t < 0) src = -1;
        else {
            const double L = y - T + 0.5;
            double n = L < c ? c - (c - L) * (c - lo) / (c - lo2) : c + (L - c) * (hi - c) / (hi2 - c);
            src = (int)n;
            if (n < t || src > b) src = -1;
        }
        if (src < 0 || s_win_l[src + 1] > s_win_r[src + 1]) { memset(d, 0, (size_t)frame_w * 4); continue; }
        const int l = s_win_l[src + 1], r = s_win_r[src + 1], c2 = l + r + 1;
        int nl = l, nr1 = r + 1;
        if (c2 > 0) nl = -EL + l * (c2 + 2 * EL) / c2;
        if (c2 < 512) nr1 = (c2 + (2 * (r + 1) - c2) * (2 * (256 + ER) - c2) / (512 - c2)) / 2;
        const int x0 = nl + EL, x1 = nr1 + EL;   /* frame columns [x0, x1) */
        for (int x = 0; x < frame_w; x++) if (x < x0 || x >= x1) d[x] = 0;
    }
}

int FfmqWideDrawFrame(uint8_t *dst, size_t pitch, const uint8_t *field,
                      int frame_w, int frame_h, double alpha)
{
    (void)alpha;
    if (frame_h <= 224 || !g_ppu) return 0;
    const size_t src_pitch = g_ppu->renderPitch;
    const size_t row = (size_t)frame_w * 4;
    if (!s_band_valid) {
        /* Not a field this frame: the native picture, scaled up to fill. */
        const int sw = frame_w * 100 / s_zoom, x0 = (frame_w - sw) / 2;
        for (int y = 0; y < frame_h; y++) {
            const uint32_t *s = (const uint32_t *)(field + (size_t)(y * 224 / frame_h) * src_pitch);
            uint32_t *d = (uint32_t *)(dst + (size_t)y * pitch);
            for (int x = 0; x < frame_w; x++) d[x] = s[x0 + x * sw / frame_w];
        }
        return 1;
    }
    const int T = s_band_t;
    /* The field: native rows 8-182 (183 is the window system's first, a
     * blank line), the bands above and below. */
    for (int y = 0; y < frame_h; y++) {
        const int L = y - T;               /* the picture's own row */
        uint8_t *d = dst + (size_t)y * pitch;
        if (L >= 8 && L < 183)
            memcpy(d, field + (size_t)L * src_pitch, row);
        else if (L < 8)
            memcpy(d, s_band_top + (size_t)(L + T + 8) * src_pitch, row);
        else
            memcpy(d, s_band_bot + (size_t)(L - 175) * src_pitch, row);
    }
    ZoomDrawBadge(dst, pitch, frame_w, frame_h);
    if (s_wipe_open) {
        /* status rows first, so the mask covers them too */
        for (int L = 183; L < 224; L++)
            memcpy(dst + (size_t)(frame_h - (224 - L)) * pitch, field + (size_t)L * src_pitch, row);
        /* The wipe's mosaic: the bands come from the copy without it, so
         * their rows take blocks on the native picture's grid (columns from
         * native x 0, rows from native row 0). */
        const int m = (s_zcopy.mosaic >> 4) + 1;   /* this frame's, not the next one's */
        if (m > 1 && (s_zcopy.mosaic & 0x03)) {
            const int EL = g_ppu->extraLeftCur;
            for (int y = 0; y < frame_h - 41; y++) {
                const int L = y - T;
                if (L >= 8 && L < 183) continue;
                const int Lb = L >= 0 ? L - L % m : L - ((L % m) + m) % m;
                const int yb = Lb + T < 0 ? 0 : Lb + T;
                const uint32_t *srow = (const uint32_t *)(dst + (size_t)yb * pitch);
                uint32_t *d = (uint32_t *)(dst + (size_t)y * pitch);
                for (int x = 0; x < frame_w; x++) {
                    const int nx = x - EL, nb = nx >= 0 ? nx - nx % m : nx - ((nx % m) + m) % m;
                    const int xb = nb + EL < 0 ? 0 : nb + EL;
                    d[x] = srow[xb];
                }
            }
        }
        WipeMask(dst, pitch, frame_w, frame_h, T);
        return 1;
    }
    /* The window system (status bar, lines 184-223) stays at the bottom of
     * the frame on a black strip across the whole width, as in the native
     * picture: the field ends above it. */
    for (int L = 183; L < 224; L++) {
        const int y = frame_h - (224 - L);
        memcpy(dst + (size_t)y * pitch, field + (size_t)L * src_pitch, row);
    }
    return 1;
}

/* ---- field objects in the margins ---------------------------------------
 *
 * $01:A08A draws the 22 field objects (DP $1A62, $1A bytes each; the world
 * map, $0E91 = 0/1, has its own writer) through $01:A0D6. Each object is
 * four 8x8 tiles: TL, TR, BL, BR at its OAM slot + 0/4/8/C ($01:A639: slot n
 * is OAM $0C00 + $80/$90/$A0/$B0, then $E0.. $1F0, high-table byte
 * $0E00 + offset/16). Screen position is
 * ($23,X + $19,X, $25,X + $1A,X) in a 1024 px space; a tile shows when its X
 * is in [-8, 256) and the object's Y is in [-8, 232), otherwise it is parked
 * at X $80 / Y $E0 with its high-table X bit set.
 *
 * The game rebuilds that buffer before its NMI copies it, so the margin tiles
 * are written by a mod_hook at $01:A0D5 (1.0: $A0D4), the PLD right after the object loop
 * (recomp/bank01.cfg, pinned with expect_bytes): the tiles that culled
 * parked but lie in the current margins are written the way the routine
 * writes visible ones. Only tiles still holding the parked pattern are
 * touched, and the hook is armed only while widescreen is on: 4:3 is
 * unchanged. The objects' behaviour (activation, collision, scripts) is
 * untouched; this is the sprite emission only. */
static void SyncFieldObjectHook(void)
{
    static int armed = -1;
    const int want = g_config.widescreen != 0;
    if (want == armed) return;
    static const uint32_t kHooks[3] = {0x01A0D5, 0x01E6AA, 0x01E649};   /* Rev 1 (1.0: A0D4, E6A9, E648) */
    for (int i = 0; i < 3; i++)
        if (!snes_mod_hook_arm(kHooks[i], want != 0))
            fprintf(stderr, "[ffmq_ws] no mod_hook at $%06X; its sprites stay 4:3\n",
                    (unsigned)kHooks[i]);
    armed = want;
}

uint32 FfmqWideFieldObjects(CpuState *cpu, uint32 pc24)
{
    (void)cpu; (void)pc24;
    const int reach_l = s_obj_left, reach_r = s_obj_right;
    if (!g_ram || (!reach_l && !reach_r) || Ram(0x0E91) < 2) return 0;
    for (int n = 0; n < 22; n++) {
        const uint32_t o = 0x1A62 + n * 0x1A;
        const uint8_t state = Ram(o + 0x10);
        if (state == 0xFF || state == 0x04) continue;
        if ((Ram(o + 0x1E) ^ Ram(0x19B4)) & 0x08) continue;
        const uint16_t sx = (uint16_t)((Ram(o + 0x23) | Ram(o + 0x24) << 8) + (int8_t)Ram(o + 0x19));
        const uint16_t sy = (uint16_t)((Ram(o + 0x25) | Ram(o + 0x26) << 8) + (int8_t)Ram(o + 0x1A));
        if (sy >= 0xE8 && sy < 0x3F8) continue;           /* off screen vertically */
        int x = sx & 0x3FF;
        if (x >= 0x200) x -= 0x400;
        if (IsoHidden(x, sy >= 0x3F8 ? (int)sy - 0x400 : (int)sy)) continue;
        if (s_log > 2) fprintf(stderr, "[ffmq_ws] f=%d margin obj n=%d x=%d y=%d\n", snes_frame_counter, n, x, (int)sy);
        /* $01:A639: OAM offsets $80-$B0, then $E0-$1F0 ($C0/$D0 belong to
         * others); the high-table byte follows from the offset. */
        const unsigned slot = n < 4 ? 0x80 + 16 * n : 0xE0 + 16 * (n - 4);
        const uint32_t oam = 0x0C00 + slot, high = 0x0E00 + slot / 16;
        uint8_t bits = Ram(high);
        for (int k = 0; k < 4; k++) {
            const int tx = x + (k & 1) * 8;
            if (tx >= -8 && tx < 256) continue;               /* the game drew it */
            if (tx < -8 - reach_l || tx >= 256 + reach_r) continue;
            /* Natively the status window hides what reaches line 184; the
             * margins have no window, so a tile that would reach it stays
             * parked. */
            const int ty = (sy >= 0x3F8 ? (int)sy - 0x400 : (int)sy) + (k >> 1) * 8;
            if (ty + 8 > kHudLine - 1) continue;
            const uint32_t e = oam + 4 * k;
            if (Ram(e) != 0x80 || Ram(e + 1) != 0xE0) continue; /* not parked */
            g_ram[e] = (uint8_t)tx;
            g_ram[e + 1] = (uint8_t)(sy + (k >> 1) * 8);
            bits = (uint8_t)((bits & ~(3u << 2 * k)) | (((unsigned)tx >> 8 & 1) << 2 * k));
        }
        g_ram[high] = bits;
    }
    return 0;
}

/* ---- world-map markers in the margins -------------------------------------
 *
 * On the world map ($0E91 = 0) $01:E633 draws the location markers, one
 * 16x16 sprite each, into OAM from $0D00 (sprites $40-$7F; $01:E740 first
 * parks all 64 at X/Y/tile/attr $01 with every high bit set). DP is $1CAE:
 * $00/$01 cached hero tile, $02/$04 the pixel offsets of the view's first
 * column/row, $06-$09 the column/row window [$06,$07) x [$08,$09) (19 x 13
 * map tiles: one past the native view on each side), $0A/$0B the window's
 * first column/row before clamping. The table at $07:EB44 is 5 bytes per
 * marker: row, column, flag (0 = always; else $0EA8 bit, $00:9776), tile,
 * attribute; a row byte with bit 7 ends it. Sprite X is
 * ((col - $0A) & $1F) * 16 + $02, nine bits; Y is
 * ((row - $0B) & $0F) * 16 + $04.
 *
 * The routine rebuilds only when the hero's tile changes or $12 asks for it,
 * and the game relies on the buffer staying as it was in between. Two hooks:
 * $E6A9 (right after the park call, rebuild path only) notes a rebuild;
 * $E648 (the exit both paths share) appends the markers that fall in the
 * current margins after the game's own, in the same format, and records
 * every marker's full X for the policy (nine bits cannot tell the margins
 * apart once they total more than 248 px). When nothing was rebuilt but the
 * margins changed (the map widening as it fades in), the appended markers are
 * parked and written again. */
enum { kMapSlots = 64, kMapGens = 4 };
static int16_t s_wm_x[kMapGens][kMapSlots];
static uint8_t s_wm_n[kMapGens];
static unsigned s_wm_gen;
static int s_wm_rebuilt, s_wm_valid, s_wm_native, s_wm_extra, s_wm_l = -1, s_wm_r = -1;

/* The full X of marker sprite `slot` ($40 + slot) whose OAM X is `raw`, from
 * the newest list that matches (the picture can be a build or two behind,
 * more with run-ahead); INT16_MIN if none does. */
static int MapMarkerFullX(unsigned slot, int raw)
{
    for (unsigned k = 0; k < kMapGens; k++) {
        const unsigned g = (s_wm_gen + kMapGens - k) % kMapGens;
        if (slot < s_wm_n[g] && (s_wm_x[g][slot] & 0x1FF) == raw) return s_wm_x[g][slot];
    }
    return INT16_MIN;
}

uint32 FfmqWideMapMarkersBegin(CpuState *cpu, uint32 pc24)
{
    (void)cpu; (void)pc24;
    s_wm_rebuilt = 1;
    return 0;
}

uint32 FfmqWideMapMarkersEnd(CpuState *cpu, uint32 pc24)
{
    (void)pc24;
    if (!g_ram || Ram(0x0E91) != 0) return 0;
    const int L = s_obj_left, R = s_obj_right;
    if (s_wm_rebuilt) {
        s_wm_rebuilt = 0;
        s_wm_native = cpu->Y >> 2;
        s_wm_extra = 0;
        s_wm_valid = s_wm_native <= kMapSlots;
    } else if (!s_wm_valid || (L == s_wm_l && R == s_wm_r)) {
        return 0;
    }
    s_wm_l = L; s_wm_r = R;
    /* Park what was appended before (a rebuild has parked everything). */
    for (int i = s_wm_native; i < s_wm_native + s_wm_extra; i++) {
        g_ram[0x0D00 + 4 * i] = g_ram[0x0D01 + 4 * i] = 1;
        g_ram[0x0D02 + 4 * i] = g_ram[0x0D03 + 4 * i] = 1;
        g_ram[0x0E10 + i / 4] |= (uint8_t)(3u << 2 * (i % 4));
    }
    s_wm_extra = 0;
    const uint32_t dp = 0x1CAE;
    const int x0 = (int8_t)Ram(dp + 0x0A), y0 = (int8_t)Ram(dp + 0x0B);
    const int ox = (int16_t)(Ram(dp + 2) | Ram(dp + 3) << 8);
    const int oy = (int16_t)(Ram(dp + 4) | Ram(dp + 5) << 8);
    const int c0 = Ram(dp + 6), c1 = Ram(dp + 7), r0 = Ram(dp + 8), r1 = Ram(dp + 9);
    /* Columns (relative to $0A) whose sprite reaches the margins:
     * X + 16 > -L and X < 256 + R. The game's own window is 0..18. */
    int lo = 0, hi = 18;
    while ((lo - 1) * 16 + ox + 16 > -L) lo--;
    while ((hi + 1) * 16 + ox < 256 + R) hi++;
    const int wc0 = x0 + lo, wc1 = x0 + hi + 1;
    const unsigned g = (s_wm_gen + 1) % kMapGens;
    int n = 0, extra = 0;
    const uint8_t *t = RomPtr(0x07EB44);
    for (;; t += 5) {
        const uint8_t row = t[0], col = t[1], flag = t[2];
        if (row & 0x80) break;
        if (row < r0 || row >= r1) continue;
        const int native = col >= c0 && col < c1;
        if (!native && (col < wc0 || col >= wc1)) continue;
        if (flag && !(Ram(0x0EA8 + (flag >> 3)) & (0x80 >> (flag & 7)))) continue;
        const int x = ((int)col - x0) * 16 + ox;
        if (native) {
            if (n < kMapSlots) s_wm_x[g][n] = (int16_t)x;
            n++;
            continue;
        }
        const int i = s_wm_native + extra;
        if (i >= kMapSlots) continue;               /* the game's 64 sprites */
        s_wm_x[g][i] = (int16_t)x;
        g_ram[0x0D00 + 4 * i] = (uint8_t)x;
        g_ram[0x0D01 + 4 * i] = (uint8_t)(((row - y0) & 0x0F) * 16 + oy);
        g_ram[0x0D02 + 4 * i] = t[3];
        g_ram[0x0D03 + 4 * i] = t[4];
        const unsigned bit = 1u << 2 * (i % 4);
        g_ram[0x0E10 + i / 4] = (uint8_t)((g_ram[0x0E10 + i / 4] & ~bit) | (x & 0x100 ? bit : 0));
        extra++;
    }
    s_wm_gen = g;
    if (n != s_wm_native) {
        /* Our reading of the routine disagrees with what it drew: undo, and
         * leave the markers to the hardware decode. */
        static int said;
        if (!said++)
            fprintf(stderr, "[ffmq_ws] world map: %d markers drawn, %d expected; margins off\n",
                    s_wm_native, n);
        for (int i = s_wm_native; i < s_wm_native + extra; i++) {
            g_ram[0x0D00 + 4 * i] = g_ram[0x0D01 + 4 * i] = 1;
            g_ram[0x0D02 + 4 * i] = g_ram[0x0D03 + 4 * i] = 1;
            g_ram[0x0E10 + i / 4] |= (uint8_t)(3u << 2 * (i % 4));
        }
        s_wm_valid = 0;
        s_wm_n[g] = 0;
        return 0;
    }
    s_wm_extra = extra;
    s_wm_n[g] = (uint8_t)(s_wm_native + extra);
    return 0;
}
