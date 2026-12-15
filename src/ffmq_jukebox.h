/* The music player (src/ffmq_jukebox.c): a screen that lists the
 * soundtrack and plays it, opened from the settings menu. */
#ifndef FFMQ_JUKEBOX_H
#define FFMQ_JUKEBOX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Song ids 1..26 (docs/MUSIC.md); entry i is song i + 1. */
enum { kFfmqSongCount = 26 };
extern const char *const g_ffmq_song_names[kFfmqSongCount];

/* The settings menu's MUSIC PLAYER row: opens the player on the next frame. */
void FfmqJukeboxRequestOpen(void);
bool FfmqJukeboxIsOpen(void);

/* RtlGameInfo.frame_begin: the player's input, song changes and close. */
bool FfmqJukeboxFrameBegin(uint32_t *inputs);

/* The host's draw_frame: the widescreen compositor, then the player on top
 * while it is open. */
int FfmqDrawFrame(uint8_t *dst, size_t pitch, const uint8_t *field,
                  int frame_w, int frame_h, double alpha);

#endif
