#ifndef A7R3_PB_PINCH_CORE_H
#define A7R3_PB_PINCH_CORE_H

/* Pure two-finger pinch state machine for A7R3 playback zoom.
 *
 * This file is a freestanding port of touch-core/src/pinch.c from the
 * a7r3-full-touch project (GPL-3.0, see CREDITS.md). It only consumes private
 * copies of raw InfraInput touch samples and produces a discrete zoom step
 * plan. It never reads a native pointer, never dispatches a Sony Event and
 * never touches the heap, so the exact same source is compiled by the host
 * unit test in tests/test_pb_pinch_core.c.
 *
 * Geometry (identical thresholds to V17):
 *   - exactly two held contacts, minimum span 24 px
 *   - expand   when 64 * span2 >= 81 * baseline2   (~1.125x)
 *   - contract when 81 * span2 <= 64 * baseline2   (~0.889x)
 *   - one step per rate_ms (128 ms), a gap > max_gap_ms (512 ms) cancels
 */

#include <stdint.h>

enum {
    PP_NONE = 0,
    PP_ENTER = 1,
    PP_EXPAND = 2,
    PP_CONTRACT = 3
};

/* Context flags: what has been proven about the current view when the sample
 * was observed. PF_FEED_REQUIRED must be complete before samples are accepted
 * and PF_ACTION_REQUIRED before a step may be dispatched. */
enum {
    PF_UI_OWNER = 0x001,         /* add-on installed and pinch toggle enabled        */
    PF_POWER_ACT = 0x002,        /* camera active (not suspended)                    */
    PF_TYPED_VIEW = 0x004,       /* top view is the typed playback zoom view (211)   */
    PF_STILL = 0x008,            /* single still playback, zoom open, no movie        */
    PF_ORIGINAL_RETURNED = 0x010,/* add-on menu closed, stock handler owns the view   */
    PF_SOURCE_ATTESTED = 0x020,  /* raw TP source 0x11013001 observed on this boot    */
    PF_BINDING_CURRENT = 0x040,  /* view manager / window system identity re-verified  */
    PF_FEED_REQUIRED = 0x07f,
    PF_GUI_FENCE = 0x080,        /* GUI queue drained and capture button held         */
    PF_CAPTURE_CURRENT = 0x100,  /* playback zoom state still matches the plan         */
    PF_ACTION_REQUIRED = 0x1ff
};

#define PP_VIEW_ZOOM_PB 211

struct pp_context {
    uint32_t epoch;
    uint32_t power;
    uint32_t view_id;
    uint32_t view_cookie;
    uint32_t phase;
    uint32_t layout;
    uint32_t image_cookie;
    uint32_t flags;
};

/* 24 byte private copy of A7R3InfraInputEvent (source, y, x, state, opaque,
 * flags = low nibble contact id, ticks = raw 16 ms units). */
struct pp_packet {
    uint32_t source;
    int16_t y;
    int16_t x;
    int32_t state;
    uint32_t opaque_c;
    uint16_t flags;
    uint16_t ticks;
    uint32_t opaque_14;
};

struct pp_config {
    uint32_t min_span;
    uint32_t rate_ms;
    uint32_t max_gap_ms;
    uint32_t allow_single_entry;
};

struct pp_plan {
    struct pp_context context;
    uint32_t serial;
    uint32_t kind;
    uint32_t span2;
    uint32_t now_ms;
    uint16_t held_mask;
    int16_t center_x;
    int16_t center_y;
};

struct pp_state {
    struct pp_packet last[16];
    uint16_t seen;
    uint16_t held;
    uint32_t blocked;
    uint32_t tap_suppressed;
    uint32_t serial;
    uint32_t baseline2;
    uint32_t last_tick;
    uint32_t last_feed_ms;
    uint32_t clock_seen;
    uint32_t started;
    uint32_t last_action_ms;
    uint32_t action_seen;
    uint32_t uncertain;
    struct pp_config config;
    struct pp_context context;
};

#ifdef __cplusplus
extern "C" {
#endif

struct pp_config pp_default_config(void);

/* Returns 1 when the state was initialised with a usable configuration. */
int  pp_init(struct pp_state *s, const struct pp_config *c);

/* Feed 1..2 raw samples copied after the stock handler has seen them.
 * `now` is a millisecond clock that may wrap. */
void pp_feed(struct pp_state *s, const struct pp_context *c,
             const struct pp_packet *p, unsigned n, uint32_t now);

/* Cheap geometric pre-filter: true when a discrete step is plausible. */
int  pp_motion_pending(const struct pp_state *s);

/* Build a step plan. The caller must still prove PF_ACTION_REQUIRED. */
int  pp_plan(const struct pp_state *s, const struct pp_context *c,
             uint32_t now, struct pp_plan *out);

/* Re-validate a plan against fresh context after any native getter. */
int  pp_plan_current(const struct pp_state *s, const struct pp_context *c,
                     const struct pp_plan *p, uint32_t now);

/* Consume one step. A normal native return re-anchors the baseline. */
void pp_complete(struct pp_state *s, const struct pp_plan *p,
                 int normal_return, int uncertain);

void pp_cancel(struct pp_state *s);

/* Number of currently held contacts (0..16). */
unsigned pp_held_count(const struct pp_state *s);

#ifdef __cplusplus
}
#endif

#endif /* A7R3_PB_PINCH_CORE_H */
