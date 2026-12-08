/* Optional fixes and gameplay settings: the packages under
 * mods/preloaded/packages/ffmq.* (the launcher's Mods page). Every feature
 * is off by default, and off means the stock game: hooks stay disarmed and
 * the ROM image is the verified dump.
 *
 * Code changes are mod_hooks (recomp/bank02.cfg, below the generated block,
 * each pinned with expect_bytes), so they hold in compiled code and in the
 * interpreter alike. Data changes are made to the loaded ROM image at
 * activation and undone by the reset callback, which runs before any plugin
 * on every launch; the game reads those tables through the cartridge
 * buffer, so compiled and interpreted code both see the change.
 *
 * ffmq.fixes / life_undead
 *   $02:9209 is the player's Life spell on a monster. In the USA release it
 *   kills every lower-level monster that is not undead; the Japanese and
 *   European releases kill the undead instead. The hook at $02:923D makes
 *   it kill undead (Zombie-weak) monsters and do nothing to the living.
 *
 * ffmq.fixes / silence
 *   $02:9CB6 applies an attack's statuses. Each one loads its bit before
 *   JSR $9DE4 (TSB on the target's status) except Silence, whose A is 0 at
 *   $02:9CE8 (1.0: $9CD4), so Muffle and Silence Song never land. The blocking ("X is
 *   silenced.", the field magic menu) and the cures already exist.
 *
 * ffmq.fixes / pazuzu_floor6
 *   Pazuzu's tower warp ($03:FC6B; 1.0 $FCBC) picks a random candidate floor and sets
 *   its flag ($40-$45) with event opcode 23 ($00:AEA2). The hook keeps the
 *   RNG call and makes the flag it sets $45, so he always reappears on 6F.
 *
 * ffmq.gameplay / rewards
 *   $02:8938 totals a won battle's rewards: for each of the five enemy
 *   slots, $04A0 += k * XP byte and $04A2 += k * GP byte (the monster's
 *   $02:C17C level-table bytes, copied to its battler at +$53/+$54). $02:89A8
 *   is the first instruction after that loop, before the "experience" and
 *   "GP" messages read the totals, so scaling them there changes what the
 *   player is told and what is added. 16-bit totals, so they cap at 65535.
 *
 * ffmq.gameplay / difficulty
 *   Scales the monster stat table ($02:C275, 83 records of 14 bytes: HP
 *   word, then attack, defense, speed, magic) at activation. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common_cpu_infra.h"
#include "common_rtl.h"
#include "cpu_state.h"
#include "host_paths.h"
#include "mod_hook.h"
#include "mod_runtime.h"
#include "snes/cart.h"
#include "snes/msu1.h"
#include "snes/snes.h"

extern int snes_frame_counter;

#define kFixes    "ffmq.fixes"
#define kGameplay "ffmq.gameplay"
#define kMusic    "ffmq.music"

enum {
    kLifeHook = 0x02923D, kLifeIneffective = 0x9224, kLifeKills = 0x923F,
    kRewardHook = 0x0289A8,
    kXpTotal = 0x04A0, kGpTotal = 0x04A2,
    kMonsterStats = 0x14275,   /* file offset of $02:C275 */
    kMonsterCount = 83, kMonsterStride = 14,
};

static int OptionInt(const char *pkg, const char *feature, const char *option, int fallback)
{
    char v[32] = "";
    if (!snes_mod_runtime_feature_option_value_c(pkg, feature, option, v, sizeof v) || !v[0])
        return fallback;
    return atoi(v);
}

static void OptionText(const char *pkg, const char *feature, const char *option,
                       char *out, unsigned cap, const char *fallback)
{
    if (!snes_mod_runtime_feature_option_value_c(pkg, feature, option, out, cap) || !out[0])
        snprintf(out, cap, "%s", fallback);
}

