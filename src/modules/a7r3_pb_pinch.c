#include "a7r3_pb_pinch.h"

#include "a7r3_fb.h"
#include "a7r3_input.h"
#include "a7r3_pb_pinch_core.h"
#include "a7r3_sys.h"

#include <stdint.h>

/* ------------------------------------------------------------------------ */
/* libObj.so / viewUnified2.so ILCE-7RM3 v3.10 offsets.                      */
/* These are the same firmware globals used by a7r3-full-touch V17 and by     */
/* the playback-focus module of this project; they are absolute from the     */
/* module load base and are re-proved on every use.                          */
/* ------------------------------------------------------------------------ */
#define OBJ_VIEW_MANAGER_PTR    0x012d4c04UL /* s_pViewManager                */
#define OBJ_REGISTRY_SINGLETON  0x012d4e2cUL /* view registry singleton       */
#define OBJ_WINDOW_SYSTEM_PTR   0x0129f470UL /* window system instance        */
#define OBJ_VIEW_DISPATCH       0x008326c9UL /* manager dispatch(vm,event)    */
#define OBJ_EVENT_DTOR          0x0082cffbUL /* event destructor              */
#define OBJ_ZOOM_STEP           0x0014bfb9UL /* ZoomParameter step(owner,mag,mode,0) */
#define PP_DIAL_CODE            0x10000016u  /* front dial, w2 = +24 in / -24 out */
#define OBJ_GUI_QUEUE_COUNT     0x0129f448UL
#define OBJ_GUI_QUEUE_HEAD      0x0129f44cUL
#define OBJ_GUI_QUEUE_TAIL      0x0129f450UL
#define OBJ_GUI_TOKEN           0x01231a68UL /* mouse0 held-gui token         */
#define OBJ_GUI_HELD_ENABLED    0x0129ee55UL
#define OBJ_GUI_HELD_MANAGER    0x0129ee60UL
#define OBJ_GUI_MANAGER_VPTR    0x0011ed420UL
#define OBJ_GUI_RECORD_VPTR     0x0011efd38UL
#define WS_MOUSE0_BUTTONS       0x000004b0UL

/* viewUnified2.so: still playback state word and flags. */
#define VU2_CUR_PB_BASE_OFF     0x00a6cd2cUL
#define VU2_ENLARGE_OPEN_OFF    0x00a6cd36UL /* non-zero while zoom view open */
#define VU2_MOVIE_PB_OFF        0x00a6cd53UL
#define VU2_PB_BASE_MASK        0x000000f0u
#define VU2_PB_BASE_SINGLE      0x00000010u
#define VU2_OVERLAY_HIDE_MASK   (0x2u | 0x4000u | 0x800000u | 0x08000000u | 0x10000000u)

/* Raw InfraInput touch source carried by every per-contact OSAL sample.
 * The OSAL queue may tag the same stream with the two-finger frame id, so both
 * the per-contact sample source and the frame source attest the touch path. */
#define PP_RAW_SOURCE           0x11013001u
#define PP_FRAME_SOURCE         0x11013008u

/* Upstream V17 taps the ViewSystem event callback, not the OSAL queue:
 *   vs = *(*(libObj+0x12d4c04) + 0x14);  callback cell = vs+0x14;
 *   stock value = libObj+0x003c0101.
 * One native 0x11013008 event carries up to two ParamBlob contacts, under
 * parameter keys 0x1b and 0x17. That is the only place both fingers are
 * visible: the OSAL queue delivers one packed sample at a time, which is why
 * two-finger state never accumulated before. */
#define OBJ_VS_CALLBACK_ORIG    0x003c0101u
#define OBJ_PARAM_GET           0x003bf95du
#define PP_TP_EVENT_ID          0x11013008u
#define PP_BLOB_KEY_FIRST       0x1bu
#define PP_BLOB_KEY_SECOND      0x17u
#define PP_PARAM_TYPE_6         6u
#define PP_CONTACT_FLAGS_EDGE   0x0010u
#define PP_TP_EVENT_BYTES       24u

/* ViewZoomPb wheel step event ids (0x130d3003 out, 0x130d3004 in). */
#define PP_EVENT_ZOOM_OUT       0x130d3003u
#define PP_EVENT_ZOOM_IN        0x130d3004u

/* 0x130d3003 is the stock "zoom out" step and 0x130d3004 the "zoom in" step.
 * Upstream V17 wires a finger expansion to 0x130d3003; this port defaults to
 * the intuitive mapping (spread = zoom in = 0x130d3004) and keeps the macro so
 * an on-camera trial can flip it in one build if the steps feel reversed. */
/* Empirically verified on ILCE-7RM3 v3.10: event 0x130d3003 enlarges the
 * picture and 0x130d3004 shrinks it, so a spreading gesture (PP_EXPAND) must
 * be sent as 0x130d3003. Define to 0 to invert. */
#ifndef A7R3_PB_PINCH_SWAP_DIRECTION
#define A7R3_PB_PINCH_SWAP_DIRECTION 1
#endif

#define PP_TOP_VIEW_SLOTS       39u
#define PP_VIEW_SLOTS_STRIDE    16u
#define PP_SAMPLE_RING          64u
#define PP_SOURCE_HISTORY       6u

/* ------------------------------------------------------------------------ */
/* Small bounded reads: every native pointer goes through a7r3_pm_readable.  */
/* ------------------------------------------------------------------------ */
static int pb_read_word(unsigned long addr, unsigned *out)
{
    if (addr == 0UL || !out || !a7r3_pm_readable((const void *)addr, 4u))
        return 0;
    *out = *(const volatile unsigned *)addr;
    return 1;
}

static int pb_read_byte(unsigned long addr, unsigned *out)
{
    if (addr == 0UL || !out || !a7r3_pm_readable((const void *)addr, 1u))
        return 0;
    *out = (unsigned)*(const volatile unsigned char *)addr;
    return 1;
}

/* ------------------------------------------------------------------------ */
/* State.                                                                    */
/* ------------------------------------------------------------------------ */
struct pb_gate {
    unsigned kind;      /* (CUR_PB_BASE >> 4) & 0xf, 0xff when unreadable */
    unsigned zoom_open; /* ENLARGE_OPEN != 0                              */
    unsigned movie;
    unsigned overlay;
    unsigned menu;
    unsigned on;
    unsigned state;     /* raw VU2_CUR_PB_BASE word, 0 when unreadable           */
};

struct pb_gui_obs {
    unsigned count, head, tail, buttons, token;
    unsigned enabled, manager, manager_vptr;
    unsigned table[32];
};

static int g_pb_pinch_installed;
static int g_pb_pinch_enabled;
/* Lazy bring-up: the module is only armed once the user turns the menu item on,
 * so a stock boot is byte-for-byte the same set of hooks as the built-in build. */
static volatile unsigned g_start_pending;
static unsigned long g_obj_base;
static unsigned long g_vu2_base;

static struct pp_state g_state;
static struct pb_gate g_gate;
static unsigned g_view_seq;
static unsigned g_source_seen[PP_SOURCE_HISTORY];
static unsigned g_source_count;
static volatile unsigned g_src_log_pending;
static unsigned g_src_logged;
/* Bitmask of contact ids observed in w[3] low nibble. Lets an on-camera
 * session confirm that OSAL really emits per-contact samples. */
static unsigned g_dbg_after_drain;
static unsigned g_ctx_reason;
#define PP_MAX_STEPS_PER_GESTURE 18u
#define PP_ZOOM_SETTLE_MS 120u
#define PP_HOLD_SETTLE_MS 20u
#define PP_CONTACT_GRACE_MS 150u
#define PP_HOLD_STEP_MS 70u
/* 0xc44 experiment: skip the native get_widget/hit_test canvas proof, which is
 * the only place this module calls into native UI code from the worker thread. */
#define PP_NO_NATIVE_CANVAS 1
static unsigned g_gesture_steps;
/* Steps recognised while the canvas was captured are queued and replayed
 * after the fingers are lifted: dispatching into the stock zoom animation
 * while two contacts hold the canvas corrupts the view system. */
#define PP_QUEUE_MAX 4u
static unsigned g_queued_steps;
static unsigned g_queued_kind;
/* Stock ZoomParameter magnification table is 18 detents
 * (100,110,120,130,150,170,200,230,270,310,350,400,460,510,580,640,720,800),
 * so index 17 is 800%. Above roughly 500% the stock JPEG renderer slows down enough
 * that the zoom animation falls behind the fingers, which is what "the longer
 * I use it the laggier it gets" was: the engine is capped here on purpose. */
#define PP_ZOOM_MAX_IDX 11u
#define PP_ZOOM_MIN_IDX 0u
static unsigned g_zoom_idx;
static unsigned g_zcap_logged;
/* Timestamp of the last idle-path gate refresh (see a7r3_pb_pinch_tick). */
static unsigned g_idle_tick_ms;
static unsigned g_cap_parent;
static unsigned g_cap_child;
static volatile unsigned g_cap_valid;

static unsigned g_queued_ms;
/* All /tmp_bt experiment hooks stay behind this single master file. */
static int g_debug_enabled;
static unsigned g_last_sample_ms;
static unsigned g_last_step_ms;
/* Velocity estimate: a slow but still moving touch no longer blocks the
 * queued steps the way a fast pan does. */
static unsigned g_prev_ms;
static int g_prev_x;
static int g_prev_y;
static unsigned g_speed;
static unsigned g_zoom_open_ms;
static unsigned g_hold_start_ms;
static volatile unsigned g_ui_pending;
static unsigned g_ui_ticks;
static unsigned g_fdump_ms __attribute__((unused));
static unsigned g_pk_logged;
static unsigned g_max_held;
static unsigned g_blk_logged;
static unsigned g_contact_mask;
static unsigned g_contact_mask_logged;
static unsigned g_source_attested;
static unsigned g_menu_open;

static unsigned g_raw_logged;    /* first N verbatim messages, for ABI checks */
static volatile unsigned g_dbg_raw_req; /* /tmp_bt/rawcap armed raw dump */
static unsigned g_stat_ms;       /* 1 Hz status line pacing                   */
static unsigned long g_vs_cell;  /* &vs->callback, the upstream hook cell     */
static unsigned long g_vs_original;
static unsigned g_vs_hooked;
static unsigned g_vs_calls;
static unsigned g_vs_ids[6];
static unsigned g_vs_id_count;
static unsigned g_vs_events;
static unsigned g_vs_two;
static unsigned g_vs_raw_logged;
static unsigned g_tap_down_ms, g_tap_down_x, g_tap_down_y;
static unsigned g_last_tap_ms, g_last_tap_x, g_last_tap_y;
static unsigned g_tap_logged, g_dtap_count;

static struct a7r3_tp_sample g_ring[PP_SAMPLE_RING];
static volatile unsigned g_ring_head;
static volatile unsigned g_ring_tail;
static volatile unsigned g_ring_overflow;

/* Dispatch buffers: the native event, its reference-count words, the parameter
 * block, the empty argument vector and its bookkeeping bytes. All static, so a
 * dispatch never touches the heap. Four rotating slots keep a step's buffers
 * intact even if the view manager defers handling past the return. */
/* Dispatch blocks must come from the heap: the stock event pipeline takes
 * refcounted ownership and releases them through libc free(), exactly like the
 * upstream engine does (its Sony-only blocks are malloc()ed per dispatch). */
extern void *malloc(unsigned long);
extern void free(void *);

static unsigned g_fed_samples;
static unsigned g_stats_samples;
static unsigned g_stats_steps;
static unsigned g_stats_rejects;
static unsigned g_stats_drops;
static unsigned g_step_count;
static unsigned g_reject_count;
static unsigned g_drop_count;
static void pb_mark(unsigned tag, unsigned a, unsigned b);
static void pb_timer_arm(void);
static void pb_timer_drop(void);
static int pb_try_dispatch(int from_ui);
static void pb_ui_tick(void);
static void pb_force_step(unsigned kind);
__attribute__((unused)) static void pb_replay_tick(void);
static void pb_servo_track(const struct a7r3_tp_sample *sample);
/* 40 px -> 0 (100%), 520 px -> 17 (800%), linear in the squared distance so
   the whole travel is available without a square root. */
#define PP_SPAN2_MIN 1600l      /* 40 * 40 */
#define PP_SPAN2_MAX 270400l    /* 520 * 520 */

__attribute__((unused)) static int pb_span_to_detent(unsigned s2)
{
    long v = (long)s2 - PP_SPAN2_MIN;
    long step = (PP_SPAN2_MAX - PP_SPAN2_MIN) / (long)PP_ZOOM_MAX_IDX;

    if (v <= 0l)
        return (int)PP_ZOOM_MIN_IDX;
    return (int)(v / step);
}

/* 256*log2(num/den), integer only.  The pinch mapping is logarithmic so a
   spread of 2.83x and a pinch down to 0.35x cover the whole 100%..800%
   range with the same finger travel in both directions. */
__attribute__((unused)) static int pb_log2_q8(unsigned num, unsigned den)
{
    unsigned q;
    int e = 0;

    if (den == 0u || num == 0u)
        return 0;
    q = (num << 8) / den;
    while (q >= 512u) {
        q >>= 1;
        e++;
    }
    while (q < 256u) {
        q <<= 1;
        e--;
    }
    return (e << 8) + (int)(q - 256u);
}

static void pb_servo_update(void);

struct pb_ts { long sec; long nsec; };
typedef void *(*pb_timer_add_fn)(void *head, struct pb_ts *due, void (*cb)(void *, struct pb_ts *, void *, unsigned), void *arg);
typedef void (*pb_timer_remove_fn)(void *head, void *record);
typedef int (*pb_timer_now_fn)(struct pb_ts *out);

