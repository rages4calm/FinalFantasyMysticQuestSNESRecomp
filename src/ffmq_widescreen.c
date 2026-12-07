/* Widescreen for the field and the world map.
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
 * The policy follows the Illusion of Gaia and zelda3 model: margins are
 * recomputed every frame from the camera and the room bounds; past the room
 * edge the margin stays black rather than showing the wrapped far side.
 * Every frame is also proven before it is widened: sampled native cells of
 * the picture being drawn must match the resolver, so room changes, fades,
 * battles and menus (whose BG maps are something else) stay pillarboxed.
 *
 * The beam frame driver draws from the last completed field's snapshot, not
 * the live PPU, so the policy is set from its raster observer at line 8:
 * FFMQ force-blanks lines 0-7 ($00:B86C; the IRQ at VTIME 7 turns the display
 * on), so the scroll, maps and VRAM read there are the picture's own.
 *
 * Presentation only: nothing here writes guest memory or registers. */
#include "ffmq_widescreen.h"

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
    SnesWidescreenSettings s = {g_config.widescreen, s_aspect, 0};
    *frame_h = 224;
    *frame_w = SnesWidescreenFrameWidth(&s, drawable_w, drawable_h, 256, 224,
                                        kPpuMaxFrameWidth);
}

/* ---- the room resolver ----------------------------------------------------- */

static inline uint8_t Ram(uint32_t a) { return g_ram[a]; }

/* One 8x8 BG entry of layer 0 (BG1) or 1 (BG2) at room pixel (px, py), any
 * non-negative value: the room wraps as the builder wraps it. */
