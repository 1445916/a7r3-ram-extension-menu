/* Host-side unit test for the pure pinch recognizer ported from
 * a7r3-full-touch. Build and run with:
 *
 *   cc -std=c99 -Wall -Wextra -Werror -I src/modules \
 *      tests/test_pb_pinch_core.c src/modules/a7r3_pb_pinch_core.c \
 *      -o build/test_pb_pinch_core && ./build/test_pb_pinch_core
 */

#include <stdio.h>

#include "a7r3_pb_pinch_core.h"

static int g_failures;
static int g_checks;

#define CHECK(cond) do { \
    g_checks++; \
    if (!(cond)) { \
        g_failures++; \
        printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
    } \
} while (0)

static struct pp_context ctx(uint32_t epoch, uint32_t flags)
{
    struct pp_context c = { 0 };
    c.epoch = epoch;
    c.power = 1u;
    c.view_id = PP_VIEW_ZOOM_PB;
    c.view_cookie = epoch;
    c.phase = 3u;
    c.layout = 0u;
    c.image_cookie = 1u;
    c.flags = flags;
    return c;
}

static struct pp_packet pkt(unsigned contact, int x, int y, int32_t state, uint32_t ticks)
{
    struct pp_packet p = { 0 };
    p.source = 0x11013001u;
    p.x = (int16_t)x;
    p.y = (int16_t)y;
    p.state = state;
    p.flags = (uint16_t)contact;
    p.ticks = (uint16_t)(ticks & 0x7fffu);
    return p;
}

static struct pp_state fresh(void)
{
    struct pp_state s;
    struct pp_config cfg = pp_default_config();
    CHECK(pp_init(&s, &cfg) == 1);
    return s;
}

static void feed1(struct pp_state *s, const struct pp_context *c,
                  struct pp_packet p, uint32_t now)
{
    pp_feed(s, c, &p, 1u, now);
}

static void test_defaults(void)
{
    struct pp_config c = pp_default_config();
    struct pp_state s;
    struct pp_config bad = { 24u, 128u, 512u, 1u };

    CHECK(c.min_span == 24u);
    CHECK(c.rate_ms == 250u);
    CHECK(c.max_gap_ms == 512u);
    CHECK(c.allow_single_entry == 0u);
    CHECK(pp_init(&s, &c) == 1);
    CHECK(s.serial == 1u);
    CHECK(pp_init(&s, &bad) == 0);
    CHECK(pp_init(NULL, &c) == 0);
}

static void test_single_finger_never_plans(void)
{
    struct pp_state s = fresh();
    struct pp_context c = ctx(7u, PF_ACTION_REQUIRED);
    struct pp_plan plan;

    feed1(&s, &c, pkt(0u, 100, 240, 1, 0u), 0u);
    feed1(&s, &c, pkt(0u, 400, 240, 1, 4u), 20u);
    CHECK(pp_motion_pending(&s) == 0);
    CHECK(pp_plan(&s, &c, 40u, &plan) == 0);
}

static void test_two_finger_expand_and_contract(void)
{
    struct pp_state s = fresh();
    struct pp_context c = ctx(7u, PF_ACTION_REQUIRED);
    struct pp_plan plan;

    feed1(&s, &c, pkt(0u, 100, 200, 1, 0u), 0u);
    feed1(&s, &c, pkt(1u, 200, 200, 1, 4u), 10u);
    CHECK(pp_held_count(&s) == 2u);

    /* 100 px -> 200 px is well above the 1.125x expansion threshold. */
    feed1(&s, &c, pkt(1u, 300, 200, 1, 8u), 20u);
    CHECK(pp_motion_pending(&s) == 1);
    CHECK(pp_plan(&s, &c, 30u, &plan) == 1);
    CHECK(plan.kind == PP_EXPAND);
    CHECK(plan.serial == s.serial);
    CHECK(plan.held_mask == 3u);
    CHECK(plan.center_x == 200);
    pp_complete(&s, &plan, 1, 0);

    /* After completion the baseline re-anchors at 200 px; going back to
     * 50 px is now a contraction, but the 140 ms rate limit still holds. */
    feed1(&s, &c, pkt(1u, 250, 200, 1, 12u), 40u);
    CHECK(pp_plan(&s, &c, 50u, &plan) == 0);
    feed1(&s, &c, pkt(1u, 150, 200, 1, 16u), 200u);
    /* Still inside the 150 ms cooldown measured from the last dispatch. */
    CHECK(pp_plan(&s, &c, 150u, &plan) == 0);
    feed1(&s, &c, pkt(1u, 150, 200, 1, 20u), 400u);
    CHECK(pp_plan(&s, &c, 410u, &plan) == 1);
    CHECK(plan.kind == PP_CONTRACT);
    pp_complete(&s, &plan, 1, 0);
}