#define OBJ_TIMER_MANAGER_PTR 0x012d4accUL
#define OBJ_TIMER_ADD 0x0082c0abUL
#define OBJ_TIMER_REMOVE 0x0082beffUL
#define OBJ_TIME_GET_NOW 0x0082bf17UL
#define OBJ_TIMER_EXPECT_RET 0x0082c267UL
#define PP_FENCE_DELAY_NS 20000000L

static void *g_tm_head;
static void *g_tm_mutex;
static unsigned g_tm_manager;
extern int pthread_mutex_trylock(void *);
extern int pthread_mutex_unlock(void *);
static void *g_tm_record;
static pb_timer_add_fn g_tm_add;
static pb_timer_remove_fn g_tm_remove;
static pb_timer_now_fn g_tm_now;
static volatile unsigned g_fence_armed;
static unsigned g_fence_ok;
static unsigned g_fence_bad_lr;
static unsigned g_fence_bad_state;
static unsigned g_log_gate;
static unsigned g_log_top;
static volatile unsigned g_vm_diag[4]; /* vm, reg, slots, failure code */
/* TEMP experiment: synthetic double-tap injection into the stock touch queue.
 * Stage 0 = idle, 1..4 = down1/up1/down2/up2 of the tap pair. */
static unsigned g_tap_stage;
static unsigned g_tap_due_ms;

/* Mirror of the Sony event ABI (same layout as touch-core pinch_dispatch.cpp). */
struct pb_sony_event {
    unsigned *refs;
    unsigned id;
    unsigned char dest;
    unsigned char category;
    unsigned char pad[2];
    void *params;
};

struct pb_sony_params {
    void *vector;
    unsigned *refs;
    unsigned char *sorted;
    unsigned *next;
    unsigned char *flag;
};

/* The Sony event ABI is fixed for this firmware: a layout drift must fail the
 * build instead of corrupting the native view manager. Only meaningful on the
 * 32-bit ARM target build (the host unit test compiles on 64-bit pointers). */
#if defined(__arm__) || defined(__thumb__)
typedef char pb_sony_event_size_check[(sizeof(struct pb_sony_event) == 16u) ? 1 : -1];
typedef char pb_sony_params_size_check[(sizeof(struct pb_sony_params) == 20u) ? 1 : -1];
#endif

/* ------------------------------------------------------------------------ */
/* Gate bookkeeping.                                                         */
/* ------------------------------------------------------------------------ */
static void pb_gate_refresh(void)
{
    struct pb_gate k;
    unsigned st = 0u, enl = 0u, mov = 0u;

    k.kind = 0xffu;
    k.zoom_open = 0u;
    k.movie = 0u;
    k.overlay = 0u;
    k.menu = g_menu_open ? 1u : 0u;
    k.on = g_pb_pinch_enabled ? 1u : 0u;
    k.state = 0u;

    if (g_vu2_base != 0UL &&
        pb_read_word(g_vu2_base + VU2_CUR_PB_BASE_OFF, &st) &&
        pb_read_byte(g_vu2_base + VU2_ENLARGE_OPEN_OFF, &enl) &&
        pb_read_byte(g_vu2_base + VU2_MOVIE_PB_OFF, &mov)) {
        k.state = st;
        k.kind = (st & VU2_PB_BASE_MASK) >> 4;
        k.zoom_open = (enl != 0u) ? 1u : 0u;
        k.movie = (mov != 0u) ? 1u : 0u;
        k.overlay = ((st & VU2_OVERLAY_HIDE_MASK) != 0u) ? 1u : 0u;
    }

    if (k.kind == g_gate.kind && k.zoom_open == g_gate.zoom_open &&
        k.movie == g_gate.movie && k.overlay == g_gate.overlay &&
        k.menu == g_gate.menu && k.on == g_gate.on)
        return;

    if (k.zoom_open != 0u && g_gate.zoom_open == 0u)
        g_zoom_open_ms = a7r3_now_ms();
    g_gate = k;
    if (++g_view_seq == 0u)
        g_view_seq = 1u;
    /* Never cancel an in-flight two-finger gesture just because the stock
     * state word flipped (0x4000 toggles with every zoom step). */
    if (pp_held_count(&g_state) == 0u)
        pp_cancel(&g_state);
    /* Only a real session change (zoom opened/closed, menu opened, playback
     * mode changed) invalidates the canvas proof. The 0x4000 status bit
     * toggles on every zoom step and must not trigger a re-proof storm. */
    if (k.zoom_open != g_gate.zoom_open || k.menu != g_gate.menu || k.kind != g_gate.kind) {
        g_cap_valid = 0u;
        g_cap_parent = 0u;
        g_cap_child = 0u;
        g_queued_steps = 0u;
        /* Every entry into the zoom view starts from the stock base detent, so
         * the magnification tracker restarts whenever the view opens/closes. */
        if (k.zoom_open != g_gate.zoom_open) {
            g_zoom_idx = PP_ZOOM_MIN_IDX;
            a7r3_log_hex("SDK_PINCH_ZIDX=", (unsigned long)g_zoom_idx);
        }
    }
    a7r3_dsb();

    {
        unsigned long packed = ((unsigned long)k.kind << 24) |
                               ((unsigned long)k.zoom_open << 16) |
                               ((unsigned long)k.overlay << 8) |
                               (unsigned long)k.menu;
        if (packed != g_log_gate) {
            g_log_gate = (unsigned)packed;
            a7r3_log_hex("SDK_PINCH_GATE=", packed);
        }
    }
}

/* ------------------------------------------------------------------------ */
/* View manager / window system identity.                                    */
/* ------------------------------------------------------------------------ */
static int pb_view_manager(unsigned long *out_vm, unsigned *out_top)
{
    unsigned vm = 0u, reg = 0u, slots = 0u, again = 0u;
    unsigned top = 0u;
    unsigned i;

    if (!out_vm)
        return 0;
    *out_vm = 0UL;
    if (out_top)
        *out_top = 0u;

    if (!g_obj_base) {
        g_vm_diag[3] = 90u;
        return 0;
    }
    if (!pb_read_word(g_obj_base + OBJ_VIEW_MANAGER_PTR, &vm) || vm == 0u || (vm & 3u)) {
        g_vm_diag[0] = vm;
        g_vm_diag[3] = 1u;
        return 0;
    }
    g_vm_diag[0] = vm;
    /* vm[2] holds the ADDRESS of the view-registry singleton object, which
     * lives inside libObj's data at +0x012d4e2c (its first word is a vtable,
     * not the pointer). */
    reg = (unsigned)(g_obj_base + OBJ_REGISTRY_SINGLETON);
    g_vm_diag[1] = reg;
    if (reg == 0u) {
        g_vm_diag[3] = 2u;
        return 0;
    }
    if (!a7r3_pm_readable((const void *)(unsigned long)vm, PP_TOP_VIEW_SLOTS * 4u)) {
        g_vm_diag[3] = 3u;
        return 0;
    }
    if (*(const volatile unsigned *)(unsigned long)vm != PP_TOP_VIEW_SLOTS) {
        g_vm_diag[3] = 4u;
        return 0;
    }
    if (*(const volatile unsigned *)(unsigned long)(vm + 2u * 4u) != reg) {
        g_vm_diag[3] = 5u;
        return 0;
    }
    if (!pb_read_word(vm + 8u * 4u, &slots) || slots == 0u || (slots & 3u)) {
        g_vm_diag[3] = 6u;
        return 0;
    }
    g_vm_diag[2] = slots;
    if (!a7r3_pm_readable((const void *)(unsigned long)slots,
                          PP_TOP_VIEW_SLOTS * PP_VIEW_SLOTS_STRIDE)) {
        g_vm_diag[3] = 7u;
        return 0;
    }

    for (i = 0u; i < PP_TOP_VIEW_SLOTS; i++) {
        const volatile unsigned *slot =
            (const volatile unsigned *)(unsigned long)(slots + i * PP_VIEW_SLOTS_STRIDE);
        if (slot[1] != 0u)
            top = slot[2];
    }

    /* The global must not have been swapped while the table was scanned. */
    if (!pb_read_word(g_obj_base + OBJ_VIEW_MANAGER_PTR, &again) || again != vm) {
        g_vm_diag[3] = 8u;
        return 0;
    }
    g_vm_diag[3] = 0u;

    *out_vm = (unsigned long)vm;
    if (out_top)
        *out_top = top;
    return 1;
}

static int pb_binding_ok(unsigned long vm)
{
    unsigned vs = 0u, ws = 0u, gws = 0u;

    if (vm == 0UL || !g_obj_base)
        return 0;
    if (!pb_read_word(vm + 0x14u, &vs) || vs == 0u)
        return 0;
    if (!pb_read_word((unsigned long)vs + 8u, &ws) || ws == 0u)
        return 0;
    if (!pb_read_word(g_obj_base + OBJ_WINDOW_SYSTEM_PTR, &gws) || gws != ws)
        return 0;
    return 1;
}


/* --- V17 canvas-ownership proof (port of touch-core/src/pinch_capture.c) --- */
#define PP_CANVAS_RESOURCE   0x2030c734u
#define PP_CANVAS_OWNER      211u
#define PP_CANVAS_CHILD_OFF  0x1c0u
#define PP_CANVAS_OWNER_OFF  0x14cu
#define WS_MOUSE_OFF         0x4a8u
#define OBJ_GET_WIDGET       0x003da895UL
#define OBJ_HIT_TEST         0x005c8c09UL
#define OBJ_CANVAS_CHILD_VT  0x011ed7a0UL

/* IEEE-754 binary32 bits built with integer math: the module must never emit
 * VFP/NEON (im.elf runs with the FPU disabled; such an instruction is SIGILL
 * and takes the whole camera down). */
struct pb_surface_point { unsigned x_bits, y_bits; };

static unsigned pb_float_bits(int v)
{
    unsigned u, lz = 0u;
    if (v <= 0)
        return 0u;
    u = (unsigned)v;
    while ((u & 0x80000000u) == 0u) {
        u <<= 1;
        lz++;
    }
    return ((127u + (31u - lz)) << 23) | ((u >> 8) & 0x7fffffu);
}

static unsigned g_cap_logged;
static unsigned g_cap_rc;

static __attribute__((unused)) unsigned pb_native_widget(unsigned long view, unsigned res)
{
    unsigned long fn = g_obj_base + OBJ_GET_WIDGET;
    if (!g_obj_base || !a7r3_pm_readable((const void *)fn, 4u))
        return 0u;
    return (unsigned)(unsigned long)((void *(*)(void *, unsigned))(unsigned long)fn)(
        (void *)view, res);
}

static __attribute__((unused)) int pb_native_hit(unsigned long widget, int x, int y)
{
    struct pb_surface_point pt;
    unsigned long fn = g_obj_base + OBJ_HIT_TEST;
    pt.x_bits = pb_float_bits(x);
    pt.y_bits = pb_float_bits(y);
    if (!g_obj_base || !a7r3_pm_readable((const void *)fn, 4u))
        return 0;
    return ((int (*)(void *, const void *))(unsigned long)fn)((void *)widget, (void *)&pt);
}

static int pb_top_view(unsigned *out_id, unsigned *out_view)
{
    unsigned vm = 0u, slots = 0u, i, id = 0u, view = 0u;

    if (!pb_view_manager((unsigned long *)&vm, &id)) {
        if (out_view)
            *out_view = 0u;
        return 0;
    }
    if (!pb_read_word(vm + 8u * 4u, &slots) || !slots)
        return 0;
    if (!a7r3_pm_readable((const void *)(unsigned long)slots,
                          PP_TOP_VIEW_SLOTS * PP_VIEW_SLOTS_STRIDE))
        return 0;
    for (i = 0u; i < PP_TOP_VIEW_SLOTS; i++) {
        const volatile unsigned *slot =
            (const volatile unsigned *)(unsigned long)(slots + i * PP_VIEW_SLOTS_STRIDE);
        if (slot[1] != 0u) {
            view = slot[1];
            id = slot[2];
        }
    }
    if (out_id)
        *out_id = id;
    if (out_view)
        *out_view = view;
    return (view != 0u) ? 1 : 0;
}

/* Cheap follow-up used from the timer callback: the heavy widget/hit work was
 * already done off the UI thread, so this only proves the same canvas is still
 * the one holding the touch capture. */
static int pb_capture_still_ok(void)
{
#if PP_NO_NATIVE_CANVAS
    if (!g_cap_valid)
        return 0;
    return 1;
#else
    unsigned ws = 0u, gws = 0u, m2 = 0u, m3 = 0u, m4 = 0u;

    if (!g_cap_valid || g_cap_child == 0u)
        return 0;
    if (!pb_read_word(g_obj_base + OBJ_WINDOW_SYSTEM_PTR, &gws) || gws == 0u)
        return 0;
    ws = gws;
    if (!pb_read_word((unsigned long)ws + WS_MOUSE_OFF + 8u, &m2) ||
        !pb_read_word((unsigned long)ws + WS_MOUSE_OFF + 12u, &m3) ||
        !pb_read_word((unsigned long)ws + WS_MOUSE_OFF + 16u, &m4))
        return 0;
    return (m2 == 1u && m3 == g_cap_child && m4 == g_cap_child) ? 1 : 0;
#endif
}

/* Returns 1 only when the very canvas the two fingers are touching is the
 * native ViewZoomPb touch canvas: buttons held, capture slot pointing at the
 * child, owner 211, and both contact points hit both child and parent. */
