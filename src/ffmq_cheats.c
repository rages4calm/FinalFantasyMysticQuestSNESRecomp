/* ffmq_cheats.c -- the ffmq.cheats package: classic cheats, each off by default.
 *
 * Like Illusion of Gaia's iog.cheats, each one rewrites a few bytes of WRAM at
 * the end of every real frame (snes_mod_register_frame_callback; the framework
 * leaves speculative run-ahead frames out). They change nothing else, so
 * turning one off gives the stock game back from the next frame.
 *
 * WRAM (docs/GAME_FLAGS.md, checked against a real save):
 *   $1000 hero, $1080 companion: 128-byte character records, which are also
 *   the battlers in a fight.
 *     +$14/+$16  HP current / max (16-bit)
 *     +$18-$1A   spell charges left: white, black, wizard
 *     +$1B-$1D   spell charges maximum, same order
 *   $0E84-$0E86  gold (24-bit; the game stops at 99999)
 *
 * RetroAchievements: every feature here turns achievements off for the
 * session (src/ffmq_ra.c, kFfmqRaRules).
 *
 * The in-game settings (src/ffmq_settings.c) switch them mid-session through
 * FfmqCheatsApplySelection: the same flags, read from the selection the
 * player just saved, so a cheat changed in game acts from the next frame. */
#include <stdint.h>
#include <stdlib.h>

#include "ffmq_cheats.h"

#include "common_cpu_infra.h"
#include "mod_runtime.h"
#include "snes/snes.h"

#define kCheats "ffmq.cheats"

enum {
    kHero = 0x1000, kCompanion = 0x1080,
    kHp = 0x14, kHpMax = 0x16, kCharges = 0x18, kChargesMax = 0x1B,
    kGold = 0x0E84,
    kHpCap = 9999, kChargeCap = 99, kGoldCap = 99999,
};

static int s_hp, s_charges;
static uint32_t s_min_gold;   /* 0 = off */

static uint8_t *Ram(void) { return g_snes ? g_snes->ram : NULL; }
static unsigned Rd16(const uint8_t *r, unsigned a) { return r[a] | r[a + 1] << 8; }

/* Leaves a record alone unless it looks like a live character: a max HP the
 * game could have made, and HP above zero (a knockout already under way is
 * not undone, so a single lethal hit can still end a fight). */
static void RefillHp(uint8_t *r, unsigned rec)
{
    unsigned hp = Rd16(r, rec + kHp), max = Rd16(r, rec + kHpMax);
    if (max == 0 || max > kHpCap || hp == 0 || hp >= max)
        return;
    r[rec + kHp] = (uint8_t)max;
    r[rec + kHp + 1] = (uint8_t)(max >> 8);
}

static void RefillCharges(uint8_t *r, unsigned rec)
{
    for (unsigned i = 0; i < 3; i++) {
        uint8_t max = r[rec + kChargesMax + i];
        if (max <= kChargeCap && r[rec + kCharges + i] < max)
            r[rec + kCharges + i] = max;
    }
}

static void CheatsFrame(void)
{
    uint8_t *r = Ram();
    if (!r || !(s_hp || s_charges || s_min_gold))
        return;
    if (s_hp) {
        RefillHp(r, kHero);
        RefillHp(r, kCompanion);
    }
    if (s_charges) {
        RefillCharges(r, kHero);
        RefillCharges(r, kCompanion);
    }
    if (s_min_gold) {
        uint32_t gold = r[kGold] | r[kGold + 1] << 8 | (uint32_t)r[kGold + 2] << 16;
        if (gold < s_min_gold) {
            r[kGold] = (uint8_t)s_min_gold;
            r[kGold + 1] = (uint8_t)(s_min_gold >> 8);
            r[kGold + 2] = (uint8_t)(s_min_gold >> 16);
        }
    }
}

static int OptionInt(const char *feature, const char *option, int fallback)
{
    char v[32] = "";
    if (!snes_mod_runtime_feature_option_value_c(kCheats, feature, option, v, sizeof v) || !v[0])
        return fallback;
    return atoi(v);
}

static void ActivateHp(void)      { s_hp = 1;      snes_mod_register_frame_callback(CheatsFrame); }
static void ActivateCharges(void) { s_charges = 1; snes_mod_register_frame_callback(CheatsFrame); }

static void ActivateGold(void)
{
    int v = OptionInt("gold", "amount", 50000);
    s_min_gold = v < 1 ? 1 : v > kGoldCap ? kGoldCap : (uint32_t)v;
    snes_mod_register_frame_callback(CheatsFrame);
}

/* Every launch and every change of selection: all off, then the active
 * plugins switch their own cheat back on. The frame callback stays
 * registered and does nothing while everything is off. */
static void ResetCheats(void)
{
    s_hp = s_charges = 0;
    s_min_gold = 0;
}

/* Mid-session: every cheat from the CURRENT selection (state.toml as the
 * settings menu just wrote it), not from the plan this launch started with.
 * Nothing else in the session changes, which is what makes this safe live:
 * the frame callback reads these three values and nothing more. */
void FfmqCheatsApplySelection(void)
{
    s_hp = snes_mod_runtime_feature_enabled_c(kCheats, "hp") > 0;
    s_charges = snes_mod_runtime_feature_enabled_c(kCheats, "charges") > 0;
    s_min_gold = 0;
    if (snes_mod_runtime_feature_enabled_c(kCheats, "gold") > 0) {
        int v = OptionInt("gold", "amount", 50000);
        s_min_gold = v < 1 ? 1 : v > kGoldCap ? kGoldCap : (uint32_t)v;
    }
    if (s_hp || s_charges || s_min_gold)
        snes_mod_register_frame_callback(CheatsFrame);   /* once; a repeat is a no-op */
}

SNES_MOD_CONSTRUCTOR(ffmq_cheats_register)
{
    snes_mod_register_reset_callback(ResetCheats);
    snes_mod_register_activation_plugin("ffmq.cheat.hp", ActivateHp);
    snes_mod_register_activation_plugin("ffmq.cheat.charges", ActivateCharges);
    snes_mod_register_activation_plugin("ffmq.cheat.gold", ActivateGold);
}
