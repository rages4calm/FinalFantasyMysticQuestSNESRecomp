/* ffmq_settings.c -- Final Fantasy Mystic Quest's rows in the in-game
 * settings menu (snesrecomp runner/src/snes_settings_menu.h; the host lists
 * display, audio, RetroAchievements and system rows around these).
 *
 * The rows are the mod packages' features and options, read from the mod
 * runtime (the launcher's Mods page reads the same catalog), so a feature
 * added to a manifest shows up here without a change to this file. Every
 * change is written to mods/preloaded/state.toml at once
 * (snes_mod_runtime_persist_feature_c), so the launcher and the next launch
 * agree with what the player picked in game.
 *
 * Live or next launch, per feature:
 *   live     the ffmq.cheats features. They are three values a frame callback
 *            reads (src/ffmq_cheats.c), so changing them mid-session is the
 *            same thing the activation plugin does at boot.
 *   restart  everything else. The fixes and gameplay features patch ROM bytes
 *            or arm mod_hooks when the mods are activated, and the runtime
 *            cannot re-run activation mid-session safely: activation also
 *            clears every frame/APU/input callback, re-inits the MSU-1 chip,
 *            and re-runs src/ffmq_ra.c's decision, which could turn
 *            achievements back ON for a session that already had a cheat. So
 *            those rows say "APPLIES ON THE NEXT LAUNCH", and "NEXT LAUNCH"
 *            whenever the chosen value differs from what this session runs.
 *
 * RetroAchievements: turning a live feature ON that kFfmqRaRules says blocks
 * achievements turns them off for the rest of the session at once
 * (SnesRa_SetBlocked unloads the set). Turning it off again never turns them
 * back on; the next launch decides afresh (src/ffmq_ra.c). A restart row
 * changes nothing this session, so it does not touch achievements either. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ffmq_cheats.h"
#include "ffmq_ra.h"
#include "ffmq_settings.h"
#include "mod_runtime.h"
#include "snes_ra.h"
#include "snes_settings_menu.h"
#include "common_rtl.h"
#include "save_state_slots.h"
#include "ffmq_widescreen.h"
#include "config.h"

static void AddSaveRows(void);
static void AddViewRows(void);
static void AddMusicRows(void);

enum { kMaxPackages = 16, kMaxFeatures = 48, kMaxOptions = 48, kMaxChoices = 12 };

/* Applied mid-session; everything else waits for the next launch. */
static const struct {
    const char *package, *feature;
    void (*apply)(void);
} kLive[] = {
    {"ffmq.cheats", "hp", FfmqCheatsApplySelection},
    {"ffmq.cheats", "charges", FfmqCheatsApplySelection},
    {"ffmq.cheats", "gold", FfmqCheatsApplySelection},
};

typedef struct {
    char header[SNES_MOD_INFO_NAME_LEN + 32];
} PackageRow;

typedef struct {
    char package[SNES_MOD_INFO_ID_LEN], feature[SNES_MOD_INFO_ID_LEN];
    char label[SNES_MOD_INFO_NAME_LEN];
    char help[SNES_MOD_INFO_DESC_LEN + 64];
    void (*apply)(void);   /* NULL: next launch */
    int blocks_ra;
    int boot_enabled;
} FeatureRow;

typedef struct {
    int feature;           /* index into s_features */
    char id[SNES_MOD_INFO_ID_LEN];
    char label[SNES_MOD_INFO_NAME_LEN];
    char help[SNES_MOD_INFO_DESC_LEN + SNES_MOD_INFO_NAME_LEN + 8];
    int type;
    int min, max, step;
    int choice_count;
    char values[kMaxChoices][SNES_MOD_INFO_VALUE_LEN];
    char labels[kMaxChoices][SNES_MOD_INFO_NAME_LEN];
    const char *choice_ptrs[kMaxChoices];
    int boot_value;        /* as get() returns it */
} OptionRow;

static PackageRow s_packages[kMaxPackages];
static FeatureRow s_features[kMaxFeatures];
static OptionRow s_options[kMaxOptions];
static int s_package_count, s_feature_count, s_option_count;

/* ---- features ------------------------------------------------------------- */
static int FeatureGet(void *ud)
{
    const FeatureRow *f = &s_features[(intptr_t)ud];
    return snes_mod_runtime_feature_enabled_c(f->package, f->feature) > 0;
}

static int FeatureBoot(void *ud) { return s_features[(intptr_t)ud].boot_enabled; }

