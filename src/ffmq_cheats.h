/* The ffmq.cheats package (src/ffmq_cheats.c). */
#ifndef FFMQ_CHEATS_H
#define FFMQ_CHEATS_H

/* Re-read every cheat (on/off, the gold amount) from the mod runtime's
 * current selection and act on it from the next frame. For the in-game
 * settings; launches go through the activation plugins as before. */
void FfmqCheatsApplySelection(void);

#endif
