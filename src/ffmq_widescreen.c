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

/* ---- settings ------------------------------------------------------------ */

static const char *const kAspectNames[4] = {"fit", "16:9", "21:9", "32:9"};

static int ParseAspect(const char *s)
{
    for (int i = 0; i < 4; i++)
        if (!_stricmp(s, kAspectNames[i])) return i;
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
            fclose(f);
        }
    }
    /* Test overrides; never saved. */
    const char *e = getenv("FFMQ_WS");
    if (e && *e) g_config.widescreen = e[0] != '0';
    e = getenv("FFMQ_WS_ASPECT");
    if (e && ParseAspect(e) >= 0) s_aspect = ParseAspect(e);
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

static int ModSave(void *context)
{
    (void)context;
    snesrecomp_desktop_set_widescreen(g_config.widescreen);
    char path[1100];
    if (!snesrecomp_exe_dir_path("widescreen.txt", path, sizeof path)) return 0;
    FILE *f = fopen(path, "w");
    if (!f) return 0;
    fprintf(f, "%s\n", kAspectNames[s_aspect]);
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
}

/* ---- the room resolver ----------------------------------------------------- */

static inline uint8_t Ram(uint32_t a) { return g_ram[a]; }

/* What the resolver reads: live WRAM, or (s_frozen) the copy taken on the
 * last proven frame. Leaving a room the game loads the next room's data while
 * the old picture is still being wiped out; the copy still matches it. */