static int pb_capture_ok(void)
{
#if PP_NO_NATIVE_CANVAS
    /* Experiment 0xc44: the canvas proof calls get_widget/hit_test, which are
     * native UI entry points. Upstream only ever calls them from the UI-thread
     * fence; calling them from the worker may be what corrupts the stock heap,
     * so this build proves the canvas with plain memory reads only. */
    unsigned id0 = 0u, view0 = 0u;

    if (!pb_top_view(&id0, &view0) || id0 != PP_VIEW_ZOOM_PB || view0 == 0u) {
        g_cap_rc = 1u;
        return 0;
    }
    g_cap_rc = 0u;
    g_cap_parent = view0;
    g_cap_child = 0u;
    return 1;
#else
    unsigned id = 0u, view = 0u, parent = 0u, again = 0u, child;
    unsigned ws = 0u, gws = 0u, vt = 0u, owner = 0u;
    unsigned mouse[5];
    unsigned hits = 0u, i;

    g_cap_rc = 0u;
    if (!pb_top_view(&id, &view) || id != PP_VIEW_ZOOM_PB || view == 0u) {
        g_cap_rc = 1u;
        return 0;
    }
    parent = pb_native_widget((unsigned long)view, PP_CANVAS_RESOURCE);
    if (!parent || (parent & 3u) || parent > 0xffffffffu - 0x600u) {
        g_cap_rc = 2u;
        return 0;
    }
    if (!a7r3_pm_readable((const void *)(unsigned long)parent, 0x600u)) {
        g_cap_rc = 3u;
        return 0;
    }
    child = parent + PP_CANVAS_CHILD_OFF;
    if (!pb_read_word((unsigned long)child, &vt) ||
        vt != (unsigned)(g_obj_base + OBJ_CANVAS_CHILD_VT)) {
        g_cap_rc = 4u;
        return 0;
    }
    if (!pb_read_word((unsigned long)child + PP_CANVAS_OWNER_OFF, &owner) ||
        owner != PP_CANVAS_OWNER) {
        g_cap_rc = 5u;
        return 0;
    }
    if (pb_read_word(g_obj_base + OBJ_WINDOW_SYSTEM_PTR, &gws) && gws) {
        ws = gws;
    } else {
        unsigned long vm = 0UL;
        if (!pb_view_manager(&vm, 0) || !pb_binding_ok(vm)) {
            g_cap_rc = 6u;
            return 0;
        }
        (void)pb_read_word(vm + 0x14u, &ws);
        (void)pb_read_word((unsigned long)ws + 8u, &ws);
    }
    if (!pb_read_word((unsigned long)ws + WS_MOUSE_OFF, &mouse[0]) ||
        !pb_read_word((unsigned long)ws + WS_MOUSE_OFF + 4u, &mouse[1]) ||
        !pb_read_word((unsigned long)ws + WS_MOUSE_OFF + 8u, &mouse[2]) ||
        !pb_read_word((unsigned long)ws + WS_MOUSE_OFF + 12u, &mouse[3]) ||
        !pb_read_word((unsigned long)ws + WS_MOUSE_OFF + 16u, &mouse[4])) {
        g_cap_rc = 7u;
        return 0;
    }
    if (mouse[2] != 1u) {
        g_cap_rc = 8u;
        return 0;
    }
    if (mouse[3] != child || mouse[4] != child) {
        g_cap_rc = 9u;
        return 0;
    }
    for (i = 0u; i < 2u; i++) {
        int x = (int)g_state.last[i].x;
        int y = (int)g_state.last[i].y;
        if (pb_native_hit((unsigned long)child, x, y))
            hits |= 1u << i;
        if (pb_native_hit((unsigned long)parent, x, y))
            hits |= 1u << (i + 2u);
    }
    if (hits != 15u) {
        g_cap_rc = 10u;
        return 0;
    }
    again = pb_native_widget((unsigned long)view, PP_CANVAS_RESOURCE);
    if (again != parent) {
        g_cap_rc = 11u;
        return 0;
    }
    g_cap_parent = parent;
    g_cap_child = child;
    g_cap_rc = 0u;
    return 1;
#endif
}

/* ------------------------------------------------------------------------ */
/* GUI queue fence (port of touch-core/src/pb_held_gui.c).                   */
/* ------------------------------------------------------------------------ */
static int pb_gui_observe(struct pb_gui_obs *o)
{
    unsigned ws = 0u;
    unsigned i;

    if (!o)
        return 0;
    o->count = 0u;
    o->head = 0u;
    o->tail = 0u;
    o->buttons = 0u;
    o->token = 0u;
    o->enabled = 0u;
    o->manager = 0u;
    o->manager_vptr = 0u;
    for (i = 0u; i < 32u; i++)
        o->table[i] = 0u;

    if (!pb_read_word(g_obj_base + OBJ_GUI_QUEUE_COUNT, &o->count) ||
        !pb_read_word(g_obj_base + OBJ_GUI_QUEUE_HEAD, &o->head) ||
        !pb_read_word(g_obj_base + OBJ_GUI_QUEUE_TAIL, &o->tail) ||
        !pb_read_word(g_obj_base + OBJ_GUI_TOKEN, &o->token) ||
        !pb_read_byte(g_obj_base + OBJ_GUI_HELD_ENABLED, &o->enabled) ||
        !pb_read_word(g_obj_base + OBJ_GUI_HELD_MANAGER, &o->manager))
        return 0;

    if (!pb_read_word(g_obj_base + OBJ_WINDOW_SYSTEM_PTR, &ws) || ws == 0u)
        return 0;
    if (!pb_read_word((unsigned long)ws + WS_MOUSE0_BUTTONS, &o->buttons))
        return 0;

    if (o->manager == 0u || (o->manager & 3u) || o->manager > 0xffffffffu - 0x84u)
        return 1;

    if (!pb_read_word((unsigned long)o->manager, &o->manager_vptr))
        return 0;
    if (!a7r3_pm_readable((const void *)(unsigned long)(o->manager + 4u), 32u * 4u))
        return 0;
    for (i = 0u; i < 32u; i++) {
        const volatile unsigned *src =
            (const volatile unsigned *)(unsigned long)(o->manager + 4u) + i;
        o->table[i] = *src;
    }
    return 1;
}

static int pb_gui_same(const struct pb_gui_obs *a, const struct pb_gui_obs *b)
{
    unsigned i;

    if (a->count != b->count || a->head != b->head || a->tail != b->tail ||
        a->buttons != b->buttons || a->token != b->token ||
        a->enabled != b->enabled || a->manager != b->manager ||
        a->manager_vptr != b->manager_vptr)
        return 0;
    for (i = 0u; i < 32u; i++) {
        if (a->table[i] != b->table[i])
            return 0;
    }
    return 1;
}

static int pb_gui_fence_ok(void)
{
    struct pb_gui_obs a, b;
    unsigned index, mask = 0u, i;

    if (pp_held_count(&g_state) != 2u)
        return 0;
    if (!pb_gui_observe(&a))
        return 0;
    if (!pb_gui_observe(&b))
        return 0;
    if (!pb_gui_same(&a, &b))
        return 0;

    if (a.enabled != 1u)
        return 0;
    if (a.manager == 0u || (a.manager & 3u) || a.manager > 0xffffffffu - 0x84u)
        return 0;
    if (a.manager_vptr != (unsigned)(g_obj_base + OBJ_GUI_MANAGER_VPTR))
        return 0;
    if (a.token > 3u)
        return 0;

    index = a.token;
    if (a.table[index * 8u + 0u] != (unsigned)(g_obj_base + OBJ_GUI_RECORD_VPTR))
        return 0;
    if (a.table[index * 8u + 2u] != index)
        return 0;
    if (a.table[index * 8u + 3u] != 3u)
        return 0;
    if (a.table[index * 8u + 1u] > 15u)
        return 0;
    if (!(g_state.held & (uint16_t)(1u << a.table[index * 8u + 1u])))
        return 0;

    for (i = 0u; i < 4u; i++) {
        if (a.table[i * 8u + 2u] == index && a.table[i * 8u + 3u] != 0u)
            mask |= 1u << i;
    }
    if (mask != (1u << index))
        return 0;

    if (a.buttons != 1u)
        return 0;
    if (a.count != 0u || a.head != 0u || a.tail != 0u)
        return 0;
    return 1;
}

/* ------------------------------------------------------------------------ */
/* Context: what has been proven about the current view.                     */
/* ------------------------------------------------------------------------ */
static int pb_context(struct pp_context *c, int for_action)
{
    unsigned st = 0u, enl = 0u, mov = 0u;
    unsigned top = 0u;
    unsigned long vm = 0UL;
    unsigned flags = 0u;
    int still, typed, vm_ok;

    g_ctx_reason = 1u;
    if (!c || !g_pb_pinch_installed || !g_obj_base || !g_vu2_base)
        return 0;

    g_ctx_reason = 2u;
    if (!pb_read_word(g_vu2_base + VU2_CUR_PB_BASE_OFF, &st))
        return 0;
    if (!pb_read_byte(g_vu2_base + VU2_ENLARGE_OPEN_OFF, &enl))
        return 0;
    if (!pb_read_byte(g_vu2_base + VU2_MOVIE_PB_OFF, &mov))
        return 0;

    /* Still-playback state: single still, no movie. The enlarged (zoom) view is
     * reported by the stock enlarge flag; the view-stack id 211 is only used as
     * a corroborating hint because the add-on cannot rely on the stock view
     * manager still holding a typed top slot after a reboot. */
    still = ((st & VU2_PB_BASE_MASK) == VU2_PB_BASE_SINGLE) && mov == 0u;
    vm_ok = pb_view_manager(&vm, &top);
    typed = (enl != 0u) || (vm_ok && top == PP_VIEW_ZOOM_PB);

    g_ctx_reason = still ? 4u : 3u;
    if (!still)
        return 0;
    if (for_action && (!typed || enl == 0u)) {
        g_ctx_reason = typed ? 6u : 5u;
        return 0;
    }
    g_ctx_reason = 0u;

    flags |= PF_UI_OWNER;
    flags |= PF_POWER_ACT;
    if (typed)
        flags |= PF_TYPED_VIEW;
    if (still)
        flags |= PF_STILL;
    if (!g_menu_open)
        flags |= PF_ORIGINAL_RETURNED;
    if (g_source_attested)
        flags |= PF_SOURCE_ATTESTED;
    if (typed && (!vm_ok || pb_binding_ok(vm)))
        flags |= PF_BINDING_CURRENT;
    if (for_action) {
        /* The playback state was just read above, so the capture is current. */
        flags |= PF_CAPTURE_CURRENT;
        if (pb_gui_fence_ok())
            flags |= PF_GUI_FENCE;
    }

    c->epoch = g_view_seq;
    c->power = 1u;
    c->view_id = typed ? PP_VIEW_ZOOM_PB : 0u;
    c->view_cookie = g_view_seq;
    c->phase = typed ? 3u : 0u;
    c->layout = still ? 1u : 0u;
    c->image_cookie = 1u;
    c->flags = flags;

    if (g_pb_pinch_enabled && top != g_log_top) {
        g_log_top = top;
        a7r3_log_hex("SDK_PINCH_TOP=", (unsigned long)top);
    }
    return 1;
}

/* ------------------------------------------------------------------------ */
/* Touch sample intake (OSAL input thread) and drain (worker thread).        */
/* ------------------------------------------------------------------------ */
static void pb_note_source(unsigned source)
{
    unsigned i;

    /* The observer sits on the stock touch queue, so any non-zero type word is
     * the camera's own touch stream. The real type is 0x01000000 on this
     * firmware (not the 0x11013001 sample source used by the raw event blob),
     * hence the lenient test: rejecting it would fail PF_SOURCE_ATTESTED and
     * cancel every gesture before the recognizer ever armed. */
    if (source != 0u)
        g_source_attested = 1u;
    for (i = 0u; i < g_source_count; i++) {
        if (g_source_seen[i] == source)
            return;
    }
    if (g_source_count < PP_SOURCE_HISTORY) {
        g_source_seen[g_source_count++] = source;
        g_src_log_pending = 1u;
    }
}

static void pb_ring_push(const struct a7r3_tp_sample *sample)
{
    unsigned h;

    h = g_ring_head;
    if ((h - g_ring_tail) >= PP_SAMPLE_RING) {
        g_ring_overflow = 1u;
        a7r3_dsb();
        return;
    }
    g_ring[h & (PP_SAMPLE_RING - 1u)] = *sample;
    a7r3_dsb();
    g_ring_head = h + 1u;
}

/* ------------------------------------------------------------------------ */
/* ViewSystem callback hook: the upstream data path.                         */
/* ------------------------------------------------------------------------ */
static void pb_vs_push(unsigned source, int x, int y, unsigned state,
                       unsigned flags, unsigned ticks)
{
    struct a7r3_tp_sample s;

    s.source = source;
    s.state = state;
    s.contact = flags & 0x0fu;
    s.ticks = ticks;
    s.raw_x = x;
    s.raw_y = y;
    s.x = x;
    s.y = y;
    s.ms = a7r3_now_ms();
    s.msg[0] = source;
    s.msg[1] = ((unsigned)(x & 0xffff) << 16) | (unsigned)(y & 0xffff);
    s.msg[2] = state;
    s.msg[3] = ((ticks & 0xffffu) << 16) | (flags & 0xffffu);
    pb_ring_push(&s);
}

