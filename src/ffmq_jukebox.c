/* ffmq_jukebox.c -- the music player (#6): a screen that lists the
 * soundtrack, plays any song, and can play them all in order, like the
 * Final Fantasy Pixel Remasters' music player. Opened from the settings
 * menu (MUSIC PLAYER under MUSIC).
 *
 * How it plays: the songs come from the game's own sound driver, through
 * the same request mailbox the game uses ($0500, see src/ffmq_settings.c),
 * so a music pack's track plays when one is installed (src/ffmq_qol.c) and
 * the original SPC song otherwise. The driver only runs while the game does,
 * so the game keeps running under the player, with no controller input.
 *
 * Nothing that happens underneath counts. Opening takes an in-memory
 * snapshot of the whole machine (and the music pack's playback position);
 * closing loads it back. The game is exactly where it was, and the area's
 * song carries on from where it was cut off.
 *
 * The screen is drawn over the game's own frame (the host's draw_frame),
 * at the frame's resolution with the 8x8 overlay font, so it scales and
 * goes through the shaders like the game does. A strip in the middle shows
 * the live game picture around the hero.
 *
 * Song lengths: what Play All plays of each song, the intro and two passes
 * of its loop (one pass for the world map's 2.5-minute loop), measured
 * from headless recordings of every song. */
#include "ffmq_jukebox.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common_rtl.h"
#include "ffmq_widescreen.h"
#include "snes/msu1.h"
#include "snes_overlay_draw.h"

const char *const g_ffmq_song_names[kFfmqSongCount] = {
    "BATTLE 1", "BATTLE 2", "BATTLE 3", "VICTORY", "WORLD MAP", "FOSSIL LABYRINTH",
    "ICE DUNGEON", "LAVA DOME", "PAZUZU'S TOWER", "WATERFALL AND DUNGEONS", "MIDDLE TOWER",
    "DOOM CASTLE", "FOREST", "PHOEBE'S CUTSCENE", "FORESTA", "FORESTA (2)", "FAERIA TOWN",
    "WINDARIA TOWN", "ROCK 'N' ROLL", "ROCK THEME", "PARTY MEMBER JOINS", "PARTY DEFEATED",
    "HURRY UP", "TITLE SCREEN", "ENDING", "CRYSTAL RESTORED",
};

/* The list's names: the same, short enough for a 4:3 row. */
static const char *const kListNames[kFfmqSongCount] = {
    "BATTLE 1", "BATTLE 2", "BATTLE 3", "VICTORY", "WORLD MAP", "FOSSIL LABYRINTH",
    "ICE DUNGEON", "LAVA DOME", "PAZUZU'S TOWER", "WATERFALL & DUNGEONS", "MIDDLE TOWER",
    "DOOM CASTLE", "FOREST", "PHOEBE'S CUTSCENE", "FORESTA", "FORESTA (2)", "FAERIA TOWN",
    "WINDARIA TOWN", "ROCK 'N' ROLL", "ROCK THEME", "PARTY MEMBER JOINS", "PARTY DEFEATED",
    "HURRY UP", "TITLE SCREEN", "ENDING", "CRYSTAL RESTORED",
};

/* Seconds x10 that Play All plays of each song (intro + loop x2; the world
 * map's loop x1; the party-join jingle and the ending as they are). */
static const uint16_t kPlayTenths[kFfmqSongCount] = {
    1250, 897, 1052, 526, 1498, 1620, 1580, 936, 2201, 1290, 713,
    1435, 1335, 1820, 1240, 1332, 2154, 1331, 611, 451, 48, 1212,
    721, 1187, 1678, 646,
};

enum {
    kMailbox = 0x0500,      /* song request, $FF = empty */
    kPlaying = 0x0605,      /* the driver's current song */
    kRows = 10,             /* list rows on screen */
    kRepeatDelay = 20, kRepeatRate = 5,   /* held Up/Down, frames */
    kFps = 60,
};

