#ifndef FFMQ_WIDESCREEN_H
#define FFMQ_WIDESCREEN_H

struct SnesWidescreenMod;

/* Host hooks (src/main.c). */
void FfmqWidePrepareFrame(int drawable_w, int drawable_h, int *frame_w, int *frame_h);
const struct SnesWidescreenMod *FfmqWideMod(void);
/* src/ffmq_qol.c: nonzero while the game is stalled sending a song to the SPC. */
int FfmqGuestStall(void);
void FfmqWideAfterConfig(void);
#include <stddef.h>
#include <stdint.h>
/* World zoom out, percent: 100 (off), 125 or 150. Saved with widescreen.txt. */
int FfmqWideZoom(void);
void FfmqWideSetZoom(int percent);
int FfmqWideSaveSettings(void);
/* World zoom out: composes the taller frame (draw_frame). */
int FfmqWideDrawFrame(uint8_t *dst, size_t pitch, const uint8_t *field,
                      int frame_w, int frame_h, double alpha);

/* Draws the field with the widescreen policy (src/game_rtl.c). */
void FfmqWideDrawPpuFrame(void);

#endif