/* FFMQ_QOL_LOG=1: a line each time a hook changes something (tests). */
static int Log(void)
{
    static int v = -1;
    if (v < 0) v = getenv("FFMQ_QOL_LOG") ? 1 : 0;
    return v;
}

static void Arm(uint32_t pc24, int on, const char *what)
{
    if (!snes_mod_hook_arm(pc24, on != 0) && on)
        fprintf(stderr, "[ffmq_qol] no mod_hook at $%06X; %s is unavailable in this build\n",
                (unsigned)pc24, what);
}

/* ---- Life on undead ---------------------------------------------------- *
 * The undead are the monsters weak to the Zombie element: battler +$56
 * (monster record byte 12, the weakness byte $02:9B25 tests against the
 * attack's element) bit $08. Skeleton, Red Bone, Skuldier, Zombie, Mummy,
 * Ghost, Spector, Minotaur Zombie, Skullrus Rex and Flamerus Rex carry it,
 * and Cure and Life are Zombie-element attacks. The USA test at $02:923D
 * reads +$2E bit $04 instead, which only Ooze and Beholder have, so a
 * one-byte BNE->BEQ flip would make Life kill those two and nothing else.
 * The hook decides on the Zombie weakness; the level and boss checks
 * before it stay as they are. */
enum { kBattlerDpTable = 0x10F4A, kTargetIndex = 0x8D, kWeakness = 0x56, kZombie = 0x08 };

uint32 FfmqFixLifeUndead(CpuState *cpu, uint32 pc24)
{
    /* The target is battler $048D (D = $0400 here); $02:8F2F maps it to
     * its direct page through the word table at $02:8F4A. */
    const uint8_t *rom = g_snes && g_snes->cart ? g_snes->cart->rom : NULL;
    const unsigned idx = cpu->ram[(cpu->D + kTargetIndex) & 0xFFFF];
    int undead = 0;
    if (rom && idx < 5) {
        const unsigned dp = rom[kBattlerDpTable + idx * 2] | rom[kBattlerDpTable + idx * 2 + 1] << 8;
        undead = (cpu->ram[(dp + kWeakness) & 0xFFFF] & kZombie) != 0;
    }
    if (Log()) fprintf(stderr, "[ffmq_qol] Life on %s monster: %s\n",
                       undead ? "an undead" : "a living", undead ? "destroyed" : "ineffective");
    return (pc24 & 0xFF0000u) | (undead ? kLifeKills : kLifeIneffective);
}

static void ActivateLife(void)
{
    Arm(kLifeHook, 1, "the Life fix");
    fprintf(stderr, "[ffmq_qol] Life fix on: undead die, living monsters are unaffected\n");
}

/* ---- Silence ----------------------------------------------------------- */

enum { kSilenceHook = 0x029CE8, kStatusSilence = 0x01 };   /* Rev 1 (1.0: $02:9CD4) */

uint32 FfmqFixSilence(CpuState *cpu, uint32 pc24)
{
    (void)pc24;
    /* About to JSR $9DF8 (1.0: $9DE4; TSB $21 on the target) with A = 0; m = 1. */
    cpu->A = (cpu->A & 0xFF00) | kStatusSilence;
    if (Log()) fprintf(stderr, "[ffmq_qol] f=%d Silence lands\n", snes_frame_counter);
    return 0;
}

static void ActivateSilence(void)
{
    Arm(kSilenceHook, 1, "the Silence fix");
    fprintf(stderr, "[ffmq_qol] Silence fix on: Muffle and Silence Song can silence\n");
}

/* ---- Pazuzu on 6F ------------------------------------------------------ *
 * $00:AEA9 is the JSL $00:9760 (set game flag A) inside event opcode 23.
 * D = 0 there and $17-$19 is the script pointer, already past the operand,
 * so the six "set floor flag" sites of the warp script are recognised by
 * the pointer they leave behind. Bank 03 has no cfg, so the script bytes
 * are checked at activation instead of by expect_bytes. */
