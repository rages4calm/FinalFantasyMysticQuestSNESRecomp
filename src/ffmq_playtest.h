#pragma once
/* Playtest diagnostics (B-key marks, map log, interpreter gap log). See ffmq_playtest.c. */
void FfmqPlaytestInitialize(void);
void FfmqPlaytestBeforeFrame(void);
void FfmqPlaytestAfterDraw(void);
