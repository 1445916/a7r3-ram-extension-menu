#ifndef A7R3_AI_BRIDGE_H
#define A7R3_AI_BRIDGE_H

/* Background TCP AI offload server (port 19556) inside im.elf:
 * streams 160x106 I420 Live-View frames to PC/phone hub and applies
 * RES1 touch-focus moves when armed and unobstructed. */
int  a7r3_ai_bridge_install(void);
void a7r3_ai_bridge_remove(void);

#endif /* A7R3_AI_BRIDGE_H */
