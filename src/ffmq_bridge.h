#ifndef FFMQ_BRIDGE_H
#define FFMQ_BRIDGE_H

/* Oracle-to-port state bridge; see ffmq_bridge.c. Both are no-ops unless
 * FFMQ_BRIDGE names a snapshot. */
void FfmqBridgeInitialize(void);
void FfmqBridgeBeforeFrame(void);

#endif
