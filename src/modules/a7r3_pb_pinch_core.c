#include "a7r3_pb_pinch_core.h"

/* Freestanding port of touch-core/src/pinch.c (a7r3-full-touch V17).
 * Keep behaviour identical; only the names carry the pb_/pp_ prefix. */

static uint32_t bump(uint32_t n)
{
    n++;
    return n ? n : 1u;
}

static int valid(const struct pp_config *c)
{
    return c->min_span >= 8u && c->min_span <= 400u &&
           c->rate_ms >= 64u && c->rate_ms <= 512u &&
           c->max_gap_ms >= 128u && c->max_gap_ms <= 4096u &&
           c->allow_single_entry == 0u;
}

static unsigned pop(uint16_t n)
{
    unsigned c = 0;
    while (n) {
        c += (unsigned)(n & 1u);
        n >>= 1;
    }
    return c;
}

static int phaseeq(const struct pp_context *a, const struct pp_context *b)
{
    return a->phase == b->phase ||
           (a->view_id == PP_VIEW_ZOOM_PB && b->view_id == PP_VIEW_ZOOM_PB &&
            (a->phase == 3u || a->phase == 4u) &&
            (b->phase == 3u || b->phase == 4u));
}

static int ctxeq(const struct pp_context *a, const struct pp_context *b)
{
    return a->epoch == b->epoch && a->power == b->power &&
           a->view_id == b->view_id && a->view_cookie == b->view_cookie &&
           phaseeq(a, b) && a->layout == b->layout &&
           a->image_cookie == b->image_cookie;
}

static int allowed(const struct pp_state *s, const struct pp_context *c, uint32_t mask)
{
    if (!valid(&s->config))
        return 0;
    if (!c || !c->epoch || !c->power || !c->view_cookie || !c->image_cookie)
        return 0;
    if ((c->flags & mask) != mask)
        return 0;
    if (c->view_id == PP_VIEW_ZOOM_PB)
        return c->phase == 3u || c->phase == 4u;
    return 0;
}

static int peq(const struct pp_packet *a, const struct pp_packet *b)
{
    const unsigned char *x = (const unsigned char *)a;
    const unsigned char *y = (const unsigned char *)b;
    unsigned i;
    for (i = 0; i < sizeof(*a); i++) {
        if (x[i] != y[i])
            return 0;
    }
    return 1;
}

static uint32_t span(const struct pp_state *s, int16_t *cx, int16_t *cy)
{
    unsigned i = 0, j = 0;
    int32_t dx, dy;

    for (; i < 16u; i++) {
        if (s->held & (uint16_t)(1u << i))
            break;
    }
    for (j = i + 1u; j < 16u; j++) {
        if (s->held & (uint16_t)(1u << j))
            break;
    }
    if (j >= 16u)
        return 0;
    dx = (int32_t)s->last[i].x - (int32_t)s->last[j].x;
    dy = (int32_t)s->last[i].y - (int32_t)s->last[j].y;
    *cx = (int16_t)(((int32_t)s->last[i].x + (int32_t)s->last[j].x) / 2);
    *cy = (int16_t)(((int32_t)s->last[i].y + (int32_t)s->last[j].y) / 2);
    return (uint32_t)(dx * dx + dy * dy);
}

static uint32_t motion_kind(const struct pp_state *s, uint32_t *distance2,
                            int16_t *center_x, int16_t *center_y)
{
    *distance2 = span(s, center_x, center_y);
    if (*distance2 < s->config.min_span * s->config.min_span)
        return PP_NONE;
    if ((uint64_t)*distance2 * 64u >= (uint64_t)s->baseline2 * 81u)
        return PP_EXPAND;
    if ((uint64_t)*distance2 * 81u <= (uint64_t)s->baseline2 * 64u)
        return PP_CONTRACT;
    return PP_NONE;
}

int pp_motion_pending(const struct pp_state *s)
{
    uint32_t distance2;
    int16_t center_x, center_y;

    if (!s || s->uncertain || s->blocked || !s->started ||
        pop(s->held) != 2u || !valid(&s->config))
        return 0;
    return motion_kind(s, &distance2, &center_x, &center_y) != PP_NONE;
}

struct pp_config pp_default_config(void)
{
    struct pp_config c = { 24u, 250u, 512u, 0u };
    return c;
}

int pp_init(struct pp_state *s, const struct pp_config *c)
{
    struct pp_state z = { 0 };

    if (!s)
        return 0;
    *s = z;
    s->serial = 1u;
    if (!c || !valid(c))
        return 0;
    s->config = *c;
    return 1;
}

void pp_cancel(struct pp_state *s)
{
    if (!s)
        return;
    s->serial = bump(s->serial);
    s->started = 0u;
    s->baseline2 = 0u;
    s->blocked = s->held != 0u;
}

void pp_complete(struct pp_state *s, const struct pp_plan *p, int normal_return, int uncertain)
{
    if (!s)
        return;
    if (uncertain) {
        s->uncertain = 1u;
        pp_cancel(s);
        return;
    }
    if (!normal_return || !p || p->serial != s->serial)
        return;
    s->baseline2 = p->span2;
    s->last_action_ms = p->now_ms;
    s->action_seen = 1u;
    s->serial = bump(s->serial);
    if (p->kind == PP_ENTER)
        pp_cancel(s);
}

