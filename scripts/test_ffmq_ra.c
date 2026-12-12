/* ROM-free fixture for the RetroAchievements blocks, plus the ROM hash check.
 *
 * "decision" and "session" include the ACTUAL src/ffmq_ra.c (the table, the
 * decision, the activation-time check); the mod runtime and the RA client are
 * stubs, and SnesRa_SetBlocked calls are recorded. Nothing reaches the network.
 *
 * "hash <rom>" (built with -DFFMQ_RA_TEST_HASH and the vendored rcheevos)
 * prints rcheevos' own SNES hash of a ROM file, the identification the game's
 * client sends to RetroAchievements. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef FFMQ_RA_TEST_HASH
#include "rc_consoles.h"
#include "rc_hash.h"

int main(int argc, char **argv)
{
    if (argc < 3 || strcmp(argv[1], "hash")) {
        fprintf(stderr, "usage: hash <rom>\n");
        return 2;
    }
    FILE *f = fopen(argv[2], "rb");
    if (!f) { fprintf(stderr, "cannot open %s\n", argv[2]); return 2; }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *rom = size > 0 ? malloc((size_t)size) : NULL;
    int ok = rom && fread(rom, 1, (size_t)size, f) == (size_t)size;
    fclose(f);
    char hash[33] = "";
    /* The same call snes_ra.c makes in SnesRa_LoadGameFromFile. */
    ok = ok && rc_hash_generate_from_buffer(hash, RC_CONSOLE_SUPER_NINTENDO, rom, (size_t)size);
    free(rom);
    if (!ok) { fprintf(stderr, "no hash\n"); return 1; }
    printf("%s\n", hash);
    return 0;
}

#else
#include "ffmq_ra.c"

static unsigned assertions, block_calls;
static const char *blocked;
static const char *client_name;
static SNESModActivationCallback reset_cb;
#define CHECK(v) do { assertions++; if (!(v)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #v); exit(1); } } while (0)

/* ---- stubs: the mod runtime's view of the player's selection ---- */
static FfmqRaFeature s_on[16];
static int s_on_count;
static int s_row_count_override = -1;

int snes_mod_runtime_feature_enabled_c(const char *p, const char *f)
{
    for (int i = 0; i < s_on_count; i++)
        if (!strcmp(s_on[i].package, p) && !strcmp(s_on[i].feature, f)) return 1;
    return 0;
}

/* One row per package with at least one enabled feature, like the runtime. */
int snes_mod_runtime_plan_rows_c(SnesModPkgRow *out, int max)
{
    int n = 0;
    for (int i = 0; i < s_on_count; i++) {
        int row = -1;
        for (int j = 0; j < n; j++)
            if (!strcmp(out[j].id, s_on[i].package)) row = j;
        if (row < 0) {
            if (n >= max) break;
            row = n++;
            memset(&out[row], 0, sizeof out[row]);
            snprintf(out[row].id, sizeof out[row].id, "%s", s_on[i].package);
        }
        size_t len = strlen(out[row].features);
        snprintf(out[row].features + len, sizeof out[row].features - len, "%s%s",
                 len ? "," : "", s_on[i].feature);
    }
    return s_row_count_override >= 0 ? s_row_count_override : n;
}

int snes_mod_register_reset_callback(SNESModActivationCallback cb) { reset_cb = cb; return 1; }
void SnesRa_SetBlocked(const char *why) { blocked = why; block_calls++; }
void SnesRa_SetClientName(const char *name) { client_name = name; }

static void select_(int n, ...);
#include <stdarg.h>
static void select_(int n, ...)
{
    va_list ap;
    va_start(ap, n);
    s_on_count = 0;
    for (int i = 0; i < n; i++) {
        s_on[s_on_count].package = va_arg(ap, const char *);
        s_on[s_on_count].feature = va_arg(ap, const char *);
        s_on_count++;
    }
    va_end(ap);
    s_row_count_override = -1;
}

static int is(const char *a, const char *b) { return a && b && !strcmp(a, b); }

static const char *decide(void)
{
    blocked = (const char *)1;   /* must be overwritten */
    block_calls = 0;
    reset_cb();
    CHECK(block_calls == 1);
    return blocked;
}

