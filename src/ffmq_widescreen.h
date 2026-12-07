#ifndef FFMQ_WIDESCREEN_H
#define FFMQ_WIDESCREEN_H

struct SnesWidescreenMod;

/* Host hooks (src/main.c). */
void FfmqWidePrepareFrame(int drawable_w, int drawable_h, int *frame_w, int *frame_h);
const struct SnesWidescreenMod *FfmqWideMod(void);
void FfmqWideAfterConfig(void);

/* Draws the field with the widescreen policy (src/game_rtl.c). */
void FfmqWideDrawPpuFrame(void);

#endif
