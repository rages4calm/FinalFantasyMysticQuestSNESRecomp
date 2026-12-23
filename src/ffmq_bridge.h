#ifndef FFMQ_BRIDGE_H
#define FFMQ_BRIDGE_H

/* Oracle-to-port state bridge; see ffmq_bridge.c. Both are no-ops unless
 * FFMQ_BRIDGE names a snapshot. */
void FfmqBridgeInitialize(void);
void FfmqBridgeBeforeFrame(void);

/* Case-blind string compare: each system names it differently. */
#ifdef _WIN32
#include <string.h>
#define FfmqStrCaseCmp _stricmp
#else
#include <strings.h>
#define FfmqStrCaseCmp strcasecmp
#endif

#include <stdbool.h>
#include <stdint.h>
/* Under FFMQ_POLLS: the pad the game's next read gets. False otherwise. */
bool FfmqBridgePollNext(uint16_t *pad);

#endif
