#ifndef FFMQ_RUN_H
#define FFMQ_RUN_H

void FfmqRunInitialize(void);
void FfmqRunBeforeFrame(void);
/* The run button's name ("Y", "OFF", ...), for the playtest log. */
const char *FfmqRunButtonName(void);

#endif