/* Colours (ARGB). The panels follow the Pixel Remaster's blue windows. */
#define COL_BG_TOP   0xFF0C1450u
#define COL_BG_BOT   0xFF050A28u
#define COL_WIN_TOP  0xFF3848A8u
#define COL_WIN_BOT  0xFF18225Eu
#define COL_EDGE     0xFFD8DCEAu
#define COL_EDGE_IN  0xFF6670B0u
#define COL_TEXT     0xFFF2F2F2u
#define COL_DIM      0xFFA8B0D8u
#define COL_GOLD     0xFFF8D048u
#define COL_SHADOW   0xFF0A0E30u

static int s_want_open, s_open;
static int s_sel, s_top;
static int s_play_all;
static int s_started = -1;          /* song index the player asked for, or -1 */
static unsigned s_cur_id = 0xFFFF;  /* $0605 as last seen */
static unsigned s_cur_frames;       /* frames since it changed */
static unsigned s_anim;
static uint16_t s_prev_pad, s_ignore;
static int s_hold_dir, s_hold_frames;
static int s_release_after_close;
static uint16_t s_mask_after_close;
static uint8_t *s_snap;
static size_t s_snap_size;
static uint8_t s_msu[MSU1_PLAYBACK_STATE_SIZE];
static int s_msu_saved;
static uint32_t *s_canvas, *s_game;
static size_t s_canvas_cap;
static int s_test_open_at = -2;
static uint64_t s_generation;   /* RtlStateGeneration() at open */

static int Log(void)
{
    static int on = -1;
    if (on < 0) { const char *e = getenv("FFMQ_JUKEBOX_LOG"); on = e && *e && *e != '0'; }
    return on;
}

void FfmqJukeboxRequestOpen(void) { if (!s_open) s_want_open = 1; }
bool FfmqJukeboxIsOpen(void) { return s_open != 0; }

static int PlayingIndex(void)
{
    const unsigned id = g_ram[kPlaying];
    return id >= 1 && id <= kFfmqSongCount ? (int)id - 1 : -1;
}

static void Request(int index)
{
    /* 0 is silence: the driver plays song 0 (src/ffmq_qol.c stops a pack
     * track for it as well). */
    g_ram[kMailbox] = (uint8_t)(index < 0 ? 0 : index + 1);
    s_started = index;
    if (Log()) fprintf(stderr, "[jukebox] f=%d request song %d\n", snes_frame_counter, index + 1);
}

static void Open(uint16_t pad)
{
    s_want_open = 0;
    if (!s_snap) {
        s_snap_size = 0;
        for (size_t cap = (size_t)4 << 20; cap <= ((size_t)16 << 20) && !s_snap_size; cap *= 2) {
            uint8_t *buf = (uint8_t *)realloc(s_snap, cap);
            if (!buf) break;
            s_snap = buf;
            s_snap_size = RtlSaveSnapshotToMemoryLocal(s_snap, cap);
        }
    }
    if (!s_snap_size) {
        fprintf(stderr, "[jukebox] could not snapshot the machine; the player stays closed\n");
        free(s_snap); s_snap = NULL;
        return;
    }
    s_msu_saved = msu1_enabled();
    if (s_msu_saved) msu1_capture_playback(s_msu);
    s_open = 1;
    s_generation = RtlStateGeneration();
    s_started = -1;
    s_play_all = 0;
    const int p = PlayingIndex();
    s_sel = p >= 0 ? p : 0;
    s_top = s_sel - kRows / 2;
    if (s_top > kFfmqSongCount - kRows) s_top = kFfmqSongCount - kRows;
    if (s_top < 0) s_top = 0;
    s_cur_id = g_ram[kPlaying];
    s_cur_frames = 0;
    s_ignore = pad;          /* the button that opened it, until released */
    s_prev_pad = pad;
    s_hold_dir = 0;
    if (Log()) fprintf(stderr, "[jukebox] f=%d open (snapshot %zu bytes, song %u)\n",
                       snes_frame_counter, s_snap_size, s_cur_id);
}