static int s_frozen, s_snap_valid;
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
static uint16_t RoomEntry(int layer, uint32_t px, uint32_t py)
{
    const unsigned w = Src(0x1924), h = Src(0x1925);
    unsigned mx = px >> 4, my = py >> 4;
    if (layer) { mx += Src(0x1A56); my += Src(0x1A57); }
    mx %= w; my %= h;
    const unsigned base = layer ? (Src(0x1A4A) | Src(0x1A4B) << 8) : 0;
    const unsigned flag = layer ? 0 : (Src(0x19B4) << 4) & 0x80;
    unsigned b = Src(0x18000 + ((my * w + mx + base) & 0x7FFF));
    if ((b ^ flag) & 0x80) b = 0x80;
    const unsigned id = b & 0x7F;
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
typedef struct { int bias_x, bias_y; } Bias;
static Bias s_bias;

static WsShadowSource Provide(void *context, uint32_t tx, uint32_t ty, uint16_t *entry)
{
    const int layer = (int)(intptr_t)context;
    *entry = RoomEntry(layer, tx * 8, ty * 8);
    return kWsShadowExact;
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

/* Sampled native cells of the picture against the resolver. A frame passes
 * with at most one miss (a column upload can be in flight at the edge). */
typedef struct { int misses, distinct; } Proof;

static Proof Prove(int layer, int cam_x, int cam_y)
{
    static const uint8_t kX[8] = {4, 36, 68, 100, 132, 164, 196, 228};
    static const uint8_t kRow[5] = {16, 56, 96, 136, 176};
    const unsigned base = PPU_bgTilemapAdr(g_ppu, layer);
    const int tall = (g_ppu->bgXsc[layer] & 3) == 3;
    const unsigned h = g_ppu->hScroll[layer], v = g_ppu->vScroll[layer];
    Proof p = {0, 0};
    uint16_t first = 0;
    for (int i = 0; i < 16; i++) {
        const int x = kX[i & 7] + (i >> 3) * 16, row = kRow[i % 5];
        /* 64x32 maps ($41/$49): right half at +$400. 64x64 ($4B): also the
         * bottom half at +$800. */
        const unsigned cx = ((x + h) >> 3) & 63, cy = ((row + v) >> 3) & (tall ? 63 : 31);
        const unsigned addr = base + ((cx & 32) << 5) + ((cy & 32) << 6) + ((cy & 31) << 5) + (cx & 31);
        const uint16_t native = g_ppu->vram[addr & 0x7FFF];
        const uint16_t mine = RoomEntry(layer, (uint32_t)(cam_x + s_bias.bias_x + x),
                                        (uint32_t)(cam_y + s_bias.bias_y + row));
        if (native != mine) p.misses++;
        if (i == 0) first = native;
        else if (native != first) p.distinct = 1;
    }
    return p;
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
static int MapMarkerFullX(unsigned slot, int raw);

static int Clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static void FieldPolicy(void)
{
    int w = Ram(0x1924), h = Ram(0x1925);
    const unsigned shown = g_ppu->screenEnabled[0] | g_ppu->screenEnabled[1];
    const int picture = (g_ppu->bgmode & 7) == 1 && !(g_ppu->inidisp & 0x80) &&
        g_ppu->bgXsc[0] == 0x41 && (g_ppu->bgXsc[1] == 0x49 || g_ppu->bgXsc[1] == 0x4B) &&
        (shown & 1);
    int field = picture && w >= 32 && w <= 64 && h >= 32 && h <= 64;
    int cam_x = 0, cam_y = 0, second = 0, ox = 0, oy = 0, cam1_x = 0, cam1_y = 0;
    Proof p0 = {16, 0}, p1 = {0, 1};
    s_frozen = 0;
    if (field) {
        s_bias.bias_x = 2 * 16 * w;
        s_bias.bias_y = 2 * 16 * h;
        Camera(0, &cam_x, &cam_y);
        /* WRAM can be a frame ahead of the picture: on the frame a step is
         * decided the hero's tile ($0E89/$0E8A) has moved while the picture
         * has not, a whole metatile off. Try the neighbouring metatile
         * cameras; the proof picks the one the picture shows. */
        static const int8_t kTry[5][2] = {{0, 0}, {-16, 0}, {16, 0}, {0, -16}, {0, 16}};
        for (int i = 0; i < 5; i++) {
            Proof p = Prove(0, cam_x + kTry[i][0], cam_y + kTry[i][1]);
            if (i == 0 || p.misses < p0.misses) { p0 = p; ox = kTry[i][0]; oy = kTry[i][1]; }
            if (p0.misses <= 1) break;
        }
        cam_x += ox; cam_y += oy;
        second = Ram(0x1A4C) == 1 && (shown & 2);
        if (second) {
            Camera(1, &cam1_x, &cam1_y);
            cam1_x += ox; cam1_y += oy;
            p1 = Prove(1, cam1_x, cam1_y);
            /* A second layer that cannot be proven stays inside 256. */
            if (p1.misses > 1) second = 0;
        }
        /* A uniform screen proves nothing; it may only continue a run. */
        field = p0.misses <= 1 && (p0.distinct || s_streak);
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
        field = p0.misses <= 1;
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
                if (p1.misses > 1) second = 0;
            }
        } else {
            s_frozen = 0;
            w = Ram(0x1924); h = Ram(0x1925);
        }
    }
    /* BG2 at $4B (64x64, on the subscreen too) is a resident backdrop. */
    const int backdrop = !second && g_ppu->bgXsc[1] == 0x4B;
    s_streak = field ? s_streak + 1 : 0;
    const int active = s_streak >= 2;
    if (field) {
        s_last_cam_x = cam_x; s_last_cam_y = cam_y;
        s_last_cam1_x = cam1_x; s_last_cam1_y = cam1_y; s_last_second = second;
        for (int l = 0; l < 2; l++) {
            s_last_scroll[l][0] = g_ppu->hScroll[l];
            s_last_scroll[l][1] = g_ppu->vScroll[l];
        }
        if (!s_frozen) Snapshot();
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
        left = edge_black ? Clamp(cam_x, 0, budget) : budget;
        right = edge_black ? Clamp(16 * w - (cam_x + 256), 0, budget) : budget;
        for (int layer = 0; layer < 1 + second; layer++) {
            const int x = layer ? cam1_x : cam_x, y = layer ? cam1_y : cam_y;
            WsShadowSetWorld(layer, (uint32_t)(x + s_bias.bias_x), (uint32_t)(y + s_bias.bias_y));
            WsShadowSetScroll(layer, g_ppu->hScroll[layer], g_ppu->vScroll[layer]);
            WsShadowSetWorldProvider(layer, Provide, (void *)(intptr_t)layer, false);
            WsShadowSetBlankTile(layer, -1);
        }
        WsShadowFrame(g_ppu);
        PpuSetExtraSideSpace(g_ppu, left, right, 0);
        /* The wipe into a battle is a box closing on the hero (then a mosaic
         * zoom), and the way back opens one: window 1 on every layer, clip
         * to black outside it ($2130 bits 6-7 = 01; $40 going in, $50 coming
         * out), edges from HDMA. Scaled across the widened frame about the
         * box's centre, it covers the whole picture on the same point
         * instead of cutting the margins off. Only that set-up: other
         * window uses keep their native edges. */
        if (g_ppu->windowsel == 0x00222222 && (g_ppu->cgwsel & 0xC0) == 0x40)
            PpuSetWidescreenWindowScale(g_ppu, 0x3F, 0x01);
        /* BG3 (status and dialog windows) stays inside 256, and so does BG2
         * when it is not this room's second map layer. */
        PpuSetWidescreenLayerClamp(g_ppu, second || backdrop ? 0x0C : 0x0E);
        /* Below line 184 BG1/BG2 belong to the window system, not the room. */
        PpuSetWidescreenLayerClampBand(g_ppu, 0, kHudLine, kLastLine);
        PpuSetWidescreenLayerClampBand(g_ppu, 1, kHudLine, kLastLine);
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
    /* With full X the objects reach the whole margin on both sides. */
    s_obj_left = active && !s_frozen ? left : 0;
    s_obj_right = active && !s_frozen ? right : 0;
    if (s_log) {
        static int last_active = -1;
        static unsigned n;
        if (s_log > 1 || active != last_active || !(n++ % 120))
            fprintf(stderr, "[ffmq_ws] f=%d room=%dx%d cam=%d,%d miss=%d/%d second=%d "
                    "off=%d,%d streak=%d active=%d L=%d R=%d bgsc=%02X/%02X mode=%d ini=%02X tm=%02X/%02X "
                    "win=%08X tmw=%02X/%02X w1=%d,%d w2=%d,%d cgw=%02X mos=%02X\n",
                    snes_frame_counter, w, h, cam_x, cam_y, p0.misses, p1.misses, second,
                    ox, oy, s_streak, active, left, right, g_ppu->bgXsc[0], g_ppu->bgXsc[1],
                    g_ppu->bgmode & 7, g_ppu->inidisp, g_ppu->screenEnabled[0], g_ppu->screenEnabled[1],
                    (unsigned)g_ppu->windowsel, g_ppu->screenWindowed[0], g_ppu->screenWindowed[1],
                    g_ppu->window1left, g_ppu->window1right, g_ppu->window2left, g_ppu->window2right,
                    g_ppu->cgwsel, g_ppu->mosaic);
        last_active = active;
    }
}

/* Battles: mode 1, BG1 the enemies at $4000 (32x64), BG2 the backdrop at
 * $4800 (32x64), BG3 the menus and status. The backdrop is a 256 px ring
 * drawn as tiled pattern, so it repeats seamlessly into the margins straight
 * from VRAM; the enemies would repeat too, so BG1 stays inside 256. */
static int BattlePolicy(void)
{
    const unsigned shown = g_ppu->screenEnabled[0] | g_ppu->screenEnabled[1];
    /* The way out of a battle is the field's box wipe (window 1 on every
     * layer, clip to black outside, $2130 = $40) closing on the party, then
     * a mosaic zoom inside it. Mosaic is otherwise the battle intro's, which
     * stays 4:3. */
    const int wipe = g_ppu->windowsel == 0x00222222 && (g_ppu->cgwsel & 0xC0) == 0x40;
    if ((g_ppu->bgmode & 7) != 1 || (g_ppu->inidisp & 0x80) || (g_ppu->mosaic & 0x0F && !wipe) ||
        g_ppu->bgXsc[0] != 0x42 || g_ppu->bgXsc[1] != 0x4A || !(shown & 1))
        return 0;
    static int mode = -1;
    if (mode < 0) mode = getenv("FFMQ_WS_BATTLE") ? atoi(getenv("FFMQ_WS_BATTLE")) : 1;
    s_streak = 0;
    s_obj_left = s_obj_right = 0;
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
    (void)ppu; (void)context;
    if (line == kFirstLine && !BattlePolicy()) FieldPolicy();
}

void FfmqWideDrawPpuFrame(void)
{
    SyncFieldObjectHook();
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
    /* Start every frame pillarboxed with no world history; the observer
     * widens it once the picture is proven. */
    WsShadowReset();
    PpuSetExtraSideSpace(g_ppu, 0, 0, 0);
    const int budget = g_ppu->extraLeftRight;
    /* The renderer writes only each line's live span; clear the rest. */
    if (g_ppu->renderBuffer)
        for (int y = 0; y < 224; y++) {
            uint32_t *row = (uint32_t *)&g_ppu->renderBuffer[(size_t)y * g_ppu->renderPitch];
            memset(row, 0, sizeof(uint32_t) * (size_t)budget);
            memset(row + budget + 256, 0, sizeof(uint32_t) * (size_t)budget);
        }
    snes_beam_frame_driver_draw_ppu_frame_observed(Observe, NULL);
    /* The status band (lines 184-223) is the window system's in the field
     * and in battle: its layers are clamped, but colour math on the backdrop
     * (battle flashes, fades) would still light the margins beside it. */
    if (g_ppu->renderBuffer && (g_ppu->extraLeftCur || g_ppu->extraRightCur))
        for (int y = kHudLine; y < 224; y++) {
            uint32_t *row = (uint32_t *)&g_ppu->renderBuffer[(size_t)y * g_ppu->renderPitch];
            memset(row, 0, sizeof(uint32_t) * (size_t)budget);
            memset(row + budget + 256, 0, sizeof(uint32_t) * (size_t)budget);
        }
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