static void packet(struct pp_state *s, const struct pp_context *c,
                   const struct pp_packet *p, uint32_t now)
{
    unsigned id = (unsigned)(p->flags & 15u);
    uint16_t bit = (uint16_t)(1u << id);
    uint32_t t = (uint32_t)p->ticks & 0x7fffu;
    int down, end, late_end = 0;

    if (p->source != 0x11013001u) {
        pp_cancel(s);
        return;
    }
    if ((s->seen & bit) && peq(&s->last[id], p))
        return;
    /* Coalesced history can repeat an old sample; never resurrect an old press. */
    if ((s->seen & bit) &&
        (((t - ((uint32_t)s->last[id].ticks & 0x7fffu)) & 0x7fffu) >= 0x4000u))
        return;

    down = (uint32_t)p->state == 1u || (uint32_t)p->state == 0x80000001u;
    end = (uint32_t)p->state == 0u || (uint32_t)p->state == 2u ||
          (uint32_t)p->state == 3u || (uint32_t)p->state == 0x80000002u;
    if (!down && !end) {
        pp_cancel(s);
        return;
    }

    if (s->clock_seen) {
        uint32_t dt = (t - s->last_tick) & 0x7fffu;
        if (dt >= 0x4000u) {
            if (!end)
                return;
            late_end = 1;
        }
        if ((!late_end && (dt << 4) > s->config.max_gap_ms) ||
            now - s->last_feed_ms > s->config.max_gap_ms)
            pp_cancel(s);
    }

    /* An UP newer than THIS contact's last sample must clear it even when a
     * different contact advanced the global watermark. Do not rewind that
     * watermark, and keep the per-contact old-sample rejection above. */
    s->clock_seen = 1u;
    if (!late_end)
        s->last_tick = t;
    s->last_feed_ms = now;
    s->last[id] = *p;
    s->seen |= bit;
    s->serial = bump(s->serial);

    if (end) {
        s->held &= (uint16_t)~bit;
        if (s->started || s->tap_suppressed)
            pp_cancel(s);
        if (!s->held) {
            s->blocked = 0u;
            s->tap_suppressed = 0u;
            s->started = 0u;
            s->baseline2 = 0u;
        }
        return;
    }

    if (!s->held) {
        if (c) {
            s->context = *c;
        } else {
            struct pp_context z;
            z.epoch = 0u;
            z.power = 0u;
            z.view_id = 0u;
            z.view_cookie = 0u;
            z.phase = 0u;
            z.layout = 0u;
            z.image_cookie = 0u;
            z.flags = 0u;
            s->context = z;
        }
    } else if (!c || !ctxeq(c, &s->context)) {
        pp_cancel(s);
    }

    s->held |= bit;
    if (pop(s->held) >= 2u)
        s->tap_suppressed = 1u;

    if (!allowed(s, c, PF_FEED_REQUIRED) || (s->started && !ctxeq(c, &s->context)) ||
        s->uncertain || (p->flags & 16u) || p->x < 0 || p->x >= 640 ||
        p->y < 0 || p->y >= 480 || pop(s->held) > 2u) {
        pp_cancel(s);
        return;
    }
    if (s->blocked)
        return;
    if (pop(s->held) == 2u && !s->started) {
        int16_t x, y;
        uint32_t d = span(s, &x, &y);
        if (d >= s->config.min_span * s->config.min_span) {
            s->context = *c;
            s->baseline2 = d;
            s->started = 1u;
        }
    }
}

void pp_feed(struct pp_state *s, const struct pp_context *c,
             const struct pp_packet *p, unsigned n, uint32_t now)
{
    unsigned i;

    if (!s)
        return;
    if (!p || n == 0u || n > 2u) {
        pp_cancel(s);
        return;
    }
    for (i = 0; i < n; i++)
        packet(s, c, p + i, now);
}

int pp_plan(const struct pp_state *s, const struct pp_context *c,
            uint32_t now, struct pp_plan *out)
{
    uint32_t distance2;
    int16_t cx, cy;
    uint32_t kind;
    struct pp_plan z;

    if (!s || !out || s->uncertain || s->blocked || !s->started ||
        pop(s->held) != 2u || !allowed(s, c, PF_ACTION_REQUIRED) ||
        !ctxeq(c, &s->context) || now - s->last_feed_ms > s->config.max_gap_ms ||
        (s->action_seen && now - s->last_action_ms < s->config.rate_ms))
        return 0;

    kind = motion_kind(s, &distance2, &cx, &cy);
    if (!kind)
        return 0;

    z.context = *c;
    z.serial = s->serial;
    z.kind = kind;
    z.span2 = distance2;
    z.now_ms = now;
    z.held_mask = s->held;
    z.center_x = cx;
    z.center_y = cy;
    *out = z;
    return 1;
}

int pp_plan_current(const struct pp_state *s, const struct pp_context *c,
                    const struct pp_plan *p, uint32_t now)
{
    struct pp_plan q;

    if (!p || !pp_plan(s, c, now, &q))
        return 0;
    return p->serial == q.serial && p->kind == q.kind && p->span2 == q.span2 &&
           p->held_mask == q.held_mask && ctxeq(&p->context, &q.context);
}

unsigned pp_held_count(const struct pp_state *s)
{
    return s ? pop(s->held) : 0u;
}