static void Close(uint16_t pad)
{
    s_open = 0;
    s_want_open = 0;
    const bool ok = RtlLoadSnapshotFromMemoryLocal(s_snap, s_snap_size);
    if (ok && s_msu_saved) msu1_restore_playback(s_msu);
    free(s_snap); s_snap = NULL; s_snap_size = 0;
    s_mask_after_close = pad;
    s_release_after_close = 1;
    if (Log() || !ok)
        fprintf(stderr, "[jukebox] f=%d close: %s (song %u)\n", snes_frame_counter,
                ok ? "game restored" : "RESTORE FAILED, the game carries on as it is", g_ram[kPlaying]);
}

static void Select(int sel)
{
    if (sel < 0) sel = 0;
    if (sel > kFfmqSongCount - 1) sel = kFfmqSongCount - 1;
    s_sel = sel;
    if (s_sel < s_top) s_top = s_sel;
    if (s_sel >= s_top + kRows) s_top = s_sel - kRows + 1;
}

static void Step(uint16_t pad)
{
    s_ignore &= pad;                       /* a released button counts again */
    const uint16_t live = pad & (uint16_t)~s_ignore;
    const uint16_t press = live & (uint16_t)~s_prev_pad;
    s_prev_pad = live;
    s_anim++;

    const unsigned id = g_ram[kPlaying];
    if (id != s_cur_id) { s_cur_id = id; s_cur_frames = 0; }
    else s_cur_frames++;

    /* Up/Down with repeat; Left/Right and L/R a page. */
    const int dir = (live & SNES_PAD_UP) ? -1 : (live & SNES_PAD_DOWN) ? 1 : 0;
    if (dir && dir != s_hold_dir) { Select(s_sel + dir); s_hold_frames = 0; }
    else if (dir && ++s_hold_frames >= kRepeatDelay && (s_hold_frames - kRepeatDelay) % kRepeatRate == 0)
        Select(s_sel + dir);
    s_hold_dir = dir;
    if (press & (SNES_PAD_LEFT | SNES_PAD_L)) Select(s_sel - kRows);
    if (press & (SNES_PAD_RIGHT | SNES_PAD_R)) Select(s_sel + kRows);

    if (press & SNES_PAD_A) {
        if (s_started == s_sel && PlayingIndex() == s_sel) { Request(-1); s_play_all = 0; }
        else Request(s_sel);
    }
    if (press & SNES_PAD_Y) {
        s_play_all = !s_play_all;
        if (s_play_all && (s_started < 0 || PlayingIndex() != s_started)) Request(s_sel);
    }
    /* Play All: the next song once this one has played its length. */
    if (s_play_all && s_started >= 0 && PlayingIndex() == s_started &&
        s_cur_frames >= (unsigned)kPlayTenths[s_started] * kFps / 10) {
        const int next = (s_started + 1) % kFfmqSongCount;
        Select(next);
        Request(next);
    }
}

bool FfmqJukeboxFrameBegin(uint32_t *inputs)
{
    if (RtlSpeculativeFrame()) {
        if (s_open) *inputs &= ~0xFFFu;
        return true;
    }
    if (s_test_open_at == -2) {
        const char *e = getenv("FFMQ_JUKEBOX_OPEN_AT");
        s_test_open_at = e && *e ? atoi(e) : -1;
    }
    if (s_test_open_at >= 0 && snes_frame_counter >= s_test_open_at && !s_open) {
        s_test_open_at = -1;
        s_want_open = 1;
    }
    const uint16_t pad = (uint16_t)(*inputs & 0xFFFu);
    if (s_release_after_close) {
        /* Buttons held when it closed reach the game only once released. */
        s_mask_after_close &= pad;
        if (!s_mask_after_close) s_release_after_close = 0;
        *inputs &= ~(uint32_t)s_mask_after_close;
    }
    if (s_want_open && !s_open) Open(pad);
    if (!s_open) return true;
    if (RtlStateGeneration() != s_generation) {
        /* A save state was loaded or the game reset while the player was
         * open: that is where the player wants to be now, so close without
         * putting the old moment back. */
        s_open = 0; s_want_open = 0;
        free(s_snap); s_snap = NULL; s_snap_size = 0;
        fprintf(stderr, "[jukebox] f=%d a state was loaded; closing without restoring\n", snes_frame_counter);
        return true;
    }
    *inputs &= ~0xFFFu;                    /* the game underneath gets nothing */
    if (pad & ~s_ignore & (SNES_PAD_B | SNES_PAD_START) & ~s_prev_pad) {
        Close(pad);
        *inputs &= ~(uint32_t)pad;
        return true;
    }
    Step(pad);
    return true;
}

