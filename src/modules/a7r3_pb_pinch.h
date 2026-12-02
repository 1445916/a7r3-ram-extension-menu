#ifndef A7R3_PB_PINCH_H
#define A7R3_PB_PINCH_H

/* Pure-RAM two-finger magnification for still playback.
 *
 * This module ports the discrete pinch recognizer of a7r3-full-touch V17
 * (touch-core/src/pinch.c, GPL-3.0, see CREDITS.md) and synthesizes the native
 * ViewZoomPb wheel step events that the stock firmware already understands.
 *
 * It owns no canvas, patches no .text, allocates no heap and writes no flash:
 *  - touch samples are copied out of the OSAL touch queue as they pass through
 *    the stock handler (see a7r3_input_set_tp_sample_cb)
 *  - a step is only dispatched after the worker re-proves the still-playback
 *    state, the top view identity and the drained GUI queue
 *  - single-finger panning and double-tap zoom stay entirely native
 */

int  a7r3_pb_pinch_install(void);
void a7r3_pb_pinch_remove(void);

/* Resolve the two native bases once, from the boot-time worker path, so that
 * turning the menu toggle on later only touches already validated memory. */
void a7r3_pb_pinch_prime(void);

void a7r3_pb_pinch_set_enabled(int enable);
int  a7r3_pb_pinch_get_enabled(void);

/* Worker-thread tick: drain queued touch samples, re-prove the view state and
 * dispatch at most one magnification step. `menu_open` suppresses the feature
 * while the add-on menu owns the screen. */
void a7r3_pb_pinch_tick(int menu_open);

/* Read-only check used by the menu to enable/disable the toggle. */
int  a7r3_pb_pinch_ready(void);

/* Counters for the worker log line. Returns 1 only when a counter changed
 * since the previous call, so the worker logs at most one line per change.
 * Any pointer may be NULL. */
int  a7r3_pb_pinch_take_stats(unsigned *out_samples, unsigned *out_steps,
                              unsigned *out_rejects, unsigned *out_drops);

#endif /* A7R3_PB_PINCH_H */