static void TurnAchievementsOffIfBlocking(const FeatureRow *f)
{
    if (!f->blocks_ra) return;
    char scratch[128];
    const FfmqRaFeature on = {f->package, f->feature};
    const char *why = FfmqRaBlockReason(&on, 1, scratch, sizeof scratch);
    if (why) {
        fprintf(stderr, "[ffmq_settings] %s/%s turned on in game: RetroAchievements off "
                        "for the rest of this session\n", f->package, f->feature);
        SnesRa_SetBlocked(why);
    }
}

static void FeatureSet(void *ud, int v)
{
    const FeatureRow *f = &s_features[(intptr_t)ud];
    if (!snes_mod_runtime_persist_feature_c(f->package, f->feature, v != 0, NULL, NULL))
        fprintf(stderr, "[ffmq_settings] could not save %s/%s\n", f->package, f->feature);
    fprintf(stderr, "[ffmq_settings] %s/%s %s (%s)\n", f->package, f->feature,
            FeatureGet(ud) ? "on" : "off", f->apply ? "now" : "next launch");
    if (!f->apply) return;
    if (FeatureGet(ud)) TurnAchievementsOffIfBlocking(f);
    f->apply();
}

/* ---- options -------------------------------------------------------------- */
static int OptionGet(void *ud)
{
    const OptionRow *o = &s_options[(intptr_t)ud];
    const FeatureRow *f = &s_features[o->feature];
    char v[SNES_MOD_INFO_VALUE_LEN] = "";
    snes_mod_runtime_feature_option_value_c(f->package, f->feature, o->id, v, sizeof v);
    switch (o->type) {
    case SNES_MOD_OPTION_TYPE_CHOICE:
        for (int i = 0; i < o->choice_count; i++)
            if (!strcmp(v, o->values[i])) return i;
        return 0;
    case SNES_MOD_OPTION_TYPE_BOOLEAN:
        return !strcmp(v, "true") || !strcmp(v, "1");
    default:
        return atoi(v);
    }
}

static int OptionBoot(void *ud) { return s_options[(intptr_t)ud].boot_value; }

static int OptionDimmed(void *ud)
{
    return !FeatureGet((void *)(intptr_t)s_options[(intptr_t)ud].feature);
}

static void OptionSet(void *ud, int v)
{
    const OptionRow *o = &s_options[(intptr_t)ud];
    const FeatureRow *f = &s_features[o->feature];
    char value[SNES_MOD_INFO_VALUE_LEN];
    switch (o->type) {
    case SNES_MOD_OPTION_TYPE_CHOICE:
        if (v < 0 || v >= o->choice_count) return;
        snprintf(value, sizeof value, "%s", o->values[v]);
        break;
    case SNES_MOD_OPTION_TYPE_BOOLEAN:
        snprintf(value, sizeof value, "%s", v ? "true" : "false");
        break;
    default:
        snprintf(value, sizeof value, "%d", v);
        break;
    }
    /* -1: the option changes, the feature's on/off stays as it is. */
    if (!snes_mod_runtime_persist_feature_c(f->package, f->feature, -1, o->id, value))
        fprintf(stderr, "[ffmq_settings] could not save %s/%s %s\n", f->package, f->feature, o->id);
    fprintf(stderr, "[ffmq_settings] %s/%s %s = %s (%s)\n", f->package, f->feature, o->id,
            value, f->apply ? "now" : "next launch");
    if (f->apply) f->apply();
}

/* A range a player steps through with Left/Right: at most about a hundred
 * steps end to end (held, the menu speeds up 10x and 100x on top). */
static int MenuStep(int64_t min, int64_t max, int64_t step)
{
    int64_t s = step > 0 ? step : 1;
    while ((max - min) / s > 200) s *= 10;
    return (int)s;
}

/* ---- the rows --------------------------------------------------------------- */
static int Blocks(const char *package, const char *feature)
{
    for (const FfmqRaRule *r = kFfmqRaRules; r->package; r++)
        if (!strcmp(r->package, package) && !strcmp(r->feature, feature))
            return r->blocks;
    return 1;   /* no row: ffmq_ra.c treats it as blocking */
}