/* ---- drawing ------------------------------------------------------------ */

static uint32_t Mix(uint32_t a, uint32_t b, int t, int n)
{
    uint32_t out = 0xFF000000u;
    for (int s = 0; s < 24; s += 8) {
        const int ca = (int)(a >> s & 0xFF), cb = (int)(b >> s & 0xFF);
        out |= (uint32_t)(ca + (cb - ca) * t / (n ? n : 1)) << s;
    }
    return out;
}

static void Pixel(uint32_t *c, int W, int x, int y, uint32_t col)
{
    if (x >= 0 && x < W && y >= 0 && y < 224) c[(size_t)y * W + x] = col;
}

static void Bitmap(uint32_t *c, int W, int x0, int y0, const char *const *rows, int n,
                   uint32_t fg, uint32_t edge)
{
    for (int y = 0; y < n; y++)
        for (int x = 0; rows[y][x]; x++) {
            const char k = rows[y][x];
            if (k == 'W') Pixel(c, W, x0 + x, y0 + y, fg);
            else if (k == 'X') Pixel(c, W, x0 + x, y0 + y, edge);
        }
}

static void Text(uint32_t *c, int W, int x, int y, const char *s, uint32_t col)
{
    snes_ovl_draw_text(c, W, 224, x + 1, y + 1, s, COL_SHADOW, 1);
    snes_ovl_draw_text(c, W, 224, x, y, s, col, 1);
}

/* A window: gradient fill, light outer edge, darker inner edge, cut corners. */
static void Window(uint32_t *c, int W, int x, int y, int w, int h)
{
    for (int j = 0; j < h; j++) {
        const uint32_t col = Mix(COL_WIN_TOP, COL_WIN_BOT, j, h - 1);
        for (int i = 0; i < w; i++) Pixel(c, W, x + i, y + j, col);
    }
    snes_ovl_stroke_rect(c, W, 224, x, y, w, h, COL_EDGE);
    snes_ovl_stroke_rect(c, W, 224, x + 1, y + 1, w - 2, h - 2, COL_EDGE_IN);
    const int cx[4] = { x, x + w - 1, x, x + w - 1 }, cy[4] = { y, y, y + h - 1, y + h - 1 };
    for (int k = 0; k < 4; k++) {
        const uint32_t bg = Mix(COL_BG_TOP, COL_BG_BOT, cy[k], 223);
        Pixel(c, W, cx[k], cy[k], bg);
    }
}

static const char *const kHand[] = {
    "...XXXX....",
    "..XWWWWXXXX",
    ".XWWWWWWWWX",
    "XWWWWWXXXX.",
    "XWWWWWWWX..",
    "XWWWWWXX...",
    ".XWWWWX....",
    "..XXXX.....",
};
static const char *const kSpeaker[] = {
    "...W", "..WW", "WWWW", "WWWW", "WWWW", "..WW", "...W",
};
static const char *const kNote[] = {
    "..WW.", "..W.W", "..W..", "..W..", ".WW..", "WWW..", ".W...",
};

/* A key cap: a small rounded box with its letter. */
static int Key(uint32_t *c, int W, int x, int y, char letter, uint32_t col)
{
    snes_ovl_fill_rect(c, W, 224, x + 1, y, 9, 11, col);
    snes_ovl_fill_rect(c, W, 224, x, y + 1, 11, 9, col);
    char s[2] = { letter, 0 };
    snes_ovl_draw_text(c, W, 224, x + 2, y + 2, s, 0xFF101428u, 1);
    return x + 14;
}

