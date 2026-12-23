/* ffmq_ra.c -- see ffmq_ra.h. */

#include "ffmq_ra.h"

#include <stdio.h>
#include <string.h>

#include "mod_runtime.h"
#include "snes_ra.h"

/* ==== THE TABLE ============================================================
 * Every mod feature this port ships, and whether it turns RetroAchievements
 * off. To change a decision, flip `blocks` (1 = off while the feature is on,
 * 0 = allowed). A new feature MUST get a row: any enabled feature that is not
 * listed here turns RetroAchievements off, and so does any mod package that
 * is not this port's own. The reason is shown on screen after
 * "RetroAchievements off: " (keep it under about 40 characters) and in
 * docs/RETROACHIEVEMENTS.md, which lists this table for players.
 *
 * Blocked: anything that changes the game's rules -- what battles give, how
 * strong monsters are, how spells and statuses work, where Pazuzu goes.
 * Allowed: anything that changes only how the stock game is presented --
 * battle message timing, the music, the widescreen picture. */
const FfmqRaRule kFfmqRaRules[] = {
    /* package         feature                blocks  reason */
    {"ffmq.gameplay", "rewards",              1, "Battle rewards is on"},
    {"ffmq.gameplay", "difficulty",           1, "Difficulty is on"},
    {"ffmq.gameplay", "enemy_hp",             1, "Enemy HP is on"},
    {"ffmq.gameplay", "no_white_on_enemies",  1, "No white magic on enemies is on"},
    {"ffmq.gameplay", "battle_speed",         0, NULL},   /* message timing only */
    {"ffmq.gameplay", "weapon_switch_walking", 0, NULL},  /* controls only: the same switch, also while walking */
    {"ffmq.gameplay", "smart_allies",         0, NULL},   /* the same spells a player could pick on manual control */
    {"ffmq.gameplay", "smooth_songs",         0, NULL},   /* presentation only: the same frames run */
    {"ffmq.fixes",    "life_undead",          1, "Life kills undead is on"},
    {"ffmq.fixes",    "silence",              1, "Silence works is on"},
    {"ffmq.fixes",    "pazuzu_floor6",        1, "Pazuzu stays on floor 6 is on"},
    {"ffmq.fixes",    "companion_gear",       0, NULL},   /* what saving and reloading already gives */
    {"ffmq.cheats",   "hp",                   1, "A cheat is on"},
    {"ffmq.cheats",   "charges",              1, "A cheat is on"},
    {"ffmq.cheats",   "gold",                 1, "A cheat is on"},
    {"ffmq.music",    "tracks",               0, NULL},   /* MSU-1 music only */
    {"ffmq",          "widescreen",           0, NULL},   /* the picture only */
    /* The engine's own developer package (hidden from players unless the
     * build exposes it): records which code ran, changes nothing. */
    {"snesrecomp.diagnostics.coverage", "capture", 0, NULL},
    {NULL, NULL, 0, NULL},
};
/* ========================================================================= */

static const FfmqRaRule *FindRule(const char *package, const char *feature)
{
    for (const FfmqRaRule *r = kFfmqRaRules; r->package; r++)
        if (!strcmp(r->package, package) && !strcmp(r->feature, feature))
            return r;
    return NULL;
}

static int IsEnabled(const FfmqRaFeature *enabled, int count, const FfmqRaRule *r)
{
    for (int i = 0; i < count; i++)
        if (!strcmp(enabled[i].package, r->package) && !strcmp(enabled[i].feature, r->feature))
            return 1;
    return 0;
}

const char *FfmqRaBlockReason(const FfmqRaFeature *enabled, int count,
                              char *scratch, size_t cap)
{
    if (!enabled || count <= 0)
        return NULL;
    /* Table order, so the same selection always gives the same line. */
    for (const FfmqRaRule *r = kFfmqRaRules; r->package; r++)
        if (r->blocks && IsEnabled(enabled, count, r))
            return r->reason ? r->reason : "a mod that changes the game is on";
    for (int i = 0; i < count; i++) {
        if (!enabled[i].package || !enabled[i].feature || FindRule(enabled[i].package, enabled[i].feature))
            continue;
        if (!scratch || cap == 0)
            return "a mod that changes the game is on";
        snprintf(scratch, cap, "the mod %s/%s is on", enabled[i].package, enabled[i].feature);
        return scratch;
    }
    return NULL;
}

/* ---- the session ---------------------------------------------------------
 * Run with the mod reset callbacks: on every activation, after the player's
 * selection is committed and before the first frame (and so before the host
 * asks RetroAchievements for the set). */
enum { kMaxRows = 32, kMaxEnabled = 96 };
static SnesModPkgRow s_rows[kMaxRows];
static char s_reason[128];

static void FfmqRaDecide(void)
{
    FfmqRaFeature on[kMaxEnabled];
    int n = 0, overflow = 0;
    /* The table's own features, asked the way their plugins are chosen. */
    for (const FfmqRaRule *r = kFfmqRaRules; r->package; r++)
        if (snes_mod_runtime_feature_enabled_c(r->package, r->feature) > 0)
            on[n++] = (FfmqRaFeature){r->package, r->feature};
    /* Everything else that is on: another package, or a feature with no row. */
    const int rows = snes_mod_runtime_plan_rows_c(s_rows, kMaxRows);
    for (int i = 0; i < rows && !overflow; i++) {
        char *f = s_rows[i].features;   /* "a,b,c": split in place */
        while (*f) {
            char *comma = strchr(f, ',');
            if (comma) *comma = 0;
            if (*f) {
                if (n == kMaxEnabled) { overflow = 1; break; }
                on[n++] = (FfmqRaFeature){s_rows[i].id, f};
            }
            if (!comma) break;
            f = comma + 1;
        }
    }
    const char *why = FfmqRaBlockReason(on, n, s_reason, sizeof s_reason);
    if (!why && (overflow || rows >= kMaxRows))
        why = "too many mods are on to check";
#if !defined(SNESRECOMP_DISABLE_RETROACHIEVEMENTS)   /* a build without it has nothing to turn off */
    if (why)
        fprintf(stderr, "[ffmq_ra] RetroAchievements off for this session: %s\n", why);
#endif
    SnesRa_SetBlocked(why);   /* NULL: nothing blocks this launch */
}

SNES_MOD_CONSTRUCTOR(ffmq_ra_register)
{
    snes_mod_register_reset_callback(FfmqRaDecide);
    /* The User-Agent's product name: FinalFantasyMysticQuestRecomp/<VERSION> (<OS>). */
    SnesRa_SetClientName("FinalFantasyMysticQuestRecomp");
}