int main(int argc, char **argv)
{
    const char *which = argc > 1 ? argv[1] : "";
    char buf[128];
    if (!strcmp(which, "decision")) {
        /* The pure decision. Nothing on: allowed. */
        CHECK(FfmqRaBlockReason(NULL, 0, buf, sizeof buf) == NULL);
        /* Each blocking row blocks with its own line; each allowed row does not. */
        int blocking = 0, allowed = 0;
        for (const FfmqRaRule *r = kFfmqRaRules; r->package; r++) {
            FfmqRaFeature one = {r->package, r->feature};
            const char *why = FfmqRaBlockReason(&one, 1, buf, sizeof buf);
            if (r->blocks) {
                CHECK(why && r->reason && is(why, r->reason));
                CHECK(strlen("RetroAchievements off: ") + strlen(why) <= 63);   /* one OSD line */
                blocking++;
            } else {
                CHECK(why == NULL);
                allowed++;
            }
        }
        CHECK(blocking == 9 && allowed == 8);
        /* The default table, row by row. */
        FfmqRaFeature f;
#define BLOCKS(p, ft) (f = (FfmqRaFeature){p, ft}, FfmqRaBlockReason(&f, 1, buf, sizeof buf) != NULL)
        CHECK(BLOCKS("ffmq.gameplay", "rewards"));
        CHECK(BLOCKS("ffmq.gameplay", "difficulty"));
        CHECK(BLOCKS("ffmq.gameplay", "no_white_on_enemies"));
        CHECK(!BLOCKS("ffmq.gameplay", "battle_speed"));
        CHECK(!BLOCKS("ffmq.gameplay", "weapon_switch_walking"));
        CHECK(!BLOCKS("ffmq.gameplay", "smart_allies"));
        CHECK(!BLOCKS("ffmq.gameplay", "smooth_songs"));
        CHECK(!BLOCKS("ffmq.fixes", "companion_gear"));
        CHECK(BLOCKS("ffmq.fixes", "life_undead"));
        CHECK(BLOCKS("ffmq.fixes", "silence"));
        CHECK(BLOCKS("ffmq.fixes", "pazuzu_floor6"));
        CHECK(BLOCKS("ffmq.cheats", "hp"));
        CHECK(BLOCKS("ffmq.cheats", "charges"));
        CHECK(BLOCKS("ffmq.cheats", "gold"));
        CHECK(!BLOCKS("ffmq.music", "tracks"));
        CHECK(!BLOCKS("ffmq", "widescreen"));
        CHECK(!BLOCKS("snesrecomp.diagnostics.coverage", "capture"));
        /* Unlisted: another package, or a new feature of ours. */
        CHECK(BLOCKS("someone.cheats", "infinite_hp"));
        CHECK(is(buf, "the mod someone.cheats/infinite_hp is on"));
        CHECK(BLOCKS("ffmq.gameplay", "new_feature"));
        /* Allowed features together stay allowed; one blocker among them blocks. */
        FfmqRaFeature mix[3] = {{"ffmq.music", "tracks"}, {"ffmq.gameplay", "battle_speed"}, {"ffmq", "widescreen"}};
        CHECK(FfmqRaBlockReason(mix, 3, buf, sizeof buf) == NULL);
        mix[2] = (FfmqRaFeature){"ffmq.fixes", "silence"};
        CHECK(is(FfmqRaBlockReason(mix, 3, buf, sizeof buf), "Silence works is on"));
        /* Table order decides which line is shown. */
        FfmqRaFeature two[2] = {{"ffmq.fixes", "pazuzu_floor6"}, {"ffmq.gameplay", "rewards"}};
        CHECK(is(FfmqRaBlockReason(two, 2, buf, sizeof buf), "Battle rewards is on"));
        /* No scratch buffer: still a reason. */
        f = (FfmqRaFeature){"x", "y"};
        CHECK(FfmqRaBlockReason(&f, 1, NULL, 0) != NULL);
    } else if (!strcmp(which, "session")) {
        /* The activation-time check, through the (stubbed) mod runtime. */
        ffmq_ra_register();
        CHECK(reset_cb != NULL);
        CHECK(is(client_name, "FinalFantasyMysticQuestRecomp"));
        select_(0);
        CHECK(decide() == NULL);   /* stock game: cleared, not blocked */
        select_(1, "ffmq.gameplay", "difficulty");
        CHECK(is(decide(), "Difficulty is on"));
        select_(2, "ffmq.music", "tracks", "ffmq.gameplay", "battle_speed");
        CHECK(decide() == NULL);
        select_(2, "ffmq.music", "tracks", "ffmq.fixes", "life_undead");
        CHECK(is(decide(), "Life kills undead is on"));
        select_(1, "other.pkg", "thing");
        CHECK(is(decide(), "the mod other.pkg/thing is on"));
        /* Every launch decides again: off, then on. */
        select_(0);
        CHECK(decide() == NULL);
        /* The runtime's row list could be full: refuse to guess. */
        select_(1, "ffmq.music", "tracks");
        s_row_count_override = kMaxRows;
        CHECK(decide() != NULL);
    } else {
        fprintf(stderr, "unknown case %s\n", which);
        return 2;
    }
    printf("PASS %u\n", assertions);
    return 0;
}
#endif