static void Draw(uint32_t *c, int W, const uint32_t *game)
{
    /* Backdrop. */
    for (int y = 0; y < 224; y++) {
        const uint32_t col = Mix(COL_BG_TOP, COL_BG_BOT, y, 223);
        uint32_t *r = c + (size_t)y * W;
        for (int x = 0; x < W; x++) r[x] = col;
    }
    /* Title and help. */
    Window(c, W, 4, 4, 106, 17);
    Text(c, W, 9, 9, "MUSIC PLAYER", COL_TEXT);
    Window(c, W, 112, 4, W - 116, 17);
    Text(c, W, 119, 9, s_play_all ? "PLAYING ALL" : "PICK A SONG", COL_TEXT);

    /* The live game around the hero. */
    const int sy = 24, sh = 48;
    Window(c, W, 4, sy, W - 8, sh);
    {
        const int ih = sh - 4, iw = W - 12, src_y = 96 - ih / 2;
        for (int y = 0; y < ih; y++) {
            const uint32_t *s = game + (size_t)(src_y + y) * W;
            uint32_t *d = c + (size_t)(sy + 2 + y) * W + 6;
            memcpy(d, s + 6, sizeof(uint32_t) * (size_t)iw);
        }
        /* Notes over the hero while a song plays. */
        if (PlayingIndex() >= 0) {
            for (int k = 0; k < 2; k++) {
                const double t = (double)s_anim / 18.0 + k * 1.7;
                const int nx = W / 2 + (k ? 10 : -16) + (int)(2.0 * sin(t * 0.7));
                const int ny = sy + 8 + (int)(4.0 * sin(t));
                Bitmap(c, W, nx + 1, ny + 1, kNote, 7, COL_SHADOW, 0);
                Bitmap(c, W, nx, ny, kNote, 7, k ? COL_GOLD : 0xFF7FD8F8u, 0);
            }
        }
        /* Play All pill. */
        const int px = 10, py = sy + 5, pw = 8 * 12 + 8;
        snes_ovl_fill_rect(c, W, 224, px + 2, py, pw - 4, 12, 0xFF182878u);
        snes_ovl_fill_rect(c, W, 224, px, py + 2, pw, 8, 0xFF182878u);
        snes_ovl_draw_text(c, W, 224, px + 4, py + 2, "PLAY ALL", COL_TEXT, 1);
        snes_ovl_draw_text(c, W, 224, px + 4 + 9 * 8, py + 2, s_play_all ? "ON" : "OFF",
                           s_play_all ? COL_GOLD : COL_DIM, 1);
    }

    /* The list. */
    const int ly = 76, lh = 120;
    Window(c, W, 4, ly, W - 8, lh);
    const int playing = PlayingIndex();
    for (int i = 0; i < kRows; i++) {
        const int song = s_top + i;
        if (song >= kFfmqSongCount) break;
        const int y = ly + 5 + i * 11;
        const int is_play = song == playing;
        const uint32_t col = is_play ? COL_GOLD : COL_TEXT;
        if (song == s_sel) Bitmap(c, W, 6, y, kHand, 8, 0xFFFFFFFFu, 0xFF202040u);
        Bitmap(c, W, 19, y, kSpeaker, 7, is_play ? COL_GOLD : COL_DIM, 0);
        if (is_play && (s_anim / 20) % 2 == 0) {
            Pixel(c, W, 24, y + 2, COL_GOLD); Pixel(c, W, 24, y + 3, COL_GOLD); Pixel(c, W, 24, y + 4, COL_GOLD);
            Pixel(c, W, 26, y + 1, COL_GOLD); Pixel(c, W, 26, y + 3, COL_GOLD); Pixel(c, W, 26, y + 5, COL_GOLD);
        }
        char num[4], tm[12];
        snprintf(num, sizeof num, "%02d", song + 1);
        Text(c, W, 29, y, num, col);
        Text(c, W, 48, y, kListNames[song], col);
        unsigned secs = kPlayTenths[song] / 10;
        if (is_play) {
            /* Elapsed, wrapping at the song's length when it repeats. */
            const unsigned len = kPlayTenths[song] * kFps / 10;
            secs = (len ? s_cur_frames % len : s_cur_frames) / kFps;
        }
        snprintf(tm, sizeof tm, "%u:%02u", secs / 60, secs % 60);
        Text(c, W, W - 12 - 8 * (int)strlen(tm), y, tm, col);
    }
    /* Scroll bar. */
    {
        const int bx = W - 10, by = ly + 4, bh = lh - 8;
        snes_ovl_fill_rect(c, W, 224, bx, by, 3, bh, 0xFF101848u);
        const int th = bh * kRows / kFfmqSongCount;
        const int ty = by + (bh - th) * s_top / (kFfmqSongCount - kRows);
        snes_ovl_fill_rect(c, W, 224, bx, ty, 3, th, COL_EDGE);
    }

    /* Hints. */
    const int fy = 200;
    Window(c, W, 4, fy, W - 8, 20);
    const int play_stop = s_started == s_sel && playing == s_sel;
    const char *a_text = play_stop ? "STOP" : "PLAY";
    int x = W - 12 - (14 + 8 * (int)strlen(a_text) + 8 + 14 + 8 * 8 + 8 + 14 + 4 * 8);
    if (x < 10) x = 10;
    x = Key(c, W, x, fy + 5, 'A', SNES_OVL_COL_A);
    Text(c, W, x, fy + 7, a_text, COL_TEXT);
    x += 8 * (int)strlen(a_text) + 8;
    x = Key(c, W, x, fy + 5, 'Y', SNES_OVL_COL_Y);
    Text(c, W, x, fy + 7, "PLAY ALL", COL_TEXT);
    x += 8 * 8 + 8;
    x = Key(c, W, x, fy + 5, 'B', SNES_OVL_COL_B);
    Text(c, W, x, fy + 7, "BACK", COL_TEXT);
}