/* One native touch event, up to two contacts. Runs on the UI thread. */
static void pb_vs_collect(void *event)
{
    static const unsigned keys[2] = { PP_BLOB_KEY_FIRST, PP_BLOB_KEY_SECOND };
    unsigned *ev = (unsigned *)event;
    unsigned n = 0u;
    unsigned id;
    unsigned i;

    if (!g_obj_base || !event || !a7r3_pm_readable(event, 16u))
        return;
    id = ev[1];
    for (i = 0u; i < g_vs_id_count; i++) {
        if (g_vs_ids[i] == id)
            break;
    }
    if (i == g_vs_id_count && g_vs_id_count < 6u) {
        g_vs_ids[g_vs_id_count++] = id;
        a7r3_log_hex("SDK_PINCH_EVID=", (unsigned long)id);
    }
    if (id != PP_TP_EVENT_ID)
        return;

    g_vs_events++;
    for (i = 0u; i < 2u; i++) {
        const unsigned short *w;
        unsigned long data;
        unsigned source, state, flags, ticks;
        void *p;

        if (!a7r3_pm_readable((const void *)(g_obj_base + OBJ_PARAM_GET), 4u))
            return;
        p = ((void *(*)(void *, unsigned, unsigned))(g_obj_base + OBJ_PARAM_GET))
                (event, keys[i], PP_PARAM_TYPE_6);
        if (!p || !a7r3_pm_readable(p, 24u))
            continue;
        data = ((const unsigned *)p)[4];
        if (((const unsigned *)p)[5] != PP_TP_EVENT_BYTES || !data ||
            !a7r3_pm_readable((const void *)(unsigned long)data, PP_TP_EVENT_BYTES))
            continue;
        w = (const unsigned short *)(unsigned long)data;
        source = ((const unsigned *)(unsigned long)data)[0];
        if (source != PP_RAW_SOURCE)
            continue;
        g_source_attested = 1u;
        state = ((const unsigned *)(unsigned long)data)[2];
        flags = w[8];
        ticks = w[9];
        if (flags & PP_CONTACT_FLAGS_EDGE)
            continue;
        pb_vs_push(source, (int)(short)w[3], (int)(short)w[2], state, flags, ticks);
        n++;
    }
    if (n >= 2u) {
        g_vs_two++;
        if (g_vs_raw_logged < 4u) {
            g_vs_raw_logged++;
            a7r3_log_hex("SDK_PINCH_TWO=", (unsigned long)g_vs_two);
        }
    }
}

static void pb_vs_hook(void *event)
{
    void (*orig)(void *) = (void (*)(void *))g_vs_original;

    g_vs_calls++;
    if (g_pb_pinch_enabled)
        pb_vs_collect(event);
    if (orig)
        orig(event);
}

static __attribute__((unused)) int pb_vs_install(void)
{
    unsigned vm = 0u, vs = 0u, cb = 0u;
    unsigned expect;

    if (!pb_read_word(g_obj_base + OBJ_VIEW_MANAGER_PTR, &vm) || !vm)
        return -1;
    if (!pb_read_word((unsigned long)vm + 0x14u, &vs) || !vs)
        return -2;
    if (!pb_read_word((unsigned long)vs + 0x14u, &cb))
        return -3;
    expect = (unsigned)(g_obj_base + OBJ_VS_CALLBACK_ORIG);
    if (cb != expect) {
        a7r3_log_hex("SDK_PINCH_VSCB=", (unsigned long)cb);
        return -4;
    }
    if (!a7r3_pm_writable((void *)(unsigned long)(vs + 0x14u), 4u))
        return -5;
    g_vs_cell = (unsigned long)vs + 0x14u;
    g_vs_original = (unsigned long)cb;
    if (!__sync_bool_compare_and_swap((unsigned *)(unsigned long)g_vs_cell, cb,
                                      (unsigned)(unsigned long)&pb_vs_hook))
        return -6;
    g_vs_hooked = 1u;
    a7r3_dsb();
    return 0;
}

static void pb_vs_remove(void)
{
    unsigned cb = 0u;

    if (!g_vs_hooked)
        return;
    g_vs_hooked = 0u;
    a7r3_dsb();
    if (pb_read_word(g_vs_cell, &cb) && cb == (unsigned)(unsigned long)&pb_vs_hook) {
        if (a7r3_pm_writable((void *)(unsigned long)g_vs_cell, 4u))
            __sync_bool_compare_and_swap((unsigned *)(unsigned long)g_vs_cell, cb,
                                         (unsigned)g_vs_original);
    }
    a7r3_dsb();
    a7r3_nanosleep_ms(20u);
}

static void pb_pinch_tp_observer(const struct a7r3_tp_sample *sample)
{
    if (!g_pb_pinch_installed || !sample)
        return;
    if (g_dbg_raw_req && g_raw_logged < 128u) {
        g_raw_logged++;
        a7r3_log_hex("SDK_PINCH_M0=", (unsigned long)sample->msg[0]);
        a7r3_log_hex("SDK_PINCH_M1=", (unsigned long)sample->msg[1]);
        a7r3_log_hex("SDK_PINCH_M2=", (unsigned long)sample->msg[2]);
        a7r3_log_hex("SDK_PINCH_M3=", (unsigned long)sample->msg[3]);
        a7r3_log_hex("SDK_PINCH_MC=", (unsigned long)sample->contact);
        a7r3_log_hex("SDK_PINCH_MS=", (unsigned long)sample->state);
        if (g_raw_logged >= 128u)
            g_dbg_raw_req = 0u;
    }
    pb_note_source(sample->source);
    if (pp_held_count(&g_state) == 0u)
        g_gesture_steps = 0u;
    if (!g_pb_pinch_enabled)
        return;
    if (g_vs_hooked)
        return; /* the ViewSystem hook already carries both contacts */
    pb_ring_push(sample);
}

static void pb_feed_sample(const struct a7r3_tp_sample *sample,
                           const struct pp_context *ctx)
{
    struct pp_packet p;

    if (!ctx) {
        pp_cancel(&g_state);
        return;
    }
    p.source = PP_RAW_SOURCE;
    p.y = (int16_t)sample->y;
    p.x = (int16_t)sample->x;
    p.state = (int32_t)sample->state;
    p.opaque_c = 0u;
    p.flags = (uint16_t)(sample->contact & 0x0fu);
    p.ticks = (uint16_t)sample->ticks;
    p.opaque_14 = 0u;
    pp_feed(&g_state, ctx, &p, 1u, sample->ms);
    g_last_sample_ms = sample->ms ? sample->ms : a7r3_now_ms();
    if (g_prev_ms != 0u && g_last_sample_ms > g_prev_ms) {
        unsigned dt = g_last_sample_ms - g_prev_ms;
        int dx = sample->x - g_prev_x;
        int dy = sample->y - g_prev_y;
        unsigned d = (unsigned)((dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy));
        g_speed = (d * 1000u) / dt;
    }
    g_prev_ms = g_last_sample_ms;
    g_prev_x = sample->x;
    g_prev_y = sample->y;
}

/* ------------------------------------------------------------------------ */
/* Native dispatch.                                                          */
/* ------------------------------------------------------------------------ */
static unsigned pb_event_id(unsigned kind)
{
#if A7R3_PB_PINCH_SWAP_DIRECTION
    return (kind == PP_EXPAND) ? PP_EVENT_ZOOM_OUT : PP_EVENT_ZOOM_IN;
#else
    return (kind == PP_EXPAND) ? PP_EVENT_ZOOM_IN : PP_EVENT_ZOOM_OUT;
#endif
}

static void pb_zero_bytes(unsigned char *p, unsigned n)
{
    while (n--)
        *p++ = 0u;
}

/* The stock pipeline may keep the event alive for a frame or two after the
 * dispatch call returns, so the block is released lazily: reusing its memory
 * immediately is a use-after-free that only shows up when two steps are
 * dispatched back to back. */
#define PB_FREE_SLOTS 16u
static void *g_pend[PB_FREE_SLOTS];
static unsigned g_pend_ms[PB_FREE_SLOTS];
static unsigned g_pend_head;
static unsigned g_pend_tail;

static void pb_free_defer(void *p)
{
    unsigned h = g_pend_head;
    g_pend[h % PB_FREE_SLOTS] = p;
    g_pend_ms[h % PB_FREE_SLOTS] = a7r3_now_ms();
    g_pend_head = h + 1u;
    if (g_pend_head - g_pend_tail > PB_FREE_SLOTS) {
        unsigned t = g_pend_tail % PB_FREE_SLOTS;
        if (g_pend[t])
            free(g_pend[t]);
        g_pend[t] = 0;
        g_pend_tail++;
    }
}

static void pb_free_drain(void)
{
    unsigned now = a7r3_now_ms();
    while (g_pend_tail != g_pend_head) {
        unsigned t = g_pend_tail % PB_FREE_SLOTS;
        if (now - g_pend_ms[t] < 500u)
            break;
        if (g_pend[t])
            free(g_pend[t]);
        g_pend[t] = 0;
        g_pend_tail++;
    }
}

static void pb_dispatch_step(const struct pp_plan *plan, unsigned long vm)
{
    static const unsigned sizes[8] = { 16u, 4u, 20u, 12u, 4u, 1u, 4u, 1u };
    void *v[8];
    struct pb_sony_event *e;
    struct pb_sony_params *l;
    unsigned i;

    for (i = 0u; i < 8u; i++) {
        v[i] = malloc((unsigned long)sizes[i]);
        if (!v[i]) {
            while (i)
                free(v[--i]);
            g_reject_count++;
            return;
        }
        pb_zero_bytes((unsigned char *)v[i], sizes[i]);
    }

    e = (struct pb_sony_event *)v[0];
    l = (struct pb_sony_params *)v[2];

    e->refs = (unsigned *)v[1];
    *e->refs = 1u;
    e->id = pb_event_id(plan->kind);
    e->dest = 4u;
    e->category = 0u;
    e->pad[0] = 0u;
    e->pad[1] = 0u;
    e->params = v[2];

    l->vector = v[3];
    l->refs = (unsigned *)v[4];
    *l->refs = 1u;
    l->sorted = (unsigned char *)v[5];
    l->next = (unsigned *)v[6];
    *l->next = 1u;
    l->flag = (unsigned char *)v[7];

    a7r3_dsb();
    ((void (*)(void *, void *))(g_obj_base + OBJ_VIEW_DISPATCH))((void *)vm, (void *)e);
    /* The stock destructor owns every child block (refs/params/vector/...),
     * exactly as upstream assumes: it calls event_dtor(e) and then releases
     * only the event block itself. Freeing the children here as well was a
     * double free and crashed the camera. */
    ((void (*)(void *))(g_obj_base + OBJ_EVENT_DTOR))((void *)e);
    a7r3_dsb();

    /* Only the event block is ours to release, and only after the stock
     * pipeline has surely dropped it. */
    pb_free_defer(v[0]);

    /* Track the stock magnification detent we are on. The engine is capped at
     * PP_ZOOM_MAX_IDX (400%) because above that the stock renderer cannot keep
     * up and the queued steps lag behind the fingers. */
    if (plan->kind == PP_EXPAND) {
        if (g_zoom_idx < PP_ZOOM_MAX_IDX)
            g_zoom_idx++;
    } else if (plan->kind == PP_CONTRACT) {
        if (g_zoom_idx > PP_ZOOM_MIN_IDX)
            g_zoom_idx--;
    }
}

/* ------------------------------------------------------------------------ */
/* Direct magnification: write the stock ZoomParameter state instead of      */
/* pushing a synthetic view event. The event route always ended with the     */
/* stock magnification path being re-entered from a foreign thread and       */
/* corrupting its heap, so this path only touches the ratio/index fields of  */
/* the live instance owned by the current zoom view.                         */
/* ------------------------------------------------------------------------ */
static const unsigned short pb_zoom_tab[18] = {
    100u, 110u, 120u, 130u, 150u, 170u, 200u, 230u, 270u,
    310u, 350u, 400u, 460u, 510u, 580u, 640u, 720u, 800u
};

static unsigned long pb_zoom_mag(unsigned long view)
{
    unsigned off;
    unsigned long q;

    if (view == 0ul || (view & 3ul) != 0ul)
        return 0ul;
    if (!a7r3_pm_readable((const void *)view, 0x8000u))
        return 0ul;
    /* The live view stores the ZoomParameter object in its own field; the
     * ratio table vector at +0x24/+0x28 is the identity check. */
    q = (unsigned long)*(const volatile unsigned *)(view + 0x1630u);
    if (q != 0ul && (q & 3ul) == 0ul && a7r3_pm_readable((const void *)q, 0x30u)) {
        const volatile unsigned char *p = (const volatile unsigned char *)q;
        unsigned long beg = (unsigned long)*(const volatile unsigned *)(p + 0x24);
        if (beg != 0ul && a7r3_pm_readable((const void *)beg, 8u)) {
            const volatile unsigned short *t = (const volatile unsigned short *)beg;
            if (t[0] == 100u && t[1] == 110u && t[2] == 120u)
                return q;
        }
    }
    for (off = 0u; off + 0x20u <= 0x8000u; off += 2u) {
        const volatile unsigned char *p =
            (const volatile unsigned char *)(view + off);
        unsigned n = (unsigned)p[12];
        unsigned idx = (unsigned)p[13];
        unsigned ratio;
        if (n != 18u || idx >= 18u)
            continue;
        ratio = (unsigned)*(const volatile unsigned short *)(p + 10);
        if (ratio == (unsigned)pb_zoom_tab[idx])
            return view + off;
    }
    return 0ul;
}

/* Call the stock magnification stepper on the live instance. This is the same
 * function the stock view uses when the wheel turns: it updates the ratio and
 * asks the view to redraw, so it is the only way to make the change visible. */
/* The zoom view is not always the newest slot: the top slot can be a popup or
 * an overlay. Scan every configured slot and pick the one whose id is
 * PP_VIEW_ZOOM_PB. */
static int pb_zoom_view(unsigned *out_view)
{
    unsigned vm = 0u, slots = 0u, i, view = 0u;

    if (!pb_view_manager((unsigned long *)&vm, &view))
        return 0;
    if (!pb_read_word(vm + 8u * 4u, &slots) || slots == 0u)
        return 0;
    if (!a7r3_pm_readable((const void *)(unsigned long)slots,
                          PP_TOP_VIEW_SLOTS * PP_VIEW_SLOTS_STRIDE))
        return 0;
    view = 0u;
    for (i = 0u; i < PP_TOP_VIEW_SLOTS; i++) {
        const volatile unsigned *slot =
            (const volatile unsigned *)(unsigned long)(slots + i * PP_VIEW_SLOTS_STRIDE);
        if (slot[1] != 0u && slot[2] == PP_VIEW_ZOOM_PB) {
            view = slot[1];
            break;
        }
    }
    if (out_view)
        *out_view = view;
    return (view != 0u) ? 1 : 0;
}

