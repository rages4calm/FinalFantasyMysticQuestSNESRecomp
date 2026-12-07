/*
 * RetroAchievements for Final Fantasy Mystic Quest: what turns it off.
 *
 * The framework (snesrecomp runner/src/achievements) runs the rcheevos client
 * in Casual (softcore) only, for the USA Rev 1 ROM (RetroAchievements game
 * 909). The set was written for the stock game, so a session with a mod
 * feature that changes the game's rules is not that game: RetroAchievements
 * is turned off for the whole session, with one plain line saying why.
 *
 * The decision is made once per launch, when the mods are activated (before
 * the first frame and before the set is even requested). The table that
 * decides is kFfmqRaRules in src/ffmq_ra.c.
 */
#ifndef FFMQ_RA_H
#define FFMQ_RA_H

#include <stddef.h>

/* One row of the table: a mod feature, and whether it turns
 * RetroAchievements off. `reason` is shown after "RetroAchievements off: "
 * on screen, which has room for about 40 characters of it. */
typedef struct FfmqRaRule {
    const char *package, *feature;
    int blocks;
    const char *reason;
} FfmqRaRule;

/* One enabled feature, as the mod runtime reports it. */
typedef struct FfmqRaFeature {
    const char *package, *feature;
} FfmqRaFeature;

extern const FfmqRaRule kFfmqRaRules[];

/* The reason RetroAchievements must be off for a session with these features
 * enabled, or NULL when it may stay on. A table row that blocks wins; an
 * enabled feature the table does not list blocks too (nobody has decided it
 * is harmless), with its reason written into `scratch`. */
const char *FfmqRaBlockReason(const FfmqRaFeature *enabled, int count,
                              char *scratch, size_t cap);

#endif