static void AddOptions(int fi, const SnesModFeatureInfo *info)
{
    const FeatureRow *f = &s_features[fi];
    for (int k = 0; k < info->option_count && s_option_count < kMaxOptions; k++) {
        SnesModOptionInfo oi;
        if (!snes_mod_runtime_option_info_c(f->package, f->feature, k, &oi)) continue;
        const int oidx = s_option_count;
        OptionRow *o = &s_options[s_option_count++];
        memset(o, 0, sizeof *o);
        o->feature = fi;
        o->type = oi.type;
        snprintf(o->id, sizeof o->id, "%s", oi.id);
        snprintf(o->label, sizeof o->label, "%s", oi.label);
        /* The full label (the row may cut it short), then what it does. */
        snprintf(o->help, sizeof o->help, "%s: %s", oi.label,
                 oi.description[0] ? oi.description : info->description);
        SnesSettingItem it;
        memset(&it, 0, sizeof it);
        it.label = o->label;
        it.ud = (void *)(intptr_t)oidx;
        it.get = OptionGet;
        it.set = OptionSet;
        it.dimmed = OptionDimmed;
        it.indent = 1;
        it.help = o->help;
        it.restart = f->apply == NULL;
        it.running = f->apply ? NULL : OptionBoot;
        switch (oi.type) {
        case SNES_MOD_OPTION_TYPE_CHOICE:
            o->choice_count = oi.choice_count < kMaxChoices ? oi.choice_count : kMaxChoices;
            for (int c = 0; c < o->choice_count; c++) {
                snes_mod_runtime_option_choice_c(f->package, f->feature, o->id, c,
                                                 o->values[c], sizeof o->values[c],
                                                 o->labels[c], sizeof o->labels[c]);
                o->choice_ptrs[c] = o->labels[c];
            }
            it.kind = kSnesSetting_Choice;
            it.choices = o->choice_ptrs;
            it.count = o->choice_count;
            break;
        case SNES_MOD_OPTION_TYPE_BOOLEAN:
            it.kind = kSnesSetting_Toggle;
            break;
        default:
            o->min = (int)oi.min_value;
            o->max = (int)oi.max_value;
            o->step = MenuStep(oi.min_value, oi.max_value, oi.step);
            it.kind = kSnesSetting_Range;
            it.min = o->min;
            it.max = o->max;
            it.step = o->step;
            break;
        }
        o->boot_value = OptionGet(it.ud);
        snes_settings_menu_add(&it);
    }
}

void FfmqSettingsInstall(void)
{
    const int n = snes_mod_runtime_feature_count_c();
    char last_package[SNES_MOD_INFO_ID_LEN] = "";
    for (int i = 0; i < n && s_feature_count < kMaxFeatures; i++) {
        SnesModFeatureInfo info;
        if (!snes_mod_runtime_feature_info_c(i, &info)) continue;

        if (strcmp(info.package_id, last_package) && s_package_count < kMaxPackages) {
            snprintf(last_package, sizeof last_package, "%s", info.package_id);
            /* Say it in the header when every feature of the package turns
             * achievements off (the cheats, the fixes). */
            int all_block = 1;
            for (int j = i; j < n; j++) {
                SnesModFeatureInfo other;
                if (!snes_mod_runtime_feature_info_c(j, &other) ||
                    strcmp(other.package_id, info.package_id)) break;
                all_block &= Blocks(other.package_id, other.feature_id);
            }
            PackageRow *p = &s_packages[s_package_count++];
            snprintf(p->header, sizeof p->header, "%s%s", info.package_name,
                     all_block ? " (NO RETROACHIEVEMENTS)" : "");
            SnesSettingItem h;
            memset(&h, 0, sizeof h);
            h.kind = kSnesSetting_Header;
            h.label = p->header;
            snes_settings_menu_add(&h);
        }

        const int fi = s_feature_count++;
        FeatureRow *f = &s_features[fi];
        memset(f, 0, sizeof *f);
        snprintf(f->package, sizeof f->package, "%s", info.package_id);
        snprintf(f->feature, sizeof f->feature, "%s", info.feature_id);
        snprintf(f->label, sizeof f->label, "%s", info.name);
        for (size_t k = 0; k < sizeof kLive / sizeof kLive[0]; k++)
            if (!strcmp(kLive[k].package, f->package) && !strcmp(kLive[k].feature, f->feature))
                f->apply = kLive[k].apply;
        f->blocks_ra = Blocks(f->package, f->feature);
        snprintf(f->help, sizeof f->help, "%s%s",
                 f->blocks_ra ? "TURNS RETROACHIEVEMENTS OFF. " : "", info.description);
        f->boot_enabled = info.enabled;

        SnesSettingItem it;
        memset(&it, 0, sizeof it);
        it.kind = kSnesSetting_Toggle;
        it.label = f->label;
        it.ud = (void *)(intptr_t)fi;
        it.get = FeatureGet;
        it.set = FeatureSet;
        it.help = f->help;
        it.restart = f->apply == NULL;
        it.running = f->apply ? NULL : FeatureBoot;
        snes_settings_menu_add(&it);
        AddOptions(fi, &info);
    }
    AddMusicRows();
    AddViewRows();
    AddSaveRows();
    fprintf(stderr, "[ffmq_settings] %d mod features, %d options in the settings menu\n",
            s_feature_count, s_option_count);
}