static void test_context_mismatch_cancels(void)
{
    struct pp_state s = fresh();
    struct pp_context c = ctx(7u, PF_ACTION_REQUIRED);
    struct pp_context other = ctx(8u, PF_ACTION_REQUIRED);
    struct pp_plan plan;

    feed1(&s, &c, pkt(0u, 200, 200, 1, 0u), 0u);
    feed1(&s, &c, pkt(1u, 300, 200, 1, 4u), 10u);
    feed1(&s, &other, pkt(1u, 400, 200, 1, 8u), 20u);
    CHECK(pp_motion_pending(&s) == 0);
    CHECK(pp_plan(&s, &other, 30u, &plan) == 0);
}

static void test_action_flags_are_required(void)
{
    struct pp_state s = fresh();
    struct pp_context feed = ctx(7u, PF_FEED_REQUIRED);
    struct pp_plan plan;

    feed1(&s, &feed, pkt(0u, 200, 200, 1, 0u), 0u);
    feed1(&s, &feed, pkt(1u, 300, 200, 1, 4u), 10u);
    feed1(&s, &feed, pkt(1u, 400, 200, 1, 8u), 20u);
    CHECK(pp_motion_pending(&s) == 1);
    /* The GUI fence and capture proof are missing from this context. */
    CHECK(pp_plan(&s, &feed, 30u, &plan) == 0);
    CHECK(pp_plan(&s, &ctx(7u, PF_ACTION_REQUIRED), 30u, &plan) == 1);
}

static void test_gap_cancels(void)
{
    struct pp_state s = fresh();
    struct pp_context c = ctx(7u, PF_ACTION_REQUIRED);
    struct pp_plan plan;

    feed1(&s, &c, pkt(0u, 100, 200, 1, 0u), 0u);
    feed1(&s, &c, pkt(1u, 200, 200, 1, 4u), 10u);
    /* 600 ms > max_gap_ms (512). */
    feed1(&s, &c, pkt(1u, 300, 200, 1, 24u), 610u);
    CHECK(pp_held_count(&s) == 2u);
    CHECK(s.blocked == 1u);
    CHECK(pp_plan(&s, &c, 620u, &plan) == 0);
}

static void test_release_ends_gesture(void)
{
    struct pp_state s = fresh();
    struct pp_context c = ctx(7u, PF_ACTION_REQUIRED);

    feed1(&s, &c, pkt(0u, 100, 200, 1, 0u), 0u);
    feed1(&s, &c, pkt(1u, 200, 200, 1, 4u), 10u);
    feed1(&s, &c, pkt(1u, 200, 200, 0, 8u), 20u);
    CHECK(pp_held_count(&s) == 1u);
    CHECK(s.started == 0u);
    CHECK(s.baseline2 == 0u);
}

static void test_unknown_source_cancels(void)
{
    struct pp_state s = fresh();
    struct pp_context c = ctx(7u, PF_ACTION_REQUIRED);
    struct pp_packet p = pkt(0u, 200, 200, 1, 0u);

    feed1(&s, &c, p, 0u);
    p.source = 0x11013008u;
    feed1(&s, &c, p, 10u);
    CHECK(pp_held_count(&s) == 1u);
    CHECK(s.blocked == 1u);
}

static void test_third_contact_rejected(void)
{
    struct pp_state s = fresh();
    struct pp_context c = ctx(7u, PF_ACTION_REQUIRED);

    feed1(&s, &c, pkt(0u, 100, 200, 1, 0u), 0u);
    feed1(&s, &c, pkt(1u, 200, 200, 1, 4u), 10u);
    feed1(&s, &c, pkt(2u, 300, 300, 1, 8u), 20u);
    CHECK(pp_held_count(&s) == 3u);
    CHECK(s.blocked == 1u);
}

static void test_out_of_panel_coordinates_rejected(void)
{
    struct pp_state s = fresh();
    struct pp_context c = ctx(7u, PF_ACTION_REQUIRED);

    feed1(&s, &c, pkt(0u, 100, 200, 1, 0u), 0u);
    feed1(&s, &c, pkt(1u, 700, 200, 1, 4u), 10u);
    CHECK(pp_held_count(&s) == 2u);
    CHECK(s.blocked == 1u);
}

int main(void)
{
    test_defaults();
    test_single_finger_never_plans();
    test_two_finger_expand_and_contract();
    test_context_mismatch_cancels();
    test_action_flags_are_required();
    test_gap_cancels();
    test_release_ends_gesture();
    test_unknown_source_cancels();
    test_third_contact_rejected();
    test_out_of_panel_coordinates_rejected();

    printf("%d checks, %d failure(s)\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