int FfmqDrawFrame(uint8_t *dst, size_t pitch, const uint8_t *field,
                  int frame_w, int frame_h, double alpha)
{
    int composed = FfmqWideDrawFrame(dst, pitch, field, frame_w, frame_h, alpha);
    if (!s_open || frame_w <= 0 || frame_h <= 0) return composed;
    if (!composed) {
        /* What the host would have presented: the field as it is. */
        for (int y = 0; y < frame_h; y++)
            memcpy(dst + (size_t)y * pitch, field + (size_t)y * frame_w * 4, (size_t)frame_w * 4);
    }
    /* The screen is laid out on a 224-line canvas as wide as the frame's
     * aspect, then scaled to the frame (1:1 unless world zoom is on). */
    int W = (frame_w * 224 / frame_h) & ~1;
    if (W < 256) W = 256;
    const size_t need = (size_t)W * 224;
    if (need > s_canvas_cap) {
        uint32_t *a = (uint32_t *)realloc(s_canvas, need * 4), *b;
        if (!a) return 1;
        s_canvas = a;
        b = (uint32_t *)realloc(s_game, need * 4);
        if (!b) return 1;
        s_game = b;
        s_canvas_cap = need;
    }
    for (int y = 0; y < 224; y++) {
        const uint32_t *s = (const uint32_t *)(dst + (size_t)(y * frame_h / 224) * pitch);
        uint32_t *d = s_game + (size_t)y * W;
        for (int x = 0; x < W; x++) d[x] = s[x * frame_w / W];
    }
    Draw(s_canvas, W, s_game);
    for (int y = 0; y < frame_h; y++) {
        const uint32_t *s = s_canvas + (size_t)(y * 224 / frame_h) * W;
        uint32_t *d = (uint32_t *)(dst + (size_t)y * pitch);
        for (int x = 0; x < frame_w; x++) d[x] = s[x * W / frame_w];
    }
    return 1;
}