/* ---- erasing saves ---------------------------------------------------------
 * Battery save: three files of 0x38C bytes, "FF0!" first, and the game keeps
 * three identical copies of all three (SRAM $0000, $0AA4, $1548). A file is
 * gone only when its block is cleared in every copy. The rest of SRAM ($1FEC
 * on: the RNG seed) is left alone. Written to saves/save.srm at once, so
 * quitting without saving in game cannot bring it back. */
enum { kSaveBlock = 0x38C, kSaveFiles = 3 };
static const unsigned kSaveCopies[3] = {0x0000, 0x0AA4, 0x1548};

static int SaveFileUsed(int file)
{
    if (!g_sram || g_sram_size < 0x2000) return 0;
    for (int c = 0; c < 3; c++)
        if (!memcmp(g_sram + kSaveCopies[c] + file * kSaveBlock, "FF0!", 4)) return 1;
    return 0;
}
static int SaveFileEmpty(void *ud) { return !SaveFileUsed((int)(intptr_t)ud); }

static void SaveFileErase(void *ud)
{
    const int file = (int)(intptr_t)ud;
    if (!g_sram || g_sram_size < 0x2000 || file < 0 || file >= kSaveFiles) return;
    /* Exactly what a never-used file holds: $0000, then $FF to the end. */
    for (int c = 0; c < 3; c++) {
        uint8_t *b = g_sram + kSaveCopies[c] + file * kSaveBlock;
        memset(b, 0xFF, kSaveBlock);
        b[0] = b[1] = 0;
    }
    const int ok = RtlWriteSram();
    fprintf(stderr, "[ffmq_settings] erased save file %d (%s)\n", file + 1, ok ? "written" : "WRITE FAILED");
}

/* Every save-state slot and the quick slot, with their thumbnails. */
static int SaveStatesNone(void *ud)
{
    (void)ud;
    char path[1100];
    for (int slot = 0; slot <= SNES_SAVESTATE_QUICK_SLOT; slot++) {
        RtlSaveSlotPath(slot, path, sizeof path);
        FILE *f = path[0] ? fopen(path, "rb") : NULL;
        if (f) { fclose(f); return 0; }
    }
    return 1;
}

static void SaveStatesErase(void *ud)
{
    (void)ud;
    char path[1100], thumb[1110];
    int n = 0;
    for (int slot = 0; slot <= SNES_SAVESTATE_QUICK_SLOT; slot++) {
        RtlSaveSlotPath(slot, path, sizeof path);
        if (!path[0]) continue;
        if (!remove(path)) n++;
        snprintf(thumb, sizeof thumb, "%s.thumb", path);
        remove(thumb);
    }
    fprintf(stderr, "[ffmq_settings] deleted %d save states\n", n);
}

static void AddSaveRows(void)
{
    static const char *const kErase[kSaveFiles] = {
        "ERASE SAVE FILE 1", "ERASE SAVE FILE 2", "ERASE SAVE FILE 3"};
    SnesSettingItem it;
    memset(&it, 0, sizeof it);
    it.kind = kSnesSetting_Header;
    it.label = "SAVES";
    snes_settings_menu_add(&it);
    for (int i = 0; i < kSaveFiles; i++) {
        memset(&it, 0, sizeof it);
        it.kind = kSnesSetting_Action;
        it.label = kErase[i];
        it.action = SaveFileErase;
        it.ud = (void *)(intptr_t)i;
        it.confirm = 1;
        it.dimmed = SaveFileEmpty;
        it.help = "DELETES THIS IN-GAME SAVE FILE FOR GOOD. PRESS A TWICE. DIMMED: ALREADY EMPTY.";
        snes_settings_menu_add(&it);
    }
    memset(&it, 0, sizeof it);
    it.kind = kSnesSetting_Action;
    it.label = "DELETE ALL SAVE STATES";
    it.action = SaveStatesErase;
    it.confirm = 1;
    it.dimmed = SaveStatesNone;
    it.help = "DELETES EVERY SAVE STATE (THE F1-F10 SLOTS AND QUICK SAVE). IN-GAME SAVE FILES STAY. PRESS A TWICE.";
    snes_settings_menu_add(&it);
}

/* ---- VIEW: world zoom out (src/ffmq_widescreen.c) ------------------------ */