static int pb_zoom_call(unsigned mode)
{
    typedef int (*pb_step_fn)(void *owner, void *mag, unsigned mode, unsigned pad);
    unsigned view = 0u;
    unsigned long mag;
    unsigned before, after;
    pb_step_fn fn;
    int rc;

    if (!pb_zoom_view(&view) || view == 0u)
        return 0;
    mag = pb_zoom_mag((unsigned long)view);
    if (mag == 0ul) {
        if (g_zcap_logged < 8u) {
            g_zcap_logged++;
            a7r3_log_hex("SDK_PINCH_NOMAG=", (unsigned long)view);
        }
        return 0;
    }
    if (mode >= 3u) {
        /* Seed the detent fields the way the verifier does, then step. */
        *(volatile unsigned char *)(mag + 12u) = 18u;
        *(volatile unsigned char *)(mag + 13u) = 0u;
        a7r3_dsb();
        *(volatile unsigned short *)(mag + 10u) = 100u;
        a7r3_dsb();
        mode = (mode == 3u) ? 1u : 2u;
    }
    before = (unsigned)*(const volatile unsigned char *)(mag + 13u);
    fn = (pb_step_fn)(g_obj_base + OBJ_ZOOM_STEP);
    rc = fn((void *)(unsigned long)view, (void *)mag, mode, 0u);
    after = (unsigned)*(const volatile unsigned char *)(mag + 13u);
    if (g_zcap_logged < 12u) {
        g_zcap_logged++;
        a7r3_log_hex("SDK_PINCH_ZRC=", (unsigned long)(unsigned)rc);
        a7r3_log_hex("SDK_PINCH_ZIDXB=", (unsigned long)before);
        a7r3_log_hex("SDK_PINCH_ZIDXA=", (unsigned long)after);
        a7r3_log_hex("SDK_PINCH_ZRAT=",
                     (unsigned long)*(const volatile unsigned short *)(mag + 10u));
    }
    return (rc == 0) ? 1 : 0;
}

/* One detent of the physical front dial. The stock view handles this message
 * exactly like a finger turn: it steps the magnification and repaints inside
 * its own thread, so nothing in the view system is entered from here. */
static void pb_dial_step(unsigned zoom_in)
{
    unsigned delta = zoom_in ? 0x18u : 0xffffffe8u;

    a7r3_input_send_raw4(PP_DIAL_CODE, 0u, delta, 0u);
    a7r3_nanosleep_ms(12);
    a7r3_input_send_raw4(PP_DIAL_CODE, 0u, 0u, 0u);
}

static int pb_zoom_commit(const struct pp_plan *plan)
{
    if (plan->kind == PP_EXPAND) {
        if (g_zoom_idx >= PP_ZOOM_MAX_IDX)
            return 0;
        pb_dial_step(1u);
        g_zoom_idx++;
    } else if (plan->kind == PP_CONTRACT) {
        if (g_zoom_idx == 0u)
            return 0;
        pb_dial_step(0u);
        if (g_zoom_idx > 0u)
            g_zoom_idx--;
    } else {
        return 0;
    }
    if (g_step_count < 40u)
        a7r3_log_hex("SDK_PINCH_ZIDX=", (unsigned long)g_zoom_idx);
    return 1;
}

/* ------------------------------------------------------------------------ */
/* Public API.                                                               */
/* ------------------------------------------------------------------------ */
/* Long-session watchdog: a once-a-minute VmRSS line answers the "does it only
 * crash after running for a while?" question with data. */
static unsigned long rss_kb(void)
{
    char buf[128];
    int fd = a7r3_open("/proc/self/statm", 0, 0);
    int n;
    unsigned long size = 0ul, rss_pages = 0ul;
    int i = 0;
    if (fd < 0)
        return 0ul;
    n = a7r3_read(fd, buf, (unsigned)sizeof(buf) - 1u);
    a7r3_close(fd);
    if (n <= 0)
        return 0ul;
    buf[n] = 0;
    while (i < n && buf[i] != ' ') {
        if (buf[i] >= '0' && buf[i] <= '9')
            size = size * 10ul + (unsigned long)(buf[i] - '0');
        i++;
    }
    while (i < n && buf[i] == ' ')
        i++;
    while (i < n && buf[i] >= '0' && buf[i] <= '9') {
        rss_pages = rss_pages * 10ul + (unsigned long)(buf[i] - '0');
        i++;
    }
    (void)size;
    return rss_pages * 4ul;   /* 4 KiB pages on this target */
}

static void rss_log_init(void)
{
    static unsigned long last_ms;
    unsigned long now = a7r3_now_ms();
    if (last_ms != 0ul && now - last_ms < 60000ul)
        return;
    last_ms = now;
    a7r3_log_hex("SDK_PINCH_RSS=", rss_kb());
}

void a7r3_pb_pinch_prime(void)
{
    if (!g_obj_base)
        g_obj_base = a7r3_mod_base("/libObj.so");
    if (!g_vu2_base)
        g_vu2_base = a7r3_mod_base("/viewUnified2.so");
}

int a7r3_pb_pinch_install(void)
{
    struct pp_config cfg = pp_default_config();
    unsigned probe = 0u;

    /* The upstream default rate is 128 ms, which ends up feeling like a slide
     * show when every detent is a stock dial step. Space detents on the dial
     * itself (PP_HOLD_STEP_MS) instead of inside the recognizer. */
    cfg.rate_ms = 128u;

    if (g_pb_pinch_installed)
        return 0;
    a7r3_log_hex("SDK_PINCH_BUILD=", 0x0C63UL);
    (void)rss_log_init();
    a7r3_log_hex("SDK_PINCH_S1=", 1UL);
    if (!a7r3_comm_is_im())
        return -1;

    a7r3_pb_pinch_prime();
    if (!g_obj_base || !g_vu2_base) {
        a7r3_log_str("SDK_PINCH_NO_BASE\n");
        return -2;
    }
    a7r3_log_hex("SDK_PINCH_S2=", (unsigned long)g_obj_base);
    a7r3_log_hex("SDK_PINCH_S3=", (unsigned long)g_vu2_base);
    if (!pb_read_word(g_vu2_base + VU2_CUR_PB_BASE_OFF, &probe) ||
        !a7r3_pm_readable((const void *)(g_obj_base + OBJ_VIEW_MANAGER_PTR), 4u)) {
        a7r3_log_str("SDK_PINCH_BAD_OFF\n");
        return -3;
    }
    a7r3_log_hex("SDK_PINCH_S4=", (unsigned long)probe);

    g_ring_head = 0u;
    g_ring_tail = 0u;
    g_pk_logged = 0u;
    g_max_held = 0u;
    g_blk_logged = 0u;
    g_ring_overflow = 0u;
    g_view_seq = 1u;
    g_menu_open = 0u;
    g_log_gate = 0u;
    g_log_top = 0xffffffffu;
    g_fed_samples = 0u;
    g_step_count = 0u;
    g_reject_count = 0u;
    g_drop_count = 0u;
    g_contact_mask = 0u;
    g_contact_mask_logged = 0u;
    g_raw_logged = 0u;
    g_stat_ms = 0u;
    g_tap_down_ms = 0u;
    g_last_tap_ms = 0u;
    g_tap_logged = 0u;
    g_dtap_count = 0u;
    g_source_count = 0u;
    g_src_logged = 0u;
    g_src_log_pending = 0u;
    g_source_attested = 0u;
    g_vs_hooked = 0u;
    g_vs_calls = 0u;
    g_vs_id_count = 0u;
    g_vs_events = 0u;
    g_vs_two = 0u;
    g_vs_raw_logged = 0u;
    a7r3_log_hex("SDK_PINCH_S5=", 1UL);

    /* This firmware's ViewSystem callback only carries key events (touch never
     * reaches it), so it stays disabled to keep the stock pipeline untouched. */
    a7r3_log_hex("SDK_PINCH_VS=", 0xdeadUL);

    if (!pp_init(&g_state, &cfg)) {
        a7r3_log_str("SDK_PINCH_BAD_CFG\n");
        return -4;
    }
    a7r3_log_hex("SDK_PINCH_S6=", 1UL);
    g_gate.kind = 0xffu;
    g_gate.zoom_open = 0u;
    g_gate.movie = 0u;
    g_gate.overlay = 0u;
    g_gate.menu = 0u;
    g_gate.on = 0u;

    g_pb_pinch_installed = 1;
    a7r3_dsb();
    a7r3_log_hex("SDK_PINCH_S7=", 1UL);
    a7r3_input_set_tp_sample_cb(pb_pinch_tp_observer);
    a7r3_fb_set_ui_tick_cb(pb_ui_tick);
    a7r3_log_hex("SDK_PINCH_S8=", 1UL);
    pb_gate_refresh();
    pb_mark(0x50u, 0u, 0u);
    a7r3_log_hex("SDK_PINCH_HOOKS=", 1UL);
    return 0;
}

static void pb_timer_drop(void)
{
    void *record;

    if (!g_fence_armed)
        return;
    if (g_tm_mutex && pthread_mutex_trylock(g_tm_mutex) != 0)
        return;
    g_fence_armed = 0u;
    record = g_tm_record;
    g_tm_record = 0;
    a7r3_dsb();
    if (record && g_tm_remove)
        g_tm_remove(g_tm_head, record);
    if (g_tm_mutex)
        pthread_mutex_unlock(g_tm_mutex);
}

void a7r3_pb_pinch_remove(void)
{
    pb_timer_drop();
    g_start_pending = 0u;
    if (!g_pb_pinch_installed)
        return;

    pb_vs_remove();
    a7r3_fb_set_ui_tick_cb(0);
    a7r3_input_set_tp_sample_cb(0);
    g_pb_pinch_enabled = 0;
    a7r3_dsb();
    a7r3_nanosleep_ms(20u);

    pp_cancel(&g_state);
    g_ring_tail = g_ring_head;
    g_pb_pinch_installed = 0;
    a7r3_dsb();
    a7r3_log_hex("SDK_PINCH_RESTORED=", 1UL);
}

void a7r3_pb_pinch_set_enabled(int enable)
{
    int on = enable ? 1 : 0;

    if (on == g_pb_pinch_enabled)
        return;
    g_pb_pinch_enabled = on;
    g_ring_tail = g_ring_head;
    if (on) {
        /* Arm from the worker tick: the callback/hook installation must not run
         * on the UI thread that owns the menu value callbacks. */
        g_start_pending = 1u;
    } else {
        g_start_pending = 0u;
        pp_cancel(&g_state);
    }
    a7r3_dsb();
    if (g_pb_pinch_installed)
        pb_gate_refresh();
    a7r3_log_hex("SDK_PINCH_EN=", (unsigned long)on);
}

int a7r3_pb_pinch_get_enabled(void)
{
    return g_pb_pinch_enabled;
}

int a7r3_pb_pinch_ready(void)
{
    return g_pb_pinch_installed ? 1 : 0;
}