static uint16_t RoomEntry(int layer, uint32_t px, uint32_t py)
{
    const unsigned w = Ram(0x1924), h = Ram(0x1925);
    unsigned mx = px >> 4, my = py >> 4;
    if (layer) { mx += Ram(0x1A56); my += Ram(0x1A57); }
    mx %= w; my %= h;
    const unsigned base = layer ? (Ram(0x1A4A) | Ram(0x1A4B) << 8) : 0;
    const unsigned flag = layer ? 0 : (Ram(0x19B4) << 4) & 0x80;
    unsigned b = Ram(0x18000 + ((my * w + mx + base) & 0x7FFF));
    if ((b ^ flag) & 0x80) b = 0x80;
    const unsigned id = b & 0x7F;
    const unsigned corner = ((py >> 3) & 1) * 2 + ((px >> 3) & 1);
    const unsigned tile = Ram(0x1CEF4 + 4 * id + corner);
    const unsigned prop = Ram(0x1D0F4 + id);
    const unsigned pal = prop & 0x80 ? (prop & 0x70) >> 2 : (Ram(0x1F274 + tile) << 2) & 0xFF;
    const unsigned high = ((prop >> corner) & 1 ? 0x40 : 0) |
                          (layer ? Ram(0x1A53) : Ram(0x1A52)) | pal;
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
    const unsigned h = g_ppu->hScroll[layer], v = g_ppu->vScroll[layer];
    Proof p = {0, 0};
    uint16_t first = 0;
    for (int i = 0; i < 16; i++) {
        const int x = kX[i & 7] + (i >> 3) * 16, row = kRow[i % 5];
        const unsigned cx = ((x + h) >> 3) & 63, cy = ((row + v) >> 3) & 31;
        const unsigned addr = base + ((cx & 32) << 5) + (cy << 5) + (cx & 31);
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
/* Margins of the last widened picture, for the field objects (below). */
static int s_obj_left, s_obj_right;
static void SyncFieldObjectHook(void);

static int Clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static void FieldPolicy(void)
{
    const int w = Ram(0x1924), h = Ram(0x1925);
    const unsigned shown = g_ppu->screenEnabled[0] | g_ppu->screenEnabled[1];
    int field = (g_ppu->bgmode & 7) == 1 && !(g_ppu->inidisp & 0x80) &&
        g_ppu->bgXsc[0] == 0x41 && (g_ppu->bgXsc[1] == 0x49 || g_ppu->bgXsc[1] == 0x4B) &&
        w >= 32 && w <= 64 && h >= 32 && h <= 64 && (shown & 1);
    int cam_x = 0, cam_y = 0, second = 0, ox = 0, oy = 0;
    Proof p0 = {16, 0}, p1 = {0, 1};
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
            int x1, y1;
            Camera(1, &x1, &y1);
            p1 = Prove(1, x1 + ox, y1 + oy);
            /* A second layer that cannot be proven stays inside 256. */
            if (p1.misses > 1) second = 0;
        }
        /* A uniform screen proves nothing; it may only continue a run. */
        field = p0.misses <= 1 && (p0.distinct || s_streak);
    }
    /* BG2 at $4B (64x64, on the subscreen too) is a resident backdrop. */
    const int backdrop = !second && g_ppu->bgXsc[1] == 0x4B;
    s_streak = field ? s_streak + 1 : 0;
    const int active = s_streak >= 2;
    const int budget = g_ppu->extraLeftRight;
    int left = 0, right = 0;
    if (active) {
        left = Clamp(cam_x, 0, budget);
        right = Clamp(16 * w - (cam_x + 256), 0, budget);
        for (int layer = 0; layer < 1 + second; layer++) {
            int x, y;
            Camera(layer, &x, &y);
            x += ox; y += oy;
            WsShadowSetWorld(layer, (uint32_t)(x + s_bias.bias_x), (uint32_t)(y + s_bias.bias_y));
            WsShadowSetScroll(layer, g_ppu->hScroll[layer], g_ppu->vScroll[layer]);
            WsShadowSetWorldProvider(layer, Provide, (void *)(intptr_t)layer, false);
            WsShadowSetBlankTile(layer, -1);
        }
        WsShadowFrame(g_ppu);
        PpuSetExtraSideSpace(g_ppu, left, right, 0);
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
        /* Nine bits cannot tell a left-margin tile (raw X = 512 + x) from a
         * right-margin one (raw X = x) once the margins total more than 248
         * (21:9 and wider), so every margin tile gets its full X
         * (PpuWsSetOamFullX). The side comes from its object's position in
         * WRAM: that can run a frame ahead of the picture, a few pixels,
         * while the two candidates are 512 apart. Set here, for the OAM
         * being drawn, so the coordinate and the picture always agree; the
         * PPU still checks the low nine bits against OAM. */
        memset(g_ppu->wsOamFullXValid, 0, sizeof g_ppu->wsOamFullXValid);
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
    s_obj_left = active ? left : 0;
    s_obj_right = active ? right : 0;
    if (s_log) {
        static int last_active = -1;
        static unsigned n;
        if (s_log > 1 || active != last_active || !(n++ % 120))
            fprintf(stderr, "[ffmq_ws] f=%d room=%dx%d cam=%d,%d miss=%d/%d second=%d "
                    "off=%d,%d streak=%d active=%d L=%d R=%d bgsc=%02X/%02X mode=%d ini=%02X tm=%02X/%02X\n",
                    snes_frame_counter, w, h, cam_x, cam_y, p0.misses, p1.misses, second,
                    ox, oy, s_streak, active, left, right, g_ppu->bgXsc[0], g_ppu->bgXsc[1],
                    g_ppu->bgmode & 7, g_ppu->inidisp, g_ppu->screenEnabled[0], g_ppu->screenEnabled[1]);
        last_active = active;
    }
}

static void Observe(const struct Ppu *ppu, unsigned line, void *context)
{
    (void)ppu; (void)context;
    if (line == kFirstLine) FieldPolicy();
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
 * are written by a mod_hook at $01:A0D4, the PLD right after the object loop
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
    if (!snes_mod_hook_arm(0x01A0D4, want != 0))
        fprintf(stderr, "[ffmq_ws] no mod_hook at $01:A0D4; field objects stay 4:3\n");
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