enum { kPazuzuHook = 0x00AEA9, kPazuzuFlag6F = 0x45 };
/* Rev 1 addresses: bank $03 from $ADD0 on is 81 bytes earlier than in 1.0
 * (1.0: $FCE5, $FCF6, $FD07, $FD18, $FD29, $FD3A). */
static const uint16_t kPazuzuSites[6] = { 0xFC94, 0xFCA5, 0xFCB6, 0xFCC7, 0xFCD8, 0xFCE9 };

uint32 FfmqPazuzuFloor6(CpuState *cpu, uint32 pc24)
{
    (void)pc24;
    const uint8_t *ram = cpu->ram;
    const unsigned flag = cpu->A & 0xFF, p = ram[0x17] | ram[0x18] << 8;
    if (ram[0x19] != 0x03 || flag < 0x40 || flag > 0x45) return 0;
    for (int i = 0; i < 6; i++)
        if (p == kPazuzuSites[i]) {
            if (Log()) fprintf(stderr, "[ffmq_qol] f=%d Pazuzu warp: flag $%02X -> $45 (6F)\n",
                               snes_frame_counter, flag);
            cpu->A = (cpu->A & 0xFF00) | kPazuzuFlag6F;
            return 0;
        }
    return 0;
}

static void ActivatePazuzu(void)
{
    static const uint8_t first[5] = { 0x23, 0x40, 0x0A, 0xEC, 0xFC };   /* $03:FC92 (1.0: $FCE3, ... $3D $FD) */
    static const uint8_t last[5]  = { 0x23, 0x45, 0x0A, 0xEC, 0xFC };   /* $03:FCE7 (1.0: $FD38) */
    const uint8_t *rom = g_snes && g_snes->cart ? g_snes->cart->rom : NULL;
    if (!rom || g_snes->cart->romSize < 0x1FCEC ||
        memcmp(rom + 0x1FC92, first, 5) || memcmp(rom + 0x1FCE7, last, 5)) {
        fprintf(stderr, "[ffmq_qol] Pazuzu's warp script is not the expected bytes; floor 6 option off\n");
        return;
    }
    Arm(kPazuzuHook, 1, "Pazuzu on floor 6");
    fprintf(stderr, "[ffmq_qol] Pazuzu always reappears on 6F\n");
}

/* ---- faster battles ---------------------------------------------------- *
 * A battle message lasts ($0E9B & 7) * 60 + 15 frames, $0E9B being the
 * Customize menu's MESSAGE SPEED, unless a button ends it early. Script
 * $03:AEE6 (1.0: $AF37) loads it with event command 0F, whose STA $9E is
 * $00:AFE6 (m = 1, script pointer $17-$19 = $03:AEE9 there; 1.0: $AF3A); the hook clears the speed bits
 * so every message gets the 15-frame minimum. The saved setting is not
 * touched. The damage numbers then hold for 60 frames in $02:ED77
 * (LDA #$3C, then the vblank loop at $ED79, count in A); the hook caps the
 * count at 30. */
enum { kMsgSpeedHook = 0x00AFE6, kMsgSpeedSetting = 0x0E9B, kMsgSpeedScript = 0x03AEE9,
       kDamageHoldHook = 0x02ED79, kDamageHoldFrames = 30 };

static uint32_t ScriptPointer(const CpuState *cpu)
{
    return cpu->ram[0x17] | cpu->ram[0x18] << 8 | (uint32_t)cpu->ram[0x19] << 16;
}

uint32 FfmqBattleMessageSpeed(CpuState *cpu, uint32 pc24)
{
    (void)pc24;
    if (cpu->X == kMsgSpeedSetting && ScriptPointer(cpu) == kMsgSpeedScript)
        cpu->A &= ~0x07u;
    return 0;
}