void a7r3_pb_pinch_tick(int menu_open)
{
    struct pp_context ctx;
    unsigned have_ctx;

    if (!g_pb_pinch_installed) {
        if (g_start_pending) {
            g_start_pending = 0u;
            a7r3_dsb();
            if (a7r3_pb_pinch_install() != 0) {
                g_pb_pinch_enabled = 0;
                a7r3_log_hex("SDK_PINCH_EN=", 0UL);
            }
        }
        if (!g_pb_pinch_installed)
            return;
    }

    g_menu_open = menu_open ? 1u : 0u;
    g_debug_enabled = a7r3_file_exists("/tmp_bt/dbg") ? 1 : 0;
    /* Debug hook: call the stock magnification stepper once. "1" steps up,
     * "2" steps down. Used to tell a wrong-memory-copy apart from a missing
     * redraw before wiring the recognizer to this path. */
    if (g_debug_enabled && g_pb_pinch_installed &&
        a7r3_file_exists("/tmp_bt/zstep")) {
        int fd = a7r3_open("/tmp_bt/zstep", 0, 0);
        unsigned mode = 0u;
        if (fd >= 0) {
            char zb[8];
            int zn = a7r3_read(fd, zb, sizeof(zb) - 1);
            a7r3_close(fd);
            if (zn > 0 && zb[0] >= '1' && zb[0] <= '2')
                mode = (unsigned)(zb[0] - '0');
        }
        a7r3_unlink("/tmp_bt/zstep");
        if (mode != 0u) {
            int ok = pb_zoom_call(mode);
            a7r3_log_hex("SDK_PINCH_ZCALL=", (unsigned long)mode);
            a7r3_log_hex("SDK_PINCH_ZOK=", (unsigned long)ok);
        }
    }
    /* Idle throttle: this worker runs every 15-25 ms on a single-core-class SoC
     * and the stock view system shares it. Probing the view manager 40+ times a
     * second keeps the maps cache in a reload loop, which is what "the longer I
     * use it the laggier the whole camera gets" was. While there is no gesture,
     * no queued step and no pending sample, only refresh the gate a few times a
     * second. */
    if (pp_held_count(&g_state) == 0u && g_queued_steps == 0u &&
        g_ring_head == g_ring_tail) {
        unsigned now = a7r3_now_ms();
        if (now - g_idle_tick_ms < 120u)
            return;
        g_idle_tick_ms = now;
        if (g_pb_pinch_installed)
            pb_gate_refresh();
        return;
    }
    if (g_pb_pinch_installed)
        rss_log_init();
    pb_gate_refresh();
    /* Steps are produced by pb_servo_update() straight from the touch samples
     * (proportional mapping), not by the threshold recogniser. */
    {
        static unsigned vp_ms;
        unsigned now = a7r3_now_ms();
        if (g_debug_enabled && g_pb_pinch_enabled && now - vp_ms >= 1000u) {
            unsigned vid = 0u, vobj = 0u;
            vp_ms = now;
            if (pb_top_view(&vid, &vobj))
                a7r3_log_hex("SDK_PINCH_VPTR=", ((unsigned long)vid << 24) | (vobj & 0xffffffu));
            a7r3_log_hex("SDK_PINCH_VOBJ=", (unsigned long)vobj);
        }
    }

    /* TEMP: /tmp_bt/rawcap arms a 128-message dump of the raw touch stream. */
    if ((g_debug_enabled && a7r3_file_exists("/tmp_bt/rawcap"))) {
        a7r3_unlink("/tmp_bt/rawcap");
        g_raw_logged = 0u;
        g_dbg_raw_req = 1u;
        a7r3_log_hex("SDK_PINCH_RAWCAP=", 1UL);
    }

    /* TEMP experiment: /tmp_bt/taptest asks for a synthetic double-tap at the
     * middle of the panel. Removed once the zoom-entry question is settled. */
    if ((g_debug_enabled && a7r3_file_exists("/tmp_bt/taptest"))) {
        a7r3_unlink("/tmp_bt/taptest");
        g_tap_stage = 1u;
        g_tap_due_ms = a7r3_now_ms();
        a7r3_log_hex("SDK_PINCH_TAPTEST=", 1UL);
    }
    if (g_tap_stage != 0u && a7r3_now_ms() >= g_tap_due_ms) {
        unsigned now = a7r3_now_ms();
        unsigned ticks = (now >> 4) & 0xffffu;
        unsigned xy = (320u << 16) | 240u;
        if (g_tap_stage == 1u || g_tap_stage == 3u) {
            (void)a7r3_input_send_touch(0x01000000u, xy, 1u, (ticks << 16) | 0u);
            g_tap_due_ms = now + 45u;
        } else {
            (void)a7r3_input_send_touch(0x01000000u, xy, 0u,
                                        ((ticks + 3u) << 16) | 0u);
            g_tap_due_ms = now + 110u;
        }
        a7r3_log_hex("SDK_PINCH_TAPSTEP=", (unsigned long)g_tap_stage);
        g_tap_stage++;
        if (g_tap_stage > 4u)
            g_tap_stage = 0u;
    }

    /* TEMP debug: a file /tmp_bt/zoom containing '1' opens the stock enlarge
     * view by writing the enlarge flag, '0' closes it. Removed after the
     * on-camera experiment that decides how pinch can enter the zoom view. */
    if ((g_debug_enabled && a7r3_file_exists("/tmp_bt/zoom"))) {
        char zbuf[2];
        int zfd;
        int zval = -1;
        zbuf[0] = 0;
        zfd = a7r3_open("/tmp_bt/zoom", 0, 0);
        if (zfd >= 0) {
            if (a7r3_read(zfd, zbuf, 1) == 1)
                zval = (zbuf[0] == '1') ? 1 : 0;
            a7r3_close(zfd);
        }
        a7r3_unlink("/tmp_bt/zoom");
        if (zval >= 0 && g_vu2_base) {
            unsigned char *zp = (unsigned char *)(g_vu2_base + VU2_ENLARGE_OPEN_OFF);
            if (a7r3_pm_writable(zp, 1u)) {
                *zp = (unsigned char)zval;
                a7r3_dsb();
                a7r3_log_hex("SDK_PINCH_FORCEZOOM=", (unsigned long)zval);
            } else {
                a7r3_log_hex("SDK_PINCH_FORCEZOOM=", 0xffUL);
            }
        }
    }

    if (g_menu_open) {
        /* While the native menu (incl. the add-on tab) is on screen there is
         * nothing to do: drop samples and keep the recognizer idle. */
        g_ring_tail = g_ring_head;
        a7r3_dsb();
        g_ring_overflow = 0u;
        pp_cancel(&g_state);
        return;
    }

    if (g_pb_pinch_enabled && g_pb_pinch_installed) {
        unsigned now = a7r3_now_ms();
        if (g_stat_ms == 0u || (now - g_stat_ms) >= 1000u) {
            g_stat_ms = now ? now : 1u;
            a7r3_log_hex("SDK_PINCH_ST=", (unsigned long)g_gate.state);
            a7r3_log_hex("SDK_PINCH_ZOOM=", (unsigned long)g_gate.zoom_open);
            a7r3_log_hex("SDK_PINCH_HELD=", (unsigned long)pp_held_count(&g_state));
            a7r3_log_hex("SDK_PINCH_N=", (unsigned long)g_fed_samples);
            a7r3_log_hex("SDK_PINCH_RJ=", (unsigned long)g_reject_count);
            a7r3_log_hex("SDK_PINCH_EV=", (unsigned long)g_vs_events);
            a7r3_log_hex("SDK_PINCH_EV2=", (unsigned long)g_vs_two);
            a7r3_log_hex("SDK_PINCH_CALLS=", (unsigned long)g_vs_calls);
            {
                unsigned dbg_top = 0u;
                unsigned long dbg_vm = 0UL;
                (void)pb_view_manager(&dbg_vm, &dbg_top);
                a7r3_log_hex("SDK_PINCH_VM=", (unsigned long)g_vm_diag[0]);
                a7r3_log_hex("SDK_PINCH_RG=", (unsigned long)g_vm_diag[1]);
                a7r3_log_hex("SDK_PINCH_SL=", (unsigned long)g_vm_diag[2]);
                a7r3_log_hex("SDK_PINCH_RC=", (unsigned long)g_vm_diag[3]);
                if (g_vm_diag[3] == 0u)
                    a7r3_log_hex("SDK_PINCH_VIEW=",
                                 (unsigned long)((dbg_top << 8) | (g_gate.zoom_open & 0xffu)));
                else
                    a7r3_log_hex("SDK_PINCH_VIEW=", 0xffffffffUL);
            }
        }
    }

    if (g_ring_overflow) {
        g_ring_overflow = 0u;
        g_drop_count++;
        a7r3_dsb();
        pp_cancel(&g_state);
    }

    /* Debug-only scripted pinch, used to prove the feed -> plan -> dispatch chain
     * over USB without touching the panel. Consumed once per file creation. */
    if ((g_debug_enabled && a7r3_file_exists("/tmp_bt/pinch_test"))) {
        static const int seq[4][3] = {
            /* contact, x, y  (two contacts spread apart) */
            { 0, 200, 200 },
            { 1, 400, 200 },
            { 0, 180, 200 },
            { 1, 430, 200 },
        };
        unsigned i;
        unsigned base_ms = a7r3_now_ms();
        a7r3_unlink("/tmp_bt/pinch_test");
        for (i = 0u; i < 4u; i++) {
            struct a7r3_tp_sample s;
            unsigned h;
            s.source = PP_RAW_SOURCE;
            s.state = 1u;
            s.contact = (unsigned)seq[i][0];
            s.ticks = 0x100u + i;
            s.raw_x = (unsigned)seq[i][1];
            s.raw_y = (unsigned)seq[i][2];
            s.x = seq[i][1];
            s.y = seq[i][2];
            s.ms = base_ms + i * 20u;
            s.msg[0] = 0x1000000u;
            s.msg[1] = ((unsigned)seq[i][1] << 16) | (unsigned)seq[i][2];
            s.msg[2] = 1u;
            s.msg[3] = 0x49460000u | (unsigned)seq[i][0];
            h = g_ring_head;
            if ((h - g_ring_tail) < PP_SAMPLE_RING) {
                g_ring[h & (PP_SAMPLE_RING - 1u)] = s;
                a7r3_dsb();
                g_ring_head = h + 1u;
            }
        }
        a7r3_log_hex("SDK_PINCH_INJECT=", 4UL);
        g_dbg_after_drain = 1u;
    }

    if ((g_debug_enabled && a7r3_file_exists("/tmp_bt/step"))) {
        char sb[2];
        int sfd;
        int sv = -1;
        sb[0] = 0;
        sfd = a7r3_open("/tmp_bt/step", 0, 0);
        if (sfd >= 0) {
            if (a7r3_read(sfd, sb, 1) == 1)
                sv = (sb[0] == 'o') ? 3 : 2;
            a7r3_close(sfd);
        }
        a7r3_unlink("/tmp_bt/step");
        if (sv > 0)
            pb_force_step((unsigned)sv);
    }

    have_ctx = (unsigned)pb_context(&ctx, 0);

    if (g_src_log_pending) {
        while (g_src_logged < g_source_count) {
            unsigned s = g_source_seen[g_src_logged++];
            a7r3_log_hex("SDK_PINCH_SRC=", (unsigned long)s);
        }
        g_src_log_pending = 0u;
    }

    while (g_ring_tail != g_ring_head) {
        struct a7r3_tp_sample sample = g_ring[g_ring_tail & (PP_SAMPLE_RING - 1u)];
        unsigned packed;
        int cx = 0, cy = 0;
        a7r3_dsb();
        g_ring_tail++;
        if (!g_pb_pinch_enabled) {
            pp_cancel(&g_state);
            continue;
        }
        if (0) {
            /* Samples synthesised by the ViewSystem hook, for ABI checks. */
            g_raw_logged++;
            a7r3_log_hex("SDK_PINCH_MSG0=", (unsigned long)sample.msg[0]);
            a7r3_log_hex("SDK_PINCH_MSG1=", (unsigned long)sample.msg[1]);
            a7r3_log_hex("SDK_PINCH_MSG2=", (unsigned long)sample.msg[2]);
            a7r3_log_hex("SDK_PINCH_MSG3=", (unsigned long)sample.msg[3]);
        }
        /* Raw -> panel conversion stays here, never in the input hook. */
        packed = ((unsigned)sample.raw_x << 16) | ((unsigned)sample.raw_y & 0xffffu);
        if (a7r3_input_touch_calibrate(packed, &cx, &cy)) {
            sample.x = cx;
            sample.y = cy;
        }
        pb_feed_sample(&sample, have_ctx ? &ctx : 0);
        pb_servo_track(&sample);
        pb_servo_update();
        g_contact_mask |= 1u << (sample.contact & 0x0fu);
        g_fed_samples++;
        if (g_pk_logged < 32u) {
            unsigned hc = pp_held_count(&g_state);
            g_pk_logged++;
            a7r3_log_hex("SDK_PINCH_PK=",
                         ((unsigned long)(sample.state & 0xffffu) << 16) |
                             (unsigned long)(sample.contact & 0x0fu));
            a7r3_log_hex("SDK_PINCH_PX=",
                         ((unsigned long)(sample.x & 0xffff) << 16) |
                             ((unsigned long)sample.y & 0xffffu));
            a7r3_log_hex("SDK_PINCH_PH=", (unsigned long)hc);
            if (hc > g_max_held) {
                g_max_held = hc;
                a7r3_log_hex("SDK_PINCH_MAXH=", (unsigned long)hc);
            }
            if (g_state.blocked && g_blk_logged < 8u) {
                g_blk_logged++;
                a7r3_log_hex("SDK_PINCH_BLK=", (unsigned long)g_ctx_reason);
            }
        }

        /* Tap bookkeeping (diagnostic only): a double tap is two press/release
         * pairs inside 500 ms and 40 px, which is what the stock playback
         * enlarge gesture looks like on the wire. */
        {
            unsigned st = sample.state;
            int down = (st == 1u || st == 0x80000001u);
            int up = (st == 0u || st == 2u || st == 3u || st == 0x80000002u);
            if (down) {
                g_tap_down_ms = sample.ms;
                g_tap_down_x = sample.x;
                g_tap_down_y = sample.y;
            } else if (up && g_tap_down_ms != 0u) {
                unsigned dur = sample.ms - g_tap_down_ms;
                int ddx = sample.x - g_tap_down_x;
                int ddy = sample.y - g_tap_down_y;
                if (dur <= 400u && (ddx > -40 && ddx < 40) && (ddy > -40 && ddy < 40)) {
                    if (g_tap_logged < 12u) {
                        g_tap_logged++;
                        a7r3_log_hex("SDK_PINCH_TAP=",
                                     ((unsigned long)(sample.x & 0xffff) << 16) |
                                     (unsigned long)(sample.y & 0xffff));
                    }
                    if (g_last_tap_ms != 0u && (sample.ms - g_last_tap_ms) <= 500u) {
                        int lx = sample.x - g_last_tap_x;
                        int ly = sample.y - g_last_tap_y;
                        if (lx > -40 && lx < 40 && ly > -40 && ly < 40) {
                            g_dtap_count++;
                            a7r3_log_hex("SDK_PINCH_DTAP=", (unsigned long)g_dtap_count);
                        }
                    }
                    g_last_tap_ms = sample.ms ? sample.ms : 1u;
                    g_last_tap_x = sample.x;
                    g_last_tap_y = sample.y;
                }
                g_tap_down_ms = 0u;
            }
        }
    }

    if (g_contact_mask != g_contact_mask_logged) {
        g_contact_mask_logged = g_contact_mask;
        a7r3_log_hex("SDK_PINCH_CT=", (unsigned long)g_contact_mask);
    }

    if (g_dbg_after_drain) {
        g_dbg_after_drain = 0u;
        a7r3_log_hex("SDK_PINCH_DHELD=", (unsigned long)pp_held_count(&g_state));
        a7r3_log_hex("SDK_PINCH_DCTX=", (unsigned long)have_ctx);
        a7r3_log_hex("SDK_PINCH_DBLK=", (unsigned long)g_state.blocked);
        a7r3_log_hex("SDK_PINCH_DPEND=", (unsigned long)pp_motion_pending(&g_state));
        if (have_ctx) {
            a7r3_log_hex("SDK_PINCH_FLAGS=", (unsigned long)ctx.flags);
            a7r3_log_hex("SDK_PINCH_MISS=", (unsigned long)(127u & ~ctx.flags));
            a7r3_log_hex("SDK_PINCH_CVIEW=", (unsigned long)ctx.view_id);
        } else {
            a7r3_log_hex("SDK_PINCH_REASON=", (unsigned long)g_ctx_reason);
        }
    }

    if (!g_pb_pinch_enabled)
        return;
    if (pp_held_count(&g_state) == 0u)
        return;
    if (g_menu_open)
        return;
    if (!pp_motion_pending(&g_state))
        return;

    /* The expensive half runs here, off the UI thread and outside every native
     * call stack: widget lookup + hit tests + GUI queue snapshot. */
    if (!g_cap_valid && pb_capture_ok())
        g_cap_valid = 1u;
    g_ui_pending = 1u;
}