static const char *const kZoomNames[3] = {"OFF", "1.25X", "1.5X"};
static const int kZoomPercent[3] = {100, 125, 150};

static int ZoomGet(void *ud)
{
    (void)ud;
    const int z = FfmqWideZoom();
    return z == 150 ? 2 : z == 125 ? 1 : 0;
}

static void ZoomSet(void *ud, int value)
{
    (void)ud;
    FfmqWideSetZoom(kZoomPercent[value < 0 ? 0 : value > 2 ? 2 : value]);
    FfmqWideSaveSettings();
}

static int ZoomDimmed(void *ud)
{
    (void)ud;
    return !g_config.widescreen;
}

static void AddViewRows(void)
{
    SnesSettingItem it;
    memset(&it, 0, sizeof it);
    it.kind = kSnesSetting_Header;
    it.label = "VIEW";
    snes_settings_menu_add(&it);
    memset(&it, 0, sizeof it);
    it.kind = kSnesSetting_Choice;
    it.label = "WORLD ZOOM OUT";
    it.get = ZoomGet;
    it.set = ZoomSet;
    it.choices = kZoomNames;
    it.count = 3;
    it.dimmed = ZoomDimmed;
    it.help = "SHOWS MORE OF THE MAP AROUND YOU IN TOWNS, DUNGEONS AND ON THE WORLD MAP. "
              "NEEDS WIDESCREEN. MENUS AND BATTLES STAY THEIR NORMAL SIZE.";
    snes_settings_menu_add(&it);
}

/* ---- jukebox ---------------------------------------------------------------
 * The game polls a sound mailbox every frame ($00:9273, D = $0500): a song id
 * in $0500 ($FF = empty) is sent to the sound driver ($0D:8004 command 01),
 * which keeps the playing song in $0605. Picking a song here puts its id in
 * the mailbox, so it starts when the menu closes and the game runs again,
 * through the game's own path: a music pack's track if one is installed
 * (src/ffmq_qol.c), the original SPC song otherwise. It plays until the game
 * changes the music itself (a new area, a battle). Song ids and names as in
 * docs/MUSIC.md. */
static const char *const kSongNames[] = {
    "BATTLE 1", "BATTLE 2", "BATTLE 3", "VICTORY", "WORLD MAP", "FOSSIL LABYRINTH",
    "ICE DUNGEON", "LAVA DOME", "PAZUZU'S TOWER", "WATERFALL AND DUNGEONS", "MIDDLE TOWER",
    "DOOM CASTLE", "FOREST", "PHOEBE'S CUTSCENE", "FORESTA", "FORESTA (2)", "FAERIA TOWN",
    "WINDARIA TOWN", "ROCK 'N' ROLL", "ROCK THEME", "PARTY MEMBER JOINS", "PARTY DEFEATED",
    "HURRY UP", "TITLE SCREEN", "ENDING", "CRYSTAL RESTORED",
};
enum { kSongCount = sizeof kSongNames / sizeof kSongNames[0],
       kSongMailbox = 0x0500, kSongPlaying = 0x0605 };

static int JukeboxGet(void *ud)
{
    (void)ud;
    const unsigned pending = g_ram[kSongMailbox], playing = g_ram[kSongPlaying];
    const unsigned song = pending >= 1 && pending <= kSongCount ? pending : playing;
    return song >= 1 && song <= kSongCount ? (int)song - 1 : 0;
}

static void JukeboxSet(void *ud, int value)
{
    (void)ud;
    if (value < 0 || value >= kSongCount) return;
    g_ram[kSongMailbox] = (uint8_t)(value + 1);
}

static void AddMusicRows(void)
{
    SnesSettingItem it;
    memset(&it, 0, sizeof it);
    it.kind = kSnesSetting_Header;
    it.label = "MUSIC";
    snes_settings_menu_add(&it);
    memset(&it, 0, sizeof it);
    it.kind = kSnesSetting_Choice;
    it.label = "JUKEBOX";
    it.get = JukeboxGet;
    it.set = JukeboxSet;
    it.choices = kSongNames;
    it.count = kSongCount;
    it.help = "SHOWS THE SONG THAT IS PLAYING. PICK ANOTHER AND IT PLAYS WHEN YOU CLOSE THIS MENU, "
              "FROM YOUR MUSIC PACK IF ONE IS INSTALLED. IT PLAYS UNTIL THE GAME CHANGES THE MUSIC "
              "(A NEW AREA OR A BATTLE).";
    snes_settings_menu_add(&it);
}