uint32 FfmqDamageHold(CpuState *cpu, uint32 pc24)
{
    (void)pc24;
    if ((cpu->A & 0xFF) > kDamageHoldFrames)
        cpu->A = (cpu->A & 0xFF00) | kDamageHoldFrames;
    return 0;
}

static void ActivateBattleSpeed(void)
{
    Arm(kMsgSpeedHook, 1, "fast battle messages");
    Arm(kDamageHoldHook, 1, "fast damage numbers");
    fprintf(stderr, "[ffmq_qol] fast battles: messages 15 frames, damage numbers %d\n",
            kDamageHoldFrames);
}

/* ---- weapon switch while walking --------------------------------------- *
 * L and R cycle the weapon through $00:8ACF / $8AF8, reached from the input
 * dispatcher at $00:8966. Both first call the gate at $00:8B57, which in the
 * field refuses while any held button other than L, R or Y is down:
 * LDA $92 ; AND #$BFCF, then the caller's BNE. Walking holds a direction,
 * so the switch only ever worked standing still. The hook, on the SEP #$30
 * after the AND (A still 16-bit, SEP keeps Z), drops the D-pad bits from that
 * test when the press being handled is L or R ($07 bits 4-5). A, B, X,
 * Start and Select still block, and the Y routine that shares the gate is
 * unchanged. The switch itself touches only $1031, the stats and the status
 * bar icon, never the walking sprite. */
enum { kWeaponGateHook = 0x008B65 };

uint32 FfmqWeaponSwapWhileWalking(CpuState *cpu, uint32 pc24)
{
    (void)pc24;
    if (cpu->ram[0x07] & 0x30) {
        cpu->A &= ~0x0F00u;
        cpu->_flag_Z = (cpu->A & 0xFFFF) == 0;
    }
    return 0;
}

/* The walking step ($01:935D) masks L, R and Y in $8E ($01:8B76) until it
 * ends, and with a direction held the next step masks again in the same
 * frame, so the dispatcher never saw an L or R press while walking. Right
 * after the mask, L and R come back on; Y stays masked as in the game. */
enum { kStepMaskHook = 0x019360 };

uint32 FfmqWeaponSwapDuringStep(CpuState *cpu, uint32 pc24)
{
    (void)pc24;
    cpu->ram[0x8E] |= 0x30;
    return 0;
}

static void ActivateWeaponSwap(void)
{
    Arm(kWeaponGateHook, 1, "weapon switch while walking");
    Arm(kStepMaskHook, 1, "weapon switch while walking");
}

/* ---- XP / GP multipliers ----------------------------------------------- */

static int s_xp_mult = 1, s_gp_mult = 1;

static uint16_t Scale16(uint16_t v, int mult)
{
    const uint32_t r = (uint32_t)v * (uint32_t)mult;
    return r > 0xFFFF ? 0xFFFF : (uint16_t)r;
}

uint32 FfmqRewardTotals(CpuState *cpu, uint32 pc24)
{
    (void)pc24;
    uint8_t *ram = cpu->ram;
    const uint16_t xp = (uint16_t)(ram[kXpTotal] | ram[kXpTotal + 1] << 8);
    const uint16_t gp = (uint16_t)(ram[kGpTotal] | ram[kGpTotal + 1] << 8);
    const uint16_t nxp = Scale16(xp, s_xp_mult), ngp = Scale16(gp, s_gp_mult);
    ram[kXpTotal] = (uint8_t)nxp; ram[kXpTotal + 1] = (uint8_t)(nxp >> 8);
    ram[kGpTotal] = (uint8_t)ngp; ram[kGpTotal + 1] = (uint8_t)(ngp >> 8);
    if (Log()) fprintf(stderr, "[ffmq_qol] f=%d rewards XP %u -> %u, GP %u -> %u\n",
                       snes_frame_counter, xp, nxp, gp, ngp);
    return 0;
}