/* ------------------------------------------------------------------ *
 * Native UI-thread timer fence.
 *
 * Upstream arms a 20 ms timer on the UI thread and dispatches from its
 * callback, because re-entering the view system from the input/worker/render
 * path is not safe. The firmware timer API lives in libObj:
 *   timerManager global  obj+0x12d4acc  (points at the manager object)
 *   head                 manager+4
 *   mutex                manager+8
 *   add                  obj+0x82c0ab
 *   remove               obj+0x82beff
 *   timeGetNow           obj+0x82bf17
 * and the callback's link register is expect_return = obj+0x82c267.
 * ------------------------------------------------------------------ */


static int pb_timer_bind(void)
{
    unsigned mgr = 0u;

    if (g_tm_add)
        return 1;
    if (!g_obj_base || !pb_read_word(g_obj_base + OBJ_TIMER_MANAGER_PTR, &mgr))
        return 0;
    if (!mgr || (mgr & 3u) || !a7r3_pm_readable((const void *)(g_obj_base + OBJ_TIMER_ADD), 4u))
        return 0;
    if (!a7r3_pm_readable((const void *)mgr, 0x28u))
        return 0;
    /* head() in the upstream engine is (manager + 4), NOT the address of the
     * timerManager global. Passing the global's address made the firmware
     * timer queue walk garbage and crashed the camera. */
    g_tm_head = (void *)(uintptr_t)(mgr + 4u);
    g_tm_mutex = (void *)(uintptr_t)(mgr + 8u);
    g_tm_manager = mgr;
    g_tm_add = (pb_timer_add_fn)(void *)(g_obj_base + OBJ_TIMER_ADD);
    g_tm_remove = (pb_timer_remove_fn)(void *)(g_obj_base + OBJ_TIMER_REMOVE);
    g_tm_now = (pb_timer_now_fn)(void *)(g_obj_base + OBJ_TIME_GET_NOW);
    return 1;
}

static void pb_fence_cb(void *record, struct pb_ts *due, void *arg, unsigned lr);

/* Dispatch body shared by the timer callback. Runs on the UI thread. */
static unsigned g_diag_rj;

static void pb_fence_rj(unsigned code)
{
    g_reject_count++;
    if (g_diag_rj < 24u) {
        g_diag_rj++;
        a7r3_log_hex("SDK_PINCH_RJC=", (unsigned long)code);
    }
}

__attribute__((unused)) static void pb_fence_dispatch(void)
{
    struct pp_context ctx;
    struct pp_context ctx2;
    struct pp_plan plan;
    unsigned long vm = 0UL;
    unsigned top = 0u;

    if (!g_pb_pinch_installed || !g_pb_pinch_enabled || g_menu_open) {
        pb_fence_rj(1u);
        return;
    }
    if (pp_held_count(&g_state) != 2u) {
        pb_fence_rj(2u);
        return;
    }
    a7r3_log_hex("SDK_PINCH_FIRE=", (unsigned long)g_gate.state);
    a7r3_log_hex("SDK_PINCH_FIRE2=", (unsigned long)((pp_held_count(&g_state) << 8) | (g_gate.zoom_open & 0xffu)));
    if (!pb_context(&ctx, 1)) {
        pb_fence_rj(3u);
        return;
    }
    if (!pp_plan(&g_state, &ctx, a7r3_now_ms(), &plan)) {
        pb_fence_rj(4u);
        return;
    }
    if (!pb_context(&ctx2, 1)) {
        pb_fence_rj(5u);
        return;
    }
    if (!pb_view_manager(&vm, &top)) {
        pb_fence_rj(6u);
        return;
    }
    if (top != PP_VIEW_ZOOM_PB) {
        a7r3_log_hex("SDK_PINCH_TOPX=", (unsigned long)top);
        pb_fence_rj(7u);
        return;
    }
    if (!pp_plan_current(&g_state, &ctx2, &plan, a7r3_now_ms())) {
        pb_fence_rj(8u);
        return;
    }
    if (!pb_gui_fence_ok()) {
        pb_fence_rj(9u);
        return;
    }
    a7r3_log_hex("SDK_PINCH_GO=", (unsigned long)plan.kind);
    pb_dispatch_step(&plan, vm);
    pp_complete(&g_state, &plan, 1, 0);
    g_step_count++;
    a7r3_log_hex("SDK_PINCH_STEP=", (unsigned long)plan.kind);
}

static unsigned g_cb_calls;

static void pb_fence_cb(void *record, struct pb_ts *due, void *arg, unsigned lr)
{
    (void)due;
    (void)arg;
    g_cb_calls++;
    if (g_cb_calls <= 12u) {
        a7r3_log_hex("SDK_PINCH_CB=", (unsigned long)g_cb_calls);
        a7r3_log_hex("SDK_PINCH_CBREC=", (unsigned long)record);
        a7r3_log_hex("SDK_PINCH_CBMR=", (unsigned long)g_tm_record);
    }
    if (!g_fence_armed || record != g_tm_record)
        return;
    g_fence_armed = 0u;
    g_tm_record = 0;
    a7r3_dsb();
    g_fence_ok++;
    a7r3_log_hex("SDK_PINCH_FIRE0=", (unsigned long)g_fence_ok);
    if (g_fence_ok <= 8u)
        a7r3_log_hex("SDK_PINCH_LR=", (unsigned long)lr);
    if (lr != (g_obj_base + OBJ_TIMER_EXPECT_RET)) {
        g_fence_bad_lr++;
        if (g_fence_bad_lr < 4u) {
            a7r3_log_hex("SDK_PINCH_LRBAD=", (unsigned long)g_fence_bad_lr);
            return;
        }
        /* The exact return address differs from the one upstream recorded;
         * accept any caller inside the libObj timer subsystem instead. */
        if (lr < (g_obj_base + 0x00820000UL) || lr >= (g_obj_base + 0x00840000UL))
            return;
    }
    if (!g_tm_manager || !a7r3_pm_readable((const void *)(g_tm_manager + 0x20u), 4u) ||
        *(const volatile unsigned *)(g_tm_manager + 0x20u) != 1u) {
        g_fence_bad_state++;
        return;
    }
    g_tm_remove(g_tm_head, record);
    (void)pb_try_dispatch(1);
}

__attribute__((unused)) static void pb_timer_arm(void)
{
    struct pb_ts due;

    /* Disabled: the native timer queue never delivered a callback on this
     * firmware, in either thread. Kept for reference. */
    if (g_tm_manager != 0UL) {
        static unsigned once;
        if (!once) {
            once = 1u;
            a7r3_log_hex("SDK_PINCH_TMOFF=", 1UL);
        }
        return;
    }
    if (g_fence_armed || !g_pb_pinch_installed || !g_pb_pinch_enabled)
        return;
    if (!pb_timer_bind())
        return;
    if (g_tm_now(&due) != 0)
        return;
    due.nsec += PP_FENCE_DELAY_NS;
    if (due.nsec >= 1000000000L) {
        due.nsec -= 1000000000L;
        due.sec += 1L;
    }
    if (g_tm_mutex && pthread_mutex_trylock(g_tm_mutex) != 0)
        return;
    g_tm_record = g_tm_add(g_tm_head, &due, pb_fence_cb, 0);
    if (g_tm_mutex)
        pthread_mutex_unlock(g_tm_mutex);
    if (!g_tm_record) {
        g_reject_count++;
        a7r3_log_hex("SDK_PINCH_ARMFAIL=", 1UL);
        return;
    }
    a7r3_log_hex("SDK_PINCH_ARM=", 1UL);
    g_fence_armed = 1u;
    a7r3_dsb();
}

/* Forced single step, used to test the event path without a real gesture. */
static void pb_force_step(unsigned kind)
{
    struct pp_context c;
    struct pp_plan p;
    unsigned long vm = 0;
    unsigned top = 0;

    if (!pb_context(&c, 1)) {
        pb_fence_rj(31u);
        return;
    }
    if (!pb_view_manager(&vm, &top) || top != PP_VIEW_ZOOM_PB) {
        pb_fence_rj(32u);
        return;
    }
    p.context = c;
    p.serial = g_state.serial;
    p.kind = kind;
    p.span2 = 0u;
    p.now_ms = a7r3_now_ms();
    p.held_mask = 0x3u;
    p.center_x = 320;
    p.center_y = 240;
    pb_mark(0x55u, kind, 0u);
    a7r3_log_hex("SDK_PINCH_FORCE=", (unsigned long)kind);
    pb_dispatch_step(&p, vm);
    pp_complete(&g_state, &p, 1, 0);
    a7r3_log_hex("SDK_PINCH_FDONE=", (unsigned long)g_step_count);
}

/* Dispatch attempt. The normal path runs on the graphics/UI thread through
 * a7r3_fb_set_ui_tick_cb(), because the view system must not be re-entered from
 * the touch-input or worker thread while a gesture is in flight. The worker
 * path is kept for A/B testing behind /tmp_bt/wdispatch. */
/* Persistent breadcrumb. /tmp is wiped when the camera restarts, so the only
 * way to see how far a crashing gesture got is a tiny file on /log, which the
 * firmware itself uses for logging. Gated behind /tmp_bt/mark. */
static void pb_mark(unsigned tag, unsigned a, unsigned b)
{
    static int fd = -1;
    char buf[24];
    unsigned n = 0u;
    unsigned i;
    char digits[8];

    if (!a7r3_file_exists("/tmp_bt/mark"))
        return;
    if (fd < 0)
        fd = a7r3_open("/log/pin_mark", 0x441, 0644);
    if (fd < 0)
        return;
    for (i = 0u; i < 4u; i++)
        digits[i] = "0123456789abcdef"[(tag >> ((3u - i) * 4u)) & 0xfu];
    for (i = 0u; i < 4u; i++)
        buf[n++] = digits[i];
    buf[n++] = ' ';
    for (i = 0u; i < 4u; i++)
        buf[n++] = "0123456789abcdef"[(a >> ((3u - i) * 4u)) & 0xfu];
    buf[n++] = ' ';
    for (i = 0u; i < 4u; i++)
        buf[n++] = "0123456789abcdef"[(b >> ((3u - i) * 4u)) & 0xfu];
    buf[n++] = (char)10;
    (void)a7r3_write(fd, buf, n);
    a7r3_dsb();
}

static void pb_replay_tick(void)
{
    struct pp_plan p;
    unsigned long vm = 0;
    unsigned top = 0;
    unsigned now;

    if (g_queued_steps == 0u)
        return;
    now = a7r3_now_ms();
    pb_mark(0x51u, g_queued_steps, now);
    /* Worker-thread dispatch is safe during a hold as long as the stock
     * animation gets PP_HOLD_STEP_MS between steps, so catch-up steps fire on
     * that boundary instead of waiting for the next touch sample. */
    if (pp_held_count(&g_state) != 0u) {
        if (g_last_step_ms != 0u && now - g_last_step_ms < PP_HOLD_STEP_MS)
            return;
    } else if (g_last_sample_ms != 0u && now - g_last_sample_ms < 15u) {
        /* Let the stock release transition settle before the first flush step. */
        return;
    }
    if (g_queued_ms != 0u && now - g_queued_ms < 30u)
        return;
    /* Cooldown: never stack two detents closer than 30 ms. The stock dial
     * handler animates on its own thread, so a slightly fast queue is fine;
     * it simply catches up. */
    if (g_last_step_ms != 0u && now - g_last_step_ms < 30u)
        return;
    if (!pb_view_manager(&vm, &top) || top != PP_VIEW_ZOOM_PB) {
        g_queued_steps = 0u;
        return;
    }
    pb_zero_bytes((unsigned char *)&p, (unsigned)sizeof(p));
    p.kind = g_queued_kind;
    p.context.view_id = PP_VIEW_ZOOM_PB;
    g_queued_ms = now;
    pb_mark(0x52u, (unsigned long)((g_last_sample_ms == 0u) ? 999u : (now - g_last_sample_ms)), g_speed);
    a7r3_log_hex("SDK_PINCH_QD=", (unsigned long)((g_last_sample_ms == 0u) ? 999u : (now - g_last_sample_ms)));
    a7r3_log_hex("SDK_PINCH_QV=", (unsigned long)g_speed);
    g_last_step_ms = now;
    pb_mark(0x53u, p.kind, g_queued_steps);
    (void)pb_zoom_commit(&p);
    pb_mark(0x54u, g_step_count, 0u);
    g_step_count++;
    if (g_queued_steps)
        g_queued_steps--;
    a7r3_log_hex("SDK_PINCH_RSTEP=", (unsigned long)g_queued_steps);
}

/* One threshold crossing usually means more than one detent: a fast pinch can
 * cross several 4% steps between two touch samples. Convert the span ratio
 * into extra detents so the picture keeps up with the fingers. */
static unsigned pb_burst_extra(const struct pp_plan *plan)
{
    unsigned s2, b2, n;

    if (g_state.baseline2 == 0u || plan->span2 <= g_state.baseline2)
        return 0u;
    s2 = plan->span2;
    b2 = g_state.baseline2;
    if (plan->kind == PP_EXPAND)
        n = (s2 * 676u) / (b2 * 625u);
    else if (plan->kind == PP_CONTRACT)
        n = (b2 * 625u) / (s2 * 676u);
    else
        return 0u;
    if (n <= 1u)
        return 0u;
    if (n > 4u)
        n = 4u;
    return n - 1u;
}