static void ActivateRewards(void)
{
    s_xp_mult = OptionInt(kGameplay, "rewards", "xp", 2);
    s_gp_mult = OptionInt(kGameplay, "rewards", "gp", 2);
    if (s_xp_mult < 0) s_xp_mult = 0;
    if (s_gp_mult < 0) s_gp_mult = 0;
    Arm(kRewardHook, 1, "the XP/GP multiplier");
    fprintf(stderr, "[ffmq_qol] battle rewards: XP x%d, GP x%d\n", s_xp_mult, s_gp_mult);
}

/* ---- difficulty -------------------------------------------------------- */

static uint8_t s_stock_stats[kMonsterCount * kMonsterStride];
static int s_stats_patched;

static uint8_t *Rom(void)
{
    return g_snes && g_snes->cart && g_snes->cart->rom &&
           g_snes->cart->romSize >= kMonsterStats + sizeof s_stock_stats
               ? g_snes->cart->rom : NULL;
}

static unsigned ScaleStat(unsigned v, int pct, unsigned cap)
{
    if (!v) return 0;
    unsigned r = (v * (unsigned)pct + 49) / 100;   /* nearest, halves down */
    if (r < 1) r = 1;
    return r > cap ? cap : r;
}

static void ActivateDifficulty(void)
{
    uint8_t *rom = Rom();
    if (!rom) return;
    char mode[16];
    OptionText(kGameplay, "difficulty", "preset", mode, sizeof mode, "hard");
    /* HP, attack and magic; defense and speed keep their stock values, so
     * turn order and the damage the party deals per hit stay as designed. */
    int hp = 100, atk = 100;
    if (!strcmp(mode, "easy"))        { hp = 60;  atk = 75; }
    else if (!strcmp(mode, "hard"))   { hp = 150; atk = 125; }
    else if (!strcmp(mode, "expert")) { hp = 200; atk = 150; }
    if (hp == 100 && atk == 100) return;
    uint8_t *t = rom + kMonsterStats;
    memcpy(s_stock_stats, t, sizeof s_stock_stats);
    s_stats_patched = 1;
    for (int i = 0; i < kMonsterCount; i++) {
        uint8_t *r = t + i * kMonsterStride;
        const unsigned h = ScaleStat((unsigned)(r[0] | r[1] << 8), hp, 0xFFFF);
        r[0] = (uint8_t)h; r[1] = (uint8_t)(h >> 8);
        r[2] = (uint8_t)ScaleStat(r[2], atk, 0xFF);   /* attack */
        r[5] = (uint8_t)ScaleStat(r[5], atk, 0xFF);   /* magic */
    }
    fprintf(stderr, "[ffmq_qol] difficulty %s: monster HP %d%%, attack/magic %d%%\n", mode, hp, atk);
}

/* ---- no white magic on enemies ----------------------------------------- *
 * Attack-table byte 5 is the target set: $01 one enemy, $02 all enemies,
 * $04 one ally, $08 all allies, $80 open on the enemy side ($10/$20 are the
 * field menu's). The battle target cursor ($00:D727, reading the copy at
 * $04E0 made by $02:8AE0) is the only reader of the enemy bits for these
 * spells; companion AI, monster AI and the effect code never read them
 * (monster Cure/Heal are other actions, 9/10/24). Clearing $83 on the
 * player's Cure, Heal and Life leaves only the party as targets; Exit is
 * unchanged. */
enum { kTargetByte = 0x13C78 + 5, kWhiteFirst = 158, kWhiteCount = 3 };
static uint8_t s_stock_target[kWhiteCount];
static int s_target_patched;

static void ActivateNoWhiteOnEnemies(void)
{
    uint8_t *rom = Rom();
    if (!rom) return;
    for (int i = 0; i < kWhiteCount; i++) {
        uint8_t *b = rom + kTargetByte + (kWhiteFirst + i) * 7;
        s_stock_target[i] = *b;
        *b &= (uint8_t)~0x83;
    }
    s_target_patched = 1;
    fprintf(stderr, "[ffmq_qol] Cure, Heal and Life target the party only\n");
}