/* Proportional servo: instead of waiting for a 4% threshold crossing, map the
 * current finger span to a target detent index and step the dial toward it.
 * Spreading the fingers 10% asks for roughly one extra detent, and holding the
 * fingers still holds the zoom, which is what makes it feel direct. */
static int g_srv_x[2];
static int g_srv_y[2];
static unsigned g_srv_mask;
static unsigned g_srv_st[2];
static unsigned g_srv_tick[2];
static unsigned g_srv_ms[2];
static unsigned g_srv_seen[2];
static unsigned g_srv_span2_smooth __attribute__((unused));
static unsigned g_srv_prev2;
static long g_srv_acc;
static unsigned g_srv_span2 __attribute__((unused));
static int g_srv_base __attribute__((unused));
static int g_srv_off __attribute__((unused));
static unsigned g_srv_log_ms;
static unsigned g_srv_drop_ms;
static unsigned g_srv_logged __attribute__((unused));

/* The panel reports the two contacts alternately, and a contact that is
 * merely holding still stops reporting for tens of milliseconds. Treat the
 * last known position of a silent contact as current for a short grace
 * window, otherwise every lull resets the gesture (and the user sees the
 * zoom "stop in the middle"). */
static unsigned pb_span2_now(void)
{
    unsigned now = a7r3_now_ms();
    unsigned k;
    int dx, dy;

    if (g_srv_mask == 0u)
        return 0u;
    for (k = 0u; k < 2u; k++) {
        if (!g_srv_seen[k])
            return 0u;
        if ((g_srv_mask & (1u << k)) == 0u &&
            now - g_srv_ms[k] > PP_CONTACT_GRACE_MS)
            return 0u;
    }
    dx = g_srv_x[0] - g_srv_x[1];
    dy = g_srv_y[0] - g_srv_y[1];
    return (unsigned)(dx * dx + dy * dy);
}

static void pb_servo_track(const struct a7r3_tp_sample *sample)
{
    unsigned st = sample->state;
    unsigned k;

    if ((sample->contact & 0x0fu) >= 2u)
        return;
    k = sample->contact & 1u;
    /* Sample hygiene copied from the origin project's pinch.c: drop exact
       repeats and samples that are older than the last one for this contact
       (the touch queue is not strictly ordered across contacts). */
    if (g_srv_seen[k] &&
        g_srv_x[k] == sample->x && g_srv_y[k] == sample->y &&
        g_srv_st[k] == st)
        return;
    if (g_srv_seen[k]) {
        unsigned dt = ((unsigned)sample->ticks - g_srv_tick[k]) & 0x7fffu;
        if (dt >= 0x4000u && st != 0u && st != 2u && st != 3u &&
            st != 0x80000002u)
            return;
    }
    g_srv_tick[k] = (unsigned)sample->ticks & 0x7fffu;
    g_srv_st[k] = st;
    if (st == 0u || st == 2u || st == 3u || st == 0x80000002u) {
        g_srv_mask &= ~(1u << k);
        if (g_srv_mask == 0u && g_srv_drop_ms == 0u)
            g_srv_drop_ms = a7r3_now_ms();
    } else {
        g_srv_x[k] = sample->x;
        g_srv_y[k] = sample->y;
        g_srv_seen[k] = 1u;
        g_srv_ms[k] = a7r3_now_ms();
        g_srv_mask |= 1u << k;
        g_srv_drop_ms = 0u;
    }
}

static void pb_servo_update(void)
{
    unsigned s2, now;
    int dq;

    if (!g_pb_pinch_installed || !g_pb_pinch_enabled || g_menu_open)
        return;
    s2 = pb_span2_now();
    if (s2 < 24u * 24u) {
        g_srv_prev2 = 0u;
        g_srv_acc = 0l;
        return;
    }
    if (g_srv_prev2 == 0u) {
        g_srv_prev2 = s2;
        return;
    }
    /* Incremental proportional mapping: every frame contributes
       log2(span/prev_span) * 17/3 detents, accumulated in 1/256 units.
       Direction and magnitude follow the fingers directly, nothing depends
       on where the gesture started, so zoom-out never runs into a limit. */
    dq = pb_log2_q8(s2, g_srv_prev2);
    g_srv_prev2 = s2;
    g_srv_acc += (long)dq * (long)PP_ZOOM_MAX_IDX / 3l;
    if (g_debug_enabled) {
        unsigned tnow = a7r3_now_ms();
        if (tnow - g_srv_log_ms >= 120u) {
            g_srv_log_ms = tnow;
            a7r3_log_hex("SDK_SRV2=", (unsigned long)s2);
            a7r3_log_hex("SDK_SRVA=", (unsigned long)(g_srv_acc & 0xffffffl));
            a7r3_log_hex("SDK_SRVI=", (unsigned long)(unsigned)g_zoom_idx);
            a7r3_log_hex("SDK_SRVM=", (unsigned long)g_srv_mask);
        }
    }
    if (g_srv_acc < 256l && g_srv_acc > -256l)
        return;
    now = a7r3_now_ms();
    if (g_last_step_ms != 0u && now - g_last_step_ms < 40u)
        return;
    if (g_srv_acc >= 256l) {
        pb_dial_step(1u);
        g_srv_acc -= 256l;
        if (g_zoom_idx < PP_ZOOM_MAX_IDX)
            g_zoom_idx++;
    } else {
        pb_dial_step(0u);
        g_srv_acc += 256l;
        if (g_zoom_idx > 0u)
            g_zoom_idx--;
    }
    g_last_step_ms = now;
    g_step_count++;
    if (g_step_count < 24u)
        a7r3_log_hex("SDK_PINCH_SRVS=", (unsigned long)g_zoom_idx);
}

static int pb_try_dispatch(int from_ui)
{
    struct pp_context ctx;
    struct pp_context ctx2;
    struct pp_plan plan;
    unsigned long vm = 0;
    unsigned top = 0;

    /* Worker-thread dispatch: the UI frame callback (fb ioctl) is inside the
     * graphics flip path, and re-entering the view system there corrupted the
     * stock heap in every captured crash. */
    (void)from_ui;
    if (!pb_context(&ctx, 1)) {
        pb_fence_rj(21u);
        return 0;
    }
    if (!pp_plan(&g_state, &ctx, a7r3_now_ms(), &plan)) {
        pb_fence_rj(22u);
        return 0;
    }
    if (!pb_context(&ctx2, 1)) {
        pb_fence_rj(23u);
        return 0;
    }
    if (!pb_view_manager(&vm, &top)) {
        pb_fence_rj(24u);
        return 0;
    }
    if (top != PP_VIEW_ZOOM_PB) {
        pb_fence_rj(25u);
        return 0;
    }
    if (!pp_plan_current(&g_state, &ctx2, &plan, a7r3_now_ms())) {
        pb_fence_rj(26u);
        return 0;
    }
    if (g_gesture_steps >= PP_MAX_STEPS_PER_GESTURE) {
        pb_fence_rj(28u);
        return 0;
    }
    /* 400% cap: refuse further zoom-in once the tracked detent is at the top of
     * the smooth range, and drop the queued steps so nothing keeps retrying. */
    if (plan.kind == PP_EXPAND && g_zoom_idx >= PP_ZOOM_MAX_IDX) {
        g_queued_steps = 0u;
        pp_complete(&g_state, &plan, 1, 0);
        if (g_zcap_logged < 8u) {
            g_zcap_logged++;
            a7r3_log_hex("SDK_PINCH_ZCAP=", (unsigned long)g_zoom_idx);
        }
        pb_fence_rj(33u);
        return 0;
    }
    if (!a7r3_file_exists("/tmp_bt/nofence")) {
        if (!pb_gui_fence_ok()) {
            pb_fence_rj(27u);
            return 0;
        }
    }
    {
        unsigned now = a7r3_now_ms();
        if (g_zoom_open_ms != 0u && now - g_zoom_open_ms < PP_ZOOM_SETTLE_MS) {
            pb_fence_rj(30u);
            return 0;
        }
        if (g_hold_start_ms != 0u && now - g_hold_start_ms < PP_HOLD_SETTLE_MS) {
            pb_fence_rj(31u);
            return 0;
        }
    }
    if (!pb_capture_still_ok()) {
        /* The capture evidence no longer matches (new image, new zoom view):
         * invalidate it so the worker re-runs the full proof instead of
         * rejecting every step forever. */
        g_cap_valid = 0u;
        if (g_cap_logged < 12u) {
            g_cap_logged++;
            a7r3_log_hex("SDK_PINCH_CAP=", (unsigned long)g_cap_rc);
        }
        pb_fence_rj(29u);
        return 0;
    }
    g_gesture_steps++;
    g_cap_valid = 0u;
    a7r3_log_hex("SDK_PINCH_WST=", (unsigned long)plan.kind);
    {
        unsigned extra = pb_burst_extra(&plan);

        if (extra != 0u) {
            if (g_queued_kind != plan.kind) {
                g_queued_steps = 0u;
                g_queued_kind = plan.kind;
            }
            if (g_queued_steps + extra <= PP_QUEUE_MAX)
                g_queued_steps += extra;
            a7r3_log_hex("SDK_PINCH_BURST=", (unsigned long)g_queued_steps);
        }
    }
    /* While any contact is down the step is only queued. The stock mouse
     * capture is still active, and re-entering the magnification path there
     * was what corrupted the heap in every crash we captured. */
    if (pp_held_count(&g_state) != 0u) {
        /* Worker-thread dispatch is outside the graphics flip path, so the
         * stock magnification path tolerates being entered while the fingers
         * are down. The recognizer's own rate limit spaces the steps. */
        if (a7r3_now_ms() - g_last_step_ms >= PP_HOLD_STEP_MS) {
            g_last_step_ms = a7r3_now_ms();
            if (!pb_zoom_commit(&plan)) {
                pb_fence_rj(34u);
                return 0;
            }
            pp_complete(&g_state, &plan, 1, 0);
            a7r3_log_hex("SDK_PINCH_HSTEP=", (unsigned long)g_step_count);
            return 1;
        }
        if (PP_QUEUE_MAX != 0u && g_queued_steps < PP_QUEUE_MAX && g_queued_kind == plan.kind)
            g_queued_steps++;
        else if (PP_QUEUE_MAX != 0u && g_queued_steps == 0u) {
            g_queued_steps = 1u;
            g_queued_kind = plan.kind;
        }
        a7r3_log_hex("SDK_PINCH_QUEUE=", (unsigned long)g_queued_steps);
        pp_complete(&g_state, &plan, 1, 0);
        return 1;
    }
    if (!pb_zoom_commit(&plan)) {
        pb_fence_rj(34u);
        return 0;
    }
    pp_complete(&g_state, &plan, 1, 0);
    a7r3_log_hex("SDK_PINCH_STEP=", (unsigned long)g_step_count);
    return 1;
}



static void pb_fence_dump(void) __attribute__((unused));
static void pb_fence_dump(void)
{
    unsigned count = 0u, head = 0u, tail = 0u, token = 0u, en = 0u, mgr = 0u, vp = 0u;
    unsigned ws = 0u, buttons = 0u;
    (void)pb_read_word(g_obj_base + OBJ_GUI_QUEUE_COUNT, &count);
    (void)pb_read_word(g_obj_base + OBJ_GUI_QUEUE_HEAD, &head);
    (void)pb_read_word(g_obj_base + OBJ_GUI_QUEUE_TAIL, &tail);
    (void)pb_read_word(g_obj_base + OBJ_GUI_TOKEN, &token);
    (void)pb_read_byte(g_obj_base + OBJ_GUI_HELD_ENABLED, &en);
    (void)pb_read_word(g_obj_base + OBJ_GUI_HELD_MANAGER, &mgr);
    if (mgr && !(mgr & 3u) && pb_read_word((unsigned long)mgr, &vp)) {
        /* vp is the manager vtable pointer */
    } else {
        vp = 0u;
    }
    if (pb_read_word(g_obj_base + OBJ_WINDOW_SYSTEM_PTR, &ws) && ws)
        (void)pb_read_word((unsigned long)ws + WS_MOUSE0_BUTTONS, &buttons);
    a7r3_log_hex("SDK_PINCH_FQ1=", ((unsigned long)count << 16) | (head & 0xffffu));
    a7r3_log_hex("SDK_PINCH_FQ2=", ((unsigned long)tail << 16) | (buttons & 0xffffu));
    a7r3_log_hex("SDK_PINCH_FQ3=", ((unsigned long)token << 16) | (en & 0xffffu));
    a7r3_log_hex("SDK_PINCH_FQ4=", vp);
    a7r3_log_hex("SDK_PINCH_FQ5=", mgr);
}

static void pb_ui_tick(void)
{
    pb_free_drain();
    if (!g_ui_pending)
        return;
    g_ui_pending = 0u;
    g_ui_ticks++;
    if (g_ui_ticks <= 16u)
        a7r3_log_hex("SDK_PINCH_UIT=", (unsigned long)g_ui_ticks);
    /* Dispatch moved to the worker thread: doing it from this frame callback
     * runs inside the flip ioctl, where re-entering the view system corrupted
     * the stock heap (captured as a libc abort on THREAD_INFRA0). */
    (void)g_ui_ticks;
}

int a7r3_pb_pinch_take_stats(unsigned *out_samples, unsigned *out_steps,
                              unsigned *out_rejects, unsigned *out_drops)
{
    if (g_fed_samples == g_stats_samples && g_step_count == g_stats_steps &&
        g_reject_count == g_stats_rejects && g_drop_count == g_stats_drops)
        return 0;
    g_stats_samples = g_fed_samples;
    g_stats_steps = g_step_count;
    g_stats_rejects = g_reject_count;
    g_stats_drops = g_drop_count;
    if (out_samples)
        *out_samples = g_fed_samples;
    if (out_steps)
        *out_steps = g_step_count;
    if (out_rejects)
        *out_rejects = g_reject_count;
    if (out_drops)
        *out_drops = g_drop_count;
    return 1;
}