/* ---- music replacement (MSU-1 tracks) ---------------------------------- *
 * The sound driver ($0D:8147, called through JSL $0D:8004, D = $0600) takes
 * a song request in $0601 and keeps the playing song in $0605; a request
 * equal to $0605 is ignored. A new song is announced to the SPC at
 * $0D:81FC (STA $2141, A = song id), stored to $0605 at $81FF, and its data
 * is looked up at $8201 (STA $4202: id * 3 into the table at $0D:BDAE).
 *
 * MSU-1 track N is song id N, as in Conn's MSU-1 patch, so existing FFMQ
 * packs work as they are ($15, the party-join jingle, does not loop). When
 * the track exists: $81FC starts it and sends song 0 (silence) to the SPC
 * instead, so sound effects keep playing; $8201 puts the real id back in
 * $0605, so the same-song check and the song saved across the jingle
 * ($0609) still see it. Commands $F0/$F1 (stop, fade) reach $0D:85D5 and
 * stop the track. A song with no track plays on the SPC as usual and stops
 * any track that was playing.
 *
 * What the guest sees depends only on which track files exist, which is
 * read once at activation. The host chip calls skip run-ahead's
 * speculative frames, which are rewound and never heard. In netplay, all
 * players need the same files. */
enum { kMusicStartHook = 0x0D81FC, kMusicKeepHook = 0x0D8201, kMusicCmdHook = 0x0D85D5,
       kSongRequest = 0x01, kSongCurrent = 0x05, kSongIds = 27, kSongJingle = 0x15 };
static uint8_t s_track_present[kSongIds];

static void Msu(uint16_t reg, uint8_t value)
{
    if (!RtlSpeculativeFrame()) msu1_write(reg, value);
}

uint32 FfmqMusicStart(CpuState *cpu, uint32 pc24)
{
    (void)pc24;
    const unsigned song = cpu->A & 0xFF;
    const unsigned request = cpu->ram[(uint16_t)(cpu->D + kSongRequest)];
    /* The hook can run twice for one STA $2141: the APU port write sends the
     * instruction back through the interpreter, whose pre-opcode hook fires
     * again after the first call already set A to 0. Song 0 with a replaced
     * song still in the request byte is that second pass: the track is
     * playing, so leave it alone (stopping it here silenced every pack). */
    if (song == 0 && request && request < kSongIds && s_track_present[request]) return 0;
    if (song && song < kSongIds && s_track_present[song]) {
        Msu(0x2006, 0xFF);                    /* volume */
        Msu(0x2004, (uint8_t)song);
        Msu(0x2005, 0);
        Msu(0x2007, song == kSongJingle ? 0x01 : 0x03);   /* play, repeat */
        cpu->A &= 0xFF00;                     /* the SPC plays song 0 */
        if (Log()) fprintf(stderr, "[ffmq_qol] f=%d music: song $%02X from track file\n",
                           snes_frame_counter, song);
    } else {
        Msu(0x2007, 0x00);
    }
    return 0;
}

uint32 FfmqMusicKeepId(CpuState *cpu, uint32 pc24)
{
    (void)pc24;
    uint8_t *dp = cpu->ram + cpu->D;
    const unsigned song = dp[kSongRequest];
    if ((cpu->A & 0xFF) == 0 && song && song < kSongIds && s_track_present[song])
        dp[kSongCurrent] = (uint8_t)song;
    return 0;
}

uint32 FfmqMusicCommand(CpuState *cpu, uint32 pc24)
{
    (void)pc24;
    const unsigned cmd = cpu->A & 0xFF;
    if (cmd == 0xF0 || cmd == 0xF1) Msu(0x2007, 0x00);
    return 0;
}

static void ActivateMusic(void)
{
    /* A user-chosen SNESRECOMP_MSU1 wins; otherwise the music folder beside
     * the exe, where the chip picks the pack prefix with the most tracks. */
    const char *env = getenv("SNESRECOMP_MSU1");
    char dir[1024] = "";
    if (!env || !*env) {
        if (!snesrecomp_exe_dir_path("music", dir, sizeof dir)) snprintf(dir, sizeof dir, "music");
#ifdef _WIN32
        _putenv_s("SNESRECOMP_MSU1", dir);
#else
        setenv("SNESRECOMP_MSU1", dir, 1);
#endif
    }
    msu1_init();
    int found = 0;
    memset(s_track_present, 0, sizeof s_track_present);
    if (msu1_enabled()) {
        for (int song = 1; song < kSongIds; song++) {
            msu1_write(0x2004, (uint8_t)song);
            msu1_write(0x2005, 0);
            s_track_present[song] = (msu1_read(0x2000) & 0x08) == 0;   /* error bit */
            found += s_track_present[song];
        }
        msu1_write(0x2007, 0);
        msu1_init();                           /* back to a clean chip */
    }
    if (!found) {
        fprintf(stderr, "[ffmq_qol] music: no track files found in %s; original music plays\n",
                dir[0] ? dir : env);
        return;
    }
    Arm(kMusicStartHook, 1, "music replacement");
    Arm(kMusicKeepHook, 1, "music replacement");
    Arm(kMusicCmdHook, 1, "music replacement");
    fprintf(stderr, "[ffmq_qol] music: %d of %d songs replaced from track files\n", found, kSongIds - 1);
}

/* ---- every launch: back to stock before the active plugins run --------- */

static void ResetAll(void)
{
    snes_mod_hook_arm(kLifeHook, false);
    snes_mod_hook_arm(kRewardHook, false);
    snes_mod_hook_arm(kSilenceHook, false);
    snes_mod_hook_arm(kPazuzuHook, false);
    snes_mod_hook_arm(kMsgSpeedHook, false);
    snes_mod_hook_arm(kDamageHoldHook, false);
    snes_mod_hook_arm(kWeaponGateHook, false);
    snes_mod_hook_arm(kStepMaskHook, false);
    snes_mod_hook_arm(kMusicStartHook, false);
    snes_mod_hook_arm(kMusicKeepHook, false);
    snes_mod_hook_arm(kMusicCmdHook, false);
    memset(s_track_present, 0, sizeof s_track_present);
    s_xp_mult = s_gp_mult = 1;
    uint8_t *rom = Rom();
    if (s_stats_patched && rom)
        memcpy(rom + kMonsterStats, s_stock_stats, sizeof s_stock_stats);
    s_stats_patched = 0;
    if (s_target_patched && rom)
        for (int i = 0; i < kWhiteCount; i++)
            rom[kTargetByte + (kWhiteFirst + i) * 7] = s_stock_target[i];
    s_target_patched = 0;
}

SNES_MOD_CONSTRUCTOR(ffmq_qol_register)
{
    snes_mod_register_reset_callback(ResetAll);
    snes_mod_register_activation_plugin("ffmq.fix.life_undead", ActivateLife);
    snes_mod_register_activation_plugin("ffmq.fix.silence", ActivateSilence);
    snes_mod_register_activation_plugin("ffmq.fix.pazuzu_floor6", ActivatePazuzu);
    snes_mod_register_activation_plugin("ffmq.rewards", ActivateRewards);
    snes_mod_register_activation_plugin("ffmq.battle_speed", ActivateBattleSpeed);
    snes_mod_register_activation_plugin("ffmq.weapon_switch_walking", ActivateWeaponSwap);
    snes_mod_register_activation_plugin("ffmq.music", ActivateMusic);
    snes_mod_register_activation_plugin("ffmq.difficulty", ActivateDifficulty);
    snes_mod_register_activation_plugin("ffmq.no_white_on_enemies", ActivateNoWhiteOnEnemies);
}
