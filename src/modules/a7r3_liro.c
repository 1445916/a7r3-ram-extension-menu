#include "a7r3_sys.h"
#include "a7r3_txt.h"
#include "a7r3_shutter_sfx.h"
#include "a7r3_input.h"
#include "a7r3_liro.h"
#include "a7r3_liro_table.h"
#include "a7r3_features.h"

#if !A7R3_FEAT_LIRO
/* Compiled out via the v3.3 feature manifest: a7r3_feature_stubs.c provides
 * the no-op API so core/entry/menu/config stay linkable without this feature. */
#else

/* ---------------------------------------------------------------------------
 * Liro command-frame probe / filter (libObj CamMsgConv converter table).
 *
 * Frame layout every converter writes:
 *   frame[0]    = 5              frame type
 *   frame[1]    = written by the caller
 *   frame[2..3] = Liro command id, little endian (0x4089, 0x4098, ...)
 *   frame[4..7] = relay id
 *   frame[8..9] = payload
 *
 * The dispatcher at libObj 0x00a902f0 loads the converter for a command from
 * a writable word in libObj's .got (one per command, Thumb entry of the
 * converter) and calls it as  r0 = ObjMsg*, r1 = frame, r2 = relay.  The
 * converter's return value (0 = ok, 4 = not supported) goes back to the
 * dispatcher, which returns it to the sender; a non-zero return means the
 * frame is not sent.
 *
 * This module replaces those words with its own wrappers.  A wrapper calls
 * the real converter first, records the call, and only then - depending on
 * the gate - rewrites frame[8] or returns 4 itself.  Nothing is written into
 * libObj code, only into the .got words, and only when a gate file exists.
 *
 * See a7r3_liro.h for the gate modes and a7r3_liro_table.h for the table
 * (generated from the v3.10 firmware; keep the two lead rows in place).
 * ------------------------------------------------------------------------- */

#define LIRO_LIB        "/libObj.so"
#define LIRO_GATE_TMP   "/tmp_bt/liro_on"
#define LIRO_GATE_SD    "A7R3EXT\\LIRO_ON.TXT"
#define LIRO_REP_DIR    "A7R3EXT"
#define LIRO_REP_REL    "A7R3EXT\\LIRO.TXT"

#define LIRO_TICK_MS    500u
#define LIRO_SD_TICK_MS 5000u
#define LIRO_BASE_RETRY_MS 10000u
#define LIRO_SD_MAX     120u
#define LIRO_REP_CAP    8192u
#define LIRO_RING       16u
#define LIRO_FRM        10u

#define LIRO_SYS_MPROTECT 125L
#define LIRO_PROT_RW      3L
#define LIRO_PROT_R       1L
#define LIRO_PAGE         4096UL

/* The force logic addresses these two rows by position. */
#define LIRO_ROW_STROBE  0u             /* SetEMntExtStrobeForLiro,   0x4089 */
#define LIRO_ROW_LVD     1u             /* SetLiveViewDisplayForLiro, 0x4098 */
#define LIRO_STROBE_ORIG 0x00a7b56dUL
#define LIRO_LVD_ORIG    0x00a7b30dUL

/* ---- mode 6: time-gated "no strobe" while the camera is idle --------------
 * The camera tells Liro once (hot shoe change / start-up) whether an E-mount
 * external flash is mounted (Liro 0x4089).  Liro uses that single flag for
 * everything: live-view exposure simulation, TTL pre-flash, HSS timing and
 * the AF assist light.  Forcing it to 0 at all times brings the simulation
 * back but breaks the flash, so mode 6 lies only while nothing happens:
 * idle live view -> Liro is told "no strobe"; as soon as the camera is about
 * to shoot (shutter half / full press, remote shutter, capture running,
 * self-timer running, shot event) the real state is pushed back with an
 * injected 0x4089 frame.  With no flash mounted mode 6 sends nothing. */
#define LIRO_MODE_GATE      6
#define LIRO_HOLD_MS        600u    /* keep "strobe" this long after activity */
#define LIRO_ST_MS          50u     /* capture / self-timer poll period */

/* ---- mode 7: mode 1 plus gated re-assertion --------------------------------
 * Mode 1 (every real 0x4089 frame rewritten to 0) brings the exposure
 * simulation back, but Liro then also forgets the flash for TTL, AF assist
 * and HSS.  Mode 6 injected the real state again while the camera is busy,
 * which kept the flash working but never restored the simulation.  Mode 7
 * does both halves the way the camera itself does:
 *   - a real 0x4089 frame that says "mounted" is rewritten to 0 while the
 *     camera is idle, so Liro starts and stays in the "no strobe" state;
 *   - when the shutter is half / full pressed, a capture or the self-timer is
 *     running or a shot event arrives, a 0x4089 "mounted" frame is injected
 *     through the sender's own queue AND announced with the status-pin notice
 *     the real sender issues after every frame (libObj 0x00a4e828);
 *   - LIRO_HOLD_MS after the last activity a "no strobe" frame is injected.
 * The sender object is taken from the dispatcher stack of any Liro frame
 * until a real 0x4089 frame provides its own. */
#define LIRO_MODE_GATE7     7
#define LIRO_NOTIFY_OFF     0x00a4e828UL   /* Thumb: (7, frame, 0xff, 0xff, 0xff, frame[8]) */
#define LIRO_RET_DISPATCH   0x00a912d9UL   /* dispatcher tail = our saved lr */
#define LIRO_INJ_BUF        8u

/* viewUnified2.so, Thumb entries: captureStatus(), getSelfTimerStatus() */
#define LIRO_VU2_LIB        "/viewUnified2.so"
#define LIRO_VU2_CAP_ST     0x003ce6e1UL
#define LIRO_VU2_SELFT      0x0028a733UL
#define LIRO_VU2_RETRY_MS   10000u

/* ---- mode 8: let ObjCamera send the frame itself ---------------------------
 * Modes 6 and 7 pushed a 0x4089 frame through the sender's queue with the
 * payload byte swapped, and Liro did not treat that as a state change.  Mode 8
 * goes one level up and issues the camera's own command with the value we
 * want:  ObjMsg(0x3100, 0x75ee) + common relay parameter + param 0x972a
 * (0x229 = no E-mount strobe, 0x22a = mounted), sent to ObjIf(8) - exactly
 * what libObj 0x006ca194 does when the still-rec model value 0x229 changes.
 * ObjCamera then runs its own sequence (SeqEMntExtStrobe) and Liro receives a
 * frame that is in no way different from the ones a hot-shoe change produces.
 * Real frames are never rewritten in this mode.
 *
 * Nothing is commanded while no flash is mounted: telling Liro "mounted" on
 * a camera without a flash would make it wait for a flash that is not there.
 * "Mounted" is taken from viewUnified2's getExtStrobeStatus() (3 / 4 / 5, the
 * same model parameter the view layer uses) and from the last real frame. */
#define LIRO_MODE_CMD       8
#define LIRO_MWF_LIB        "/libMWF.so"
#define LIRO_OBJIF_FN       0x0034d7c0UL   /* libObj, Thumb: ObjIf(index) */
#define LIRO_OBJIF_CAMERA   8
#define LIRO_MSG_CAT        0x3100u
#define LIRO_MSG_STROBE     0x75eeu
#define LIRO_PARAM_STROBE   0x972au
#define LIRO_STROBE_NONE    0x229u
#define LIRO_STROBE_MOUNT   0x22au
#define LIRO_VU2_EXTST      0x003fbefdUL   /* Thumb: getExtStrobeStatus() */
#define LIRO_CMD_GAP_MS     150u
#define LIRO_CMD_TRIES      4u
#define LIRO_CMD_RETRY_MS   2000u     /* periodic recovery for a stuck loop */
#define LIRO_CMD_PB_GAP_MS  500u      /* playback re-asserts "mounted" often */
#define LIRO_CMD_RELAY0     0x80000000u
/* viewUnified2.so +0x00a6cd2c: playback base state; bit4 (0x10) = still single
 * playback, any of bits 1/14/23/27/28 = system overlay / popup / enlarged. */
#define LIRO_VU2_PB_STAT    0x00a6cd2cUL
#define LIRO_VU2_PB_MASK    0x000000f0u
#define LIRO_VU2_PB_SINGLE  0x00000010u
#define LIRO_VU2_PB_HIDE    (0x00000002u | 0x00004000u | 0x00800000u | \
                             0x08000000u | 0x10000000u)
/* libMWF, Thumb entries (dynamic symbol values, bit 0 set) */
#define LIRO_MWF_MSG_CTOR   0x00020459UL   /* ObjMsg::ObjMsg(unsigned, unsigned) */
#define LIRO_MWF_MSG_DTOR   0x00020365UL   /* ObjMsg::~ObjMsg() */
#define LIRO_MWF_ADD_PARAM  0x0002052dUL   /* ObjMsg::AddParam(unsigned, const Param&) */
#define LIRO_MWF_SET_RELAY  0x000205abUL   /* ObjMsg::SetCommonRelayParam(unsigned, const Param&) */
#define LIRO_MWF_PU_CTOR    0x000233f9UL   /* ParamStd<unsigned>::ParamStd(unsigned) */
#define LIRO_MWF_PU_DTOR    0x000233e1UL   /* ParamStd<unsigned>::~ParamStd() */
#define LIRO_MWF_PI_CTOR    0x00023305UL   /* ParamStd<int>::ParamStd(int) */
#define LIRO_MWF_PI_DTOR    0x000232edUL   /* ParamStd<int>::~ParamStd() */
#define LIRO_MWF_ISSUE      0x0002840dUL   /* ObjIf::IssueCommandAsync(void*, ObjMsg*) */

/* libObj: Seq Liro-frame sender (Thumb) and the two return addresses the
 * 0x4089 dispatcher call leaves on the stack (SeqEMntExtStrobe and the
 * start-up sender). */
#define LIRO_SEND_OFF       0x00ad21f4UL
#define LIRO_RET_SEQ        0x009f22fbUL
#define LIRO_RET_INIT       0x00aea045UL
#define LIRO_SCAN_DOWN      256u    /* from our frame up to the saved lr */
#define LIRO_SCAN_UP        0x400u  /* from the saved lr into the caller */

typedef int (*liro_fn)(void *msg, unsigned char *frame, unsigned relay);
typedef int (*liro_vu2_fn)(void);
typedef int (*liro_send_fn)(void *self, const void *frame, int len, int a, int b);
typedef void (*liro_notify_fn)(int kind, const void *frame, unsigned a,
                               unsigned b, unsigned c, unsigned d);
typedef void *(*liro_objif_fn)(int idx);
typedef void (*liro_mwf_obj_fn)(void *o, unsigned a, unsigned b);
typedef void (*liro_mwf_val_fn)(void *o, unsigned v);
typedef void (*liro_mwf_dtor_fn)(void *o);
typedef unsigned (*liro_mwf_add_fn)(void *msg, unsigned id, const void *p);
typedef int (*liro_mwf_issue_fn)(void *objif, void *msg);

static liro_fn        g_orig[LIRO_N];
static unsigned long  g_cnt[LIRO_N];
static unsigned long  g_lr[LIRO_N];
static unsigned char  g_frm[LIRO_N][LIRO_FRM];
static unsigned char  g_frm_ok[LIRO_N];
static unsigned char  g_skip[LIRO_N];       /* 0 = hooked, see liro_hook_all */
static unsigned long  g_skip_cur[LIRO_N];   /* word found in the slot, for the report */
static unsigned long  g_ring_lr[2][LIRO_RING];
static unsigned char  g_ring_frm[2][LIRO_RING][LIRO_FRM];
static unsigned       g_ring_seq[2];
static unsigned long  g_ring_ord[2][LIRO_RING];
static unsigned long  g_ord[LIRO_N];       /* order of the last call, 1-based */
static unsigned long  g_calls;             /* frames seen since the last hook */
static unsigned long  g_fz[LIRO_N];        /* frames rewritten by liro_force */
static unsigned long  g_drop[LIRO_N];      /* frames dropped by liro_force */
static unsigned char  g_sent[2];           /* frame[8] really sent, rows 0/1 */
static unsigned char  g_sent_ok[2];

/* mode 6 */
static volatile int      g_s1_down;
static volatile int      g_s2_down;
static volatile unsigned g_act_ms;
static volatile int      g_real = -1;       /* 1 = flash mounted (last real frame) */
static volatile int      g_strobe = -1;     /* what Liro was told last, -1 unknown */
static unsigned long     g_seq_this;        /* object that sends 0x4089 */
static unsigned long     g_seq_queue;
static unsigned long     g_seq_relay;
static unsigned long     g_seq_found;
static unsigned long     g_seq_miss;
static unsigned long     g_seq_stale;
static liro_send_fn      g_send_fn;
static liro_vu2_fn       g_cap_fn;
static liro_vu2_fn       g_st_fn;
static unsigned long     g_vu2_base;
static unsigned          g_vu2_try_ms;
static int               g_st_prev = -1;
static unsigned          g_shot_prev;
static unsigned long     g_cap_last;
static unsigned long     g_st_last;
static unsigned long     g_inj_ok;
static unsigned long     g_inj_1;
static unsigned long     g_inj_0;
static unsigned long     g_inj_fail;
static unsigned long     g_steps;
static unsigned long     g_active_steps;
static unsigned long     g_last_inj;
static liro_notify_fn    g_notify_fn;
static unsigned long     g_notif;          /* status-pin notices issued */
static unsigned char     g_inj_buf[LIRO_INJ_BUF][16]
    __attribute__((aligned(16)));          /* stays valid: the notice keeps the pointer */
static unsigned          g_inj_seq;
static volatile int      g_inj_lock;
static unsigned          g_seq_row;        /* row the current sender came from */
static unsigned long     g_seq_other;      /* senders found on other rows */

/* mode 8 */
static unsigned long     g_mwf_base;       /* libMWF.so, 0 until resolved */
static unsigned          g_mwf_try_ms;
static liro_vu2_fn       g_extst_fn;       /* getExtStrobeStatus() */
static int               g_extst = -1;     /* its last value: 3 / 4 / 5 = mounted */
static int               g_cmd_want = -1;  /* what we last asked ObjCamera for */
/* Genuine 0x4089 frames observed on libObj's own thread.  The drive loop
 * compares this to detect the camera re-asserting "mounted" behind us. */
static volatile unsigned long g_cmd_ext_seq;
static unsigned long     g_cmd_last_ext;
/* 1 while still playback / image review is active.  The camera re-asserts a
 * genuine 0x4089 "mounted" frame on playback transitions; replaying our
 * unmount command during playback just fights the camera and burns the retry
 * budget, so we suspend the idle unmount until we return to Live View. */
static volatile int      g_cmd_pb;
static unsigned          g_cmd_pb_ms;
/* Timestamp of the last genuine 0x4089 frame (written by liro_note on the
 * libObj thread, read by liro_cmd_drive on the main tick). */
static volatile unsigned g_cmd_ext_ms;
/* Physical flash presence, latched from a GENUINE mounted indication before
 * we issue any command.  g_real / g_extst are downstream of our own commands:
 * once we command "unmount" for exposure simulation they both read 0, so they
 * must NOT be used to decide whether a flash is actually attached.  Latching
 * keeps the time gate alive so shooting can still ask for "mounted". */
static volatile int      g_phys_latched;
static unsigned long     g_phys_frames;
static unsigned          g_cmd_tries;
static unsigned          g_cmd_ms;
static int               g_cmd_stuck;      /* ObjCamera does not answer */
static unsigned          g_cmd_stuck_ms;   /* when it gave up, for periodic retry */
static unsigned long     g_cmd_ok;
static unsigned long     g_cmd_fail;
static unsigned long     g_cmd_noif;       /* ObjIf(8) not available */
static unsigned          g_cmd_relay = LIRO_CMD_RELAY0;
static int               g_cmd_rc;

static volatile int   g_install_called;
static volatile int   g_on;
static volatile int   g_mode;
/* Used by the menu toggle: 0 = restore stock camera exposure simulation,
 * 1 = keep mode 8 active (exposure simulation with working TTL / AF / HSS). */
static volatile int   g_menu_enabled = 1;
static unsigned       g_hooked;
static unsigned       g_skipped;
static unsigned       g_relaxed;
static unsigned long  g_base;
static unsigned long  g_seq;
static unsigned       g_sd_writes;
static unsigned long  g_last_total;
static int            g_dirty;
static char           g_rep[LIRO_REP_CAP];

/* Find the object that owns a Liro frame.  The converter is called from the
 * dispatcher (libObj 0xa902f0), whose frame only holds the command id and
 * the table base; the sender object is a callee-saved register of the caller
 * one frame up.  We look for our own saved return address (the dispatcher's
 * tail) or one of the two return addresses the 0x4089 senders leave, and
 * then try the words above it.  A word is accepted only when it looks
 * exactly like the sender: a readable queue at +4, the frame's relay at
 * +0x10 and the very ObjMsg at +0x18 that was handed to the converter. */
static void liro_capture_seq(const void *msg, unsigned long relay, unsigned row)
{
    volatile unsigned long anchor_word[1];
    unsigned long anchor;
    unsigned long r1 = g_base + LIRO_RET_SEQ;
    unsigned long r2 = g_base + LIRO_RET_INIT;
    unsigned long r3 = g_base + LIRO_RET_DISPATCH;
    unsigned long p;

    anchor_word[0] = 0;
    anchor = (unsigned long)anchor_word;
    __asm__ volatile("" : : "r"(anchor) : "memory");

    for (p = (anchor + 3u) & ~3UL; p < anchor + LIRO_SCAN_DOWN; p += 4u) {
        unsigned long w;
        unsigned k;

        if (!a7r3_pm_readable((const void *)p, 4u))
            break;
        w = *(const volatile unsigned long *)p;
        if (w != r1 && w != r2 && w != r3)
            continue;

        /* A dispatcher return address is the last word of its frame; our own
         * saved lr is 24 bytes below that frame. */
        if (w == r3)
            p += 24u;

        for (k = 0x24u; k <= LIRO_SCAN_UP; k += 4u) {
            unsigned long cand = *(const volatile unsigned long *)(p + k);
            unsigned long q;

            if (cand < 0x1000UL || (cand & 3u) != 0u)
                continue;
            /* the sender is not on the stack we are standing on */
            if (cand + 0x100000UL > anchor && cand < anchor + 0x100000UL)
                continue;
            if (!a7r3_pm_readable((const void *)cand, 0x1cu))
                continue;
            if (*(const volatile unsigned long *)(cand + 0x10u) != relay)
                continue;
            if (*(const volatile unsigned long *)(cand + 0x18u) !=
                (unsigned long)msg)
                continue;
            q = *(const volatile unsigned long *)(cand + 4u);
            if (!q || !a7r3_pm_readable((const void *)q, 4u))
                continue;
            g_seq_this = cand;
            g_seq_queue = q;
            g_seq_relay = relay;
            g_seq_row = row;
            g_seq_found++;
            if (row != LIRO_ROW_STROBE)
                g_seq_other++;
            return;
        }
        if (row == LIRO_ROW_STROBE)
            g_seq_miss++;
        return;
    }
    if (row == LIRO_ROW_STROBE)
        g_seq_miss++;
}

/* Called by every wrapper after the real converter returned.  Never logs and
 * never touches the card: this runs on libObj's own threads. */
static void liro_note(unsigned n, unsigned long lr, const unsigned char *frame,
                      int r, const void *msg)
{
    unsigned i;

    g_cnt[n]++;
    g_calls++;
    g_ord[n] = g_calls;
    g_lr[n] = lr;
    if (r != 0 || !frame)
        return;
    if (n == LIRO_ROW_STROBE || !g_seq_this) {
        unsigned long relay = (unsigned long)frame[4] |
                              ((unsigned long)frame[5] << 8) |
                              ((unsigned long)frame[6] << 16) |
                              ((unsigned long)frame[7] << 24);
        if (n == LIRO_ROW_STROBE) {
            g_real = frame[8] != 0 ? 1 : 0;
            /* Genuine frame from the camera: remember it and when it arrived.
             * Only an unexpected "mounted" frame that is NOT caused by
             * playback should interrupt the drive loop's retry budget. */
            g_cmd_ext_seq++;
            g_cmd_ext_ms = a7r3_now_ms();
            /* Latch PHYSICAL mount from a genuine frame.  liro_note() runs
             * before liro_force(), so frame[8] here is the converter's own
             * value, not our rewrite.  Once our ObjCamera command has told
             * Liro "unmount", later real frames carry 0, but that is our own
             * doing and must not erase the fact that a flash is attached. */
            if (frame[8] != 0) {
                g_phys_latched = 1;
                g_phys_frames++;
            }
        }
        if (g_seq_this && n == LIRO_ROW_STROBE) {
            if (!a7r3_pm_readable((const void *)g_seq_this, 0x1cu) ||
                *(const volatile unsigned long *)(g_seq_this + 0x18u) !=
                (unsigned long)msg ||
                g_seq_row != LIRO_ROW_STROBE) {
                g_seq_this = 0;
                g_seq_stale++;
            }
        }
        if (!g_seq_this)
            liro_capture_seq(msg, relay, n);
    }
    for (i = 0u; i < LIRO_FRM; i++)
        g_frm[n][i] = frame[i];
    g_frm_ok[n] = 1;
    if (n >= 2u && g_mode != 0)
        return;                     /* production mode: row 0/1 only */
    if (n < 2u) {
        unsigned s = g_ring_seq[n] & (LIRO_RING - 1u);
        g_ring_seq[n]++;
        g_ring_lr[n][s] = lr;
        g_ring_ord[n][s] = g_calls;
        for (i = 0u; i < LIRO_FRM; i++)
            g_ring_frm[n][s][i] = frame[i];
    }
}

/* 1 while the camera is doing something that needs the flash. */
static int liro_gate_active(unsigned now)
{
    if (g_s1_down || g_s2_down)
        return 1;
    return (unsigned)(now - g_act_ms) < LIRO_HOLD_MS;
}

/* Rewrite / drop, according to the gate mode.  Returns non-zero when the
 * frame must be reported as "not supported" to the dispatcher. */
static int liro_force(unsigned n, unsigned char *frame)
{
    int m = g_mode;

    if (n == LIRO_ROW_STROBE) {
        if (m == LIRO_MODE_GATE7) {
            /* "mounted" while the camera is idle is the one lie mode 1 told. */
            if (frame[8] != 0 && !liro_gate_active(a7r3_now_ms())) {
                frame[8] = 0;
                g_fz[n]++;
            }
            return 0;
        }
        if (m == 4 || m == 5) {
            g_drop[n]++;
            return 4;
        }
        if (m == 1 || m == 3) {
            frame[8] = 0;
            g_fz[n]++;
        }
    } else if (n == LIRO_ROW_LVD) {
        if (m == 2 || m == 3 || m == 5) {
            frame[8] = 1;
            g_fz[n]++;
        }
    }
    return 0;
}

/* Remember what really went out for the two rows liro_force() may touch. */
static void liro_sent(unsigned n, const unsigned char *frame, int dropped)
{
    if (n == LIRO_ROW_STROBE)
        g_strobe = dropped != 0 ? -1 : (int)frame[8];
    if (dropped != 0) {
        g_sent_ok[n] = 0;
        return;
    }
    g_sent[n] = frame[8];
    g_sent_ok[n] = 1;
}

#define LIRO_WRAP_DECL(n) \
    __attribute__((noinline, used, visibility("hidden"))) \
    static int liro_wrap_##n(void *msg, unsigned char *frame, unsigned relay);

#define LIRO_WRAP_ADDR(n) (void *)liro_wrap_##n,

#define LIRO_WRAP(n) \
    __attribute__((noinline, used, visibility("hidden"))) \
    static int liro_wrap_##n(void *msg, unsigned char *frame, unsigned relay) \
    { \
        int r; \
        int f; \
        if (!g_orig[n]) \
            return 4; \
        r = g_orig[n](msg, frame, relay); \
        liro_note((unsigned)(n), (unsigned long)__builtin_return_address(0), \
                  frame, r, msg); \
        if (r == 0) { \
            f = liro_force((unsigned)(n), frame); \
            if ((unsigned)(n) < 2u) \
                liro_sent((unsigned)(n), frame, f); \
            if (f != 0) \
                return f; \
        } \
        return r; \
    }

LIRO_ALL(LIRO_WRAP_DECL)

/* One pointer per row.  The wrappers are ARM code in this build (bit 0
 * clear); the dispatcher reaches them through blx, so no Thumb bit is set. */
static void *const k_wrap[LIRO_N] = { LIRO_ALL(LIRO_WRAP_ADDR) };

LIRO_ALL(LIRO_WRAP)

static int liro_read32(unsigned long addr, unsigned long *out)
{
    if (!a7r3_pm_readable((const void *)addr, 4u))
        return -1;
    *out = *(const volatile unsigned long *)addr;
    return 0;
}

/* One 32-bit store into a table word.  The word is plain data: no cache flush
 * is needed, only a barrier so other cores see it.  libObj has no RELRO
 * segment, so its table pages are writable as mapped; should a page turn out
 * to be read-only anyway it is relaxed for this one store and put back to
 * read-only right after. */
static int liro_store32(unsigned long addr, unsigned long val)
{
    unsigned long page;
    int relaxed = 0;

    if (!a7r3_pm_readable((const void *)addr, 4u))
        return -1;
    if (!a7r3_pm_writable((const void *)addr, 4u)) {
        page = addr & ~(LIRO_PAGE - 1u);
        if (a7r3_sys3(LIRO_SYS_MPROTECT, (long)page, (long)LIRO_PAGE,
                      LIRO_PROT_RW) != 0)
            return -1;
        relaxed = 1;
        g_relaxed++;
    }
    *(volatile unsigned long *)addr = val;
    a7r3_dsb();
    if (relaxed)
        (void)a7r3_sys3(LIRO_SYS_MPROTECT, (long)page, (long)LIRO_PAGE,
                        LIRO_PROT_R);
    return 0;
}

static int liro_parse_mode(const char *buf, unsigned len)
{
    unsigned i;

    for (i = 0u; i < len; i++) {
        char c = buf[i];
        if (c >= '0' && c <= '8')
            return (int)(c - '0');
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n')
            return 0;               /* something else first: record only */
    }
    return 0;                       /* whitespace-only gate: record only */
}

/* -1 = no gate file at all, 0..5 = mode */
static int liro_read_gate(void)
{
    char buf[16];
    int n;

    if (a7r3_file_exists(LIRO_GATE_TMP)) {
        int fd = a7r3_open(LIRO_GATE_TMP, A7R3_O_RDONLY, 0);
        if (fd < 0)
            return 0;
        n = (int)a7r3_read(fd, buf, (unsigned)sizeof(buf));
        a7r3_close(fd);
        return n > 0 ? liro_parse_mode(buf, (unsigned)n) : 0;
    }
    n = a7r3_shutter_sfx_read_sd_file(LIRO_GATE_SD, (uint8_t *)buf,
                                      (unsigned)sizeof(buf));
    if (n > 0)
        return liro_parse_mode(buf, (unsigned)n);
    return -1;
}

/* Push one 0x4089 frame to Liro through the sender's own queue.  The frame
 * is the one the camera sends, with the payload byte replaced, and it is
 * announced with the same status-pin notice SeqEMntExtStrobe issues after a
 * real frame.  The buffer is static and rotated: the notice carries the
 * frame pointer on, so it has to stay valid and unchanged for a while. */
static int liro_inject(int val)
{
    unsigned char *f;
    unsigned long self = g_seq_this;
    unsigned long q;
    unsigned long relay;
    unsigned i;
    int rc;

    if (!self || !g_send_fn || !g_base)
        return -1;
    if (__sync_lock_test_and_set(&g_inj_lock, 1) != 0)
        return -1;
    if (!a7r3_pm_readable((const void *)self, 0x14u))
        goto out;
    q = *(const volatile unsigned long *)(self + 4u);
    if (!q || !a7r3_pm_readable((const void *)q, 4u))
        goto out;
    relay = *(const volatile unsigned long *)(self + 0x10u);
    f = g_inj_buf[g_inj_seq & (LIRO_INJ_BUF - 1u)];
    g_inj_seq++;
    for (i = 0u; i < 16u; i++)
        f[i] = 0;
    f[0] = 5;
    f[1] = 0;
    f[2] = 0x89;
    f[3] = 0x40;
    f[4] = (unsigned char)relay;
    f[5] = (unsigned char)(relay >> 8);
    f[6] = (unsigned char)(relay >> 16);
    f[7] = (unsigned char)(relay >> 24);
    f[8] = (unsigned char)(val != 0 ? 1 : 0);
    rc = g_send_fn((void *)self, f, 9, 0, 0);
    if (rc == 0) {
        g_inj_ok++;
        if (val != 0)
            g_inj_1++;
        else
            g_inj_0++;
        if (g_notify_fn) {
            g_notify_fn(7, f, 0xffu, 0xffu, 0xffu, (unsigned)f[8]);
            g_notif++;
        }
    } else {
        g_inj_fail++;
    }
    __sync_lock_release(&g_inj_lock);
    return rc;
out:
    __sync_lock_release(&g_inj_lock);
    return -1;
}

static void liro_vu2_resolve(unsigned now)
{
    unsigned long b;

    if (g_cap_fn && g_st_fn)
        return;
    if (g_vu2_try_ms && (unsigned)(now - g_vu2_try_ms) < LIRO_VU2_RETRY_MS)
        return;
    g_vu2_try_ms = now ? now : 1u;
    b = a7r3_mod_base(LIRO_VU2_LIB);
    if (!b)
        return;
    if (!a7r3_pm_readable((const void *)(b + LIRO_VU2_CAP_ST), 4u) ||
        !a7r3_pm_readable((const void *)(b + LIRO_VU2_SELFT), 4u))
        return;
    g_vu2_base = b;
    g_cap_fn = (liro_vu2_fn)(void *)(b + LIRO_VU2_CAP_ST);
    g_st_fn = (liro_vu2_fn)(void *)(b + LIRO_VU2_SELFT);
    a7r3_log_hex("LIRO_VU2=", b);
}

static void liro_extst_resolve(unsigned now)
{
    if (g_extst_fn)
        return;
    liro_vu2_resolve(now);           /* caches g_vu2_base */
    if (!g_vu2_base)
        return;
    if (!a7r3_pm_readable((const void *)(g_vu2_base + LIRO_VU2_EXTST), 4u))
        return;
    g_extst_fn = (liro_vu2_fn)(void *)(g_vu2_base + LIRO_VU2_EXTST);
    a7r3_log_hex("LIRO_EXTST=", g_vu2_base + LIRO_VU2_EXTST);
}

static void liro_mwf_resolve(unsigned now)
{
    unsigned long b;

    if (g_mwf_base)
        return;
    if (g_mwf_try_ms && (unsigned)(now - g_mwf_try_ms) < LIRO_VU2_RETRY_MS)
        return;
    g_mwf_try_ms = now ? now : 1u;
    b = a7r3_mod_base(LIRO_MWF_LIB);
    if (!b)
        return;
    if (!a7r3_pm_readable((const void *)(b + LIRO_MWF_MSG_CTOR), 4u) ||
        !a7r3_pm_readable((const void *)(b + LIRO_MWF_ISSUE), 4u))
        return;
    g_mwf_base = b;
    a7r3_log_hex("LIRO_MWF=", b);
}

/* Issue ObjCamera's own "E-mount external strobe" command with the value we
 * want.  The objects are built the way libObj 0x006ca194 builds them: an
 * ObjMsg (8 bytes: body pointer + vtable) carrying the common relay parameter
 * and param 0x972a, then ObjIf(8)->IssueCommandAsync().  Both Param objects
 * are 8 bytes as well (value + vtable) and are destroyed right after
 * AddParam, which copies them. */
static int liro_cmd_strobe(int mounted)
{
    void *objif;
    unsigned pu[2];
    unsigned pi[2];
    unsigned msg[2];
    int rc;

    if (!g_base || !g_mwf_base)
        return -1;
    objif = ((liro_objif_fn)(void *)(g_base + LIRO_OBJIF_FN + 1u))(LIRO_OBJIF_CAMERA);
    if (!objif) {
        g_cmd_noif++;
        return -2;
    }
    ((liro_mwf_obj_fn)(void *)(g_mwf_base + LIRO_MWF_MSG_CTOR))(msg, LIRO_MSG_CAT,
                                                               LIRO_MSG_STROBE);
    ((liro_mwf_val_fn)(void *)(g_mwf_base + LIRO_MWF_PU_CTOR))(pu, g_cmd_relay++);
    ((liro_mwf_add_fn)(void *)(g_mwf_base + LIRO_MWF_SET_RELAY))(msg, 1u, pu);
    ((liro_mwf_dtor_fn)(void *)(g_mwf_base + LIRO_MWF_PU_DTOR))(pu);
    ((liro_mwf_val_fn)(void *)(g_mwf_base + LIRO_MWF_PI_CTOR))(pi,
        mounted ? LIRO_STROBE_MOUNT : LIRO_STROBE_NONE);
    ((liro_mwf_add_fn)(void *)(g_mwf_base + LIRO_MWF_ADD_PARAM))(msg,
        LIRO_PARAM_STROBE, pi);
    ((liro_mwf_dtor_fn)(void *)(g_mwf_base + LIRO_MWF_PI_DTOR))(pi);
    rc = ((liro_mwf_issue_fn)(void *)(g_mwf_base + LIRO_MWF_ISSUE))(objif, msg);
    ((liro_mwf_dtor_fn)(void *)(g_mwf_base + LIRO_MWF_MSG_DTOR))(msg);
    g_cmd_rc = rc;
    if (rc == 0)
        g_cmd_ok++;
    else
        g_cmd_fail++;
    return rc;
}

/* 1 while a flash is physically mounted.  Prefer the boot-time latch: g_real
 * and g_extst are downstream of our own "unmount" command and both read 0
 * once exposure simulation is on, which would leave the gate stuck closed
 * during shooting (TTL/HSS never re-enabled). */
static int liro_cmd_mounted(void)
{
    if (g_phys_latched)
        return 1;
    return g_real == 1 || g_extst == 3 || g_extst == 4 || g_extst == 5;
}

/* Mode 8 state machine, on every tick: ask ObjCamera for the value Liro
 * should have.  g_strobe is what the last 0x4089 frame carried, so a command
 * that produced no frame simply leaves us out of sync and is retried. */
static void liro_cmd_drive(unsigned now)
{
    int active;
    int want;
    unsigned gap;

    if (!g_mwf_base) {
        liro_mwf_resolve(now);
        if (!g_mwf_base)
            return;
    }
    if (!liro_cmd_mounted())
        return;                     /* no flash: never claim "mounted" */
    if (!g_menu_enabled) {
        if (g_strobe != 1) {
            if (g_cmd_ms && (unsigned)(now - g_cmd_ms) < LIRO_CMD_PB_GAP_MS)
                return;
            g_cmd_ms = now;
            liro_cmd_strobe(1);     /* restore stock camera exposure simulation */
            g_dirty = 1;
        }
        g_cmd_tries = 0;
        g_cmd_stuck = 0;
        return;
    }
    if (g_cmd_pb) {
        /* Playback / image review: let the camera own 0x4089.  Snapshot the
         * frame state lazily so the very first tick back in Live View issues
         * an unmount command instead of believing the stale pre-playback
         * "unmount" state.  g_cmd_pb_ms suppresses trailing playback frames
         * for 500 ms on the way out. */
        g_cmd_want = -1;
        g_cmd_last_ext = g_cmd_ext_seq;
        g_cmd_pb_ms = 0;
        g_cmd_tries = 0;
        g_cmd_stuck = 0;
        g_cmd_ms = 0;
        return;
    }
    active = liro_gate_active(now);
    if (active)
        g_active_steps++;
    want = active ? 1 : 0;
    if (want != g_cmd_want) {       /* new transition: retry from scratch */
        g_cmd_want = want;
        g_cmd_tries = 0;
        g_cmd_stuck = 0;
    }
    if (g_cmd_ext_seq != g_cmd_last_ext &&
        (unsigned)(now - g_cmd_ext_ms) >= LIRO_CMD_PB_GAP_MS &&
        (!g_cmd_pb_ms || (unsigned)(now - g_cmd_pb_ms) >= LIRO_CMD_PB_GAP_MS)) {
        /* A genuine frame that did not come from the playback burst or its
         * 500 ms settle window changed Liro's state underneath us: retry even
         * if previously stuck. */
        g_cmd_last_ext = g_cmd_ext_seq;
        g_cmd_tries = 0;
        g_cmd_stuck = 0;
    }
    if (want == g_strobe) {         /* Liro already has the value */
        g_cmd_tries = 0;
        return;
    }
    if (g_cmd_pb_ms) {
        /* Leaving playback: ignore trailing camera frames for 500 ms, then
         * clear the settle marker so retry/gap timers return to normal. */
        if ((unsigned)(now - g_cmd_pb_ms) < LIRO_CMD_PB_GAP_MS)
            return;
        g_cmd_pb_ms = 0;
        g_cmd_last_ext = g_cmd_ext_seq;
        g_cmd_ext_ms = now;
    }
    if (g_cmd_stuck) {
        /* Give a stuck loop another chance; retry faster on the way out of
         * playback so exposure simulation returns promptly. */
        gap = g_cmd_pb_ms ? LIRO_CMD_PB_GAP_MS : LIRO_CMD_RETRY_MS;
        if ((unsigned)(now - g_cmd_stuck_ms) < gap)
            return;
        g_cmd_stuck = 0;
        g_cmd_tries = 0;
    }
    gap = g_cmd_pb_ms ? LIRO_CMD_PB_GAP_MS : LIRO_CMD_GAP_MS;
    if (g_cmd_ms && (unsigned)(now - g_cmd_ms) < gap)
        return;
    if (g_cmd_tries >= LIRO_CMD_TRIES) {
        g_cmd_stuck = 1;            /* ObjCamera does not answer: give up */
        g_cmd_stuck_ms = now;
        return;
    }
    g_cmd_ms = now;
    g_cmd_tries++;
    (void)liro_cmd_strobe(want);
}

/* Used by the menu toggle: 0 = restore stock camera exposure simulation,
 * 1 = keep mode 8 active (exposure simulation with working TTL / AF / HSS). */
int a7r3_liro_menu_enabled(void)
{
    return g_menu_enabled != 0 ? 1 : 0;
}

/* CONFIG.CFG load restores the user's toggle but must not claim a flash is
 * physically attached: only a genuine mounted frame or a manual menu toggle
 * latches g_phys_latched. */
void a7r3_liro_menu_clear_phys_latch(void)
{
    if (!g_phys_frames)
        g_phys_latched = 0;
}

int a7r3_liro_menu_ready(void)
{
    return g_install_called && g_on ? 1 : 0;
}

/* Called by the menu toggle: disable the mode 8 gate by restoring Liro to
 * the true "mounted" state before stopping the state machine. */
void a7r3_liro_menu_set_enabled(int on)
{
    g_menu_enabled = on != 0 ? 1 : 0;
    a7r3_dsb();
    if (!g_menu_enabled && g_mode == LIRO_MODE_CMD && g_on && g_base) {
        if (g_strobe == 0 && g_mwf_base && liro_cmd_mounted())
            (void)liro_cmd_strobe(1);
    } else if (g_menu_enabled) {
        /* Turning ON must force a fresh evaluation.  While the toggle was
         * OFF the drive loop was suspended, so g_strobe / g_cmd_want / the
         * stuck flags can be stale: if g_strobe still reads 0 (last real
         * frame carried "unmount" from an earlier command) the loop would
         * see want==g_strobe and skip the command, leaving exposure
         * simulation off until a full reboot clears those caches.  Reset
         * them so the next tick always re-issues the unmount command. */
        g_strobe = -1;
        g_cmd_want = -1;
        g_cmd_last_ext = g_cmd_ext_seq;
        g_cmd_tries = 0;
        g_cmd_stuck = 0;
        g_cmd_ms = 0;
        g_cmd_pb_ms = 0;
        /* A re-inject (pressing EXEC again) is NOT a full reboot: the camera
         * does not re-emit a genuine 0x4089 "mounted" frame because the flash
         * was already attached before the plugin was loaded.  liro_gate_reset()
         * cleared g_phys_latched, so liro_cmd_mounted() would return 0 and
         * liro_cmd_drive() would never command "unmount" -> exposure
         * simulation stays off until a real reboot.  Turning this toggle ON
         * is an explicit statement that a flash is attached and mode 8 should
         * run, so latch physical presence here.  Harmless with no flash: the
         * unmount command is a no-op and Liro already thinks "no strobe". */
        g_phys_latched = 1;
    }
    g_dirty = 1;
    a7r3_log_hex("LIRO_MENU=", (unsigned long)g_menu_enabled);
}

/* Runs on every tick (15..25 ms), not on the 500 ms beat: the lie has to end
 * before the camera starts a capture. */
static void liro_gate_step(unsigned now, unsigned *last_st_ms)
{
    int active;
    int want;

    if (g_s1_down || g_s2_down)
        g_act_ms = now;

    if ((unsigned)(now - *last_st_ms) >= LIRO_ST_MS) {
        unsigned shot;

        *last_st_ms = now;
        if (!g_cap_fn || !g_st_fn)
            liro_vu2_resolve(now);
        if (g_cap_fn) {
            int cap = g_cap_fn();
            g_cap_last = (unsigned long)cap;
            if (cap != 0)
                g_act_ms = now;
        }
        if (g_st_fn) {
            int st = g_st_fn();
            g_st_last = (unsigned long)st;
            if (st != g_st_prev) {
                g_st_prev = st;
                g_act_ms = now;
            }
        }
        shot = a7r3_shutter_sfx_get_shot_seq();
        if (shot != g_shot_prev) {
            g_shot_prev = shot;
            g_act_ms = now;
        }
        if (g_mode == LIRO_MODE_CMD) {
            liro_extst_resolve(now);
            if (g_extst_fn)
                g_extst = g_extst_fn();
        }
        if (g_mode == LIRO_MODE_CMD && g_vu2_base &&
            a7r3_pm_readable((const void *)(g_vu2_base + LIRO_VU2_PB_STAT), 4u)) {
            unsigned st = *(const volatile unsigned *)(g_vu2_base + LIRO_VU2_PB_STAT);
            int pb = ((st & LIRO_VU2_PB_MASK) == LIRO_VU2_PB_SINGLE &&
                      (st & LIRO_VU2_PB_HIDE) == 0u) ? 1 : 0;
            if (pb != g_cmd_pb) {
                g_cmd_pb = pb;
                if (!pb) {
                    /* Leaving playback: give the camera one tick (500 ms) to
                     * settle before we re-issue the unmount command, and
                     * ignore any trailing playback frame so it does not reset
                     * our retry budget. */
                    g_cmd_pb_ms = now + 1u;
                    g_cmd_last_ext = g_cmd_ext_seq;
                    g_cmd_ext_ms = now;
                    g_cmd_stuck = 0;
                    g_cmd_tries = 0;
                }
            }
        }
    }

    g_steps++;
    if (g_mode == LIRO_MODE_CMD) {
        if (!g_menu_enabled) {
            /* Menu switched off: let Liro keep its stock "mounted" state. */
            return;
        }
        liro_cmd_drive(now);
        return;
    }
    if (g_real != 1)
        return;                     /* no flash mounted: nothing to hide */
    active = liro_gate_active(now);
    if (active)
        g_active_steps++;
    want = active ? 1 : 0;
    if (want != g_strobe) {
        if (liro_inject(want) == 0)
            g_strobe = want;
    }
}

/* Observer on the key queue: runs before the camera sees the key. */
static int liro_key_cb(unsigned code, unsigned status)
{
    int down = status != 0u;

    if (code == A7R3_KEY_S1 || code == A7R3_KEY_REMOTE_S1)
        g_s1_down = down;
    else if (code == A7R3_KEY_S2 || code == A7R3_KEY_REMOTE_S2)
        g_s2_down = down;
    else
        return 0;
    if (!down)
        return 0;
    g_act_ms = a7r3_now_ms();
    if ((g_mode == LIRO_MODE_GATE || g_mode == LIRO_MODE_GATE7) &&
        g_real == 1 && g_strobe != 1) {
        if (liro_inject(1) == 0)
            g_strobe = 1;
    }
    return 0;
}

static unsigned liro_put_int(char *b, unsigned cap, unsigned len, int v)
{
    if (v < 0)
        len = a7r3_txt_put(b, cap, len, "-");
    return a7r3_txt_dec(b, cap, len,
                        (unsigned)(v < 0 ? -(long)v : (long)v));
}

static unsigned liro_put_hex2(char *b, unsigned cap, unsigned len, unsigned v)
{
    char t[3];
    static const char hx[16] = { '0', '1', '2', '3', '4', '5', '6', '7',
                                 '8', '9', 'a', 'b', 'c', 'd', 'e', 'f' };
    t[0] = hx[(v >> 4) & 15u];
    t[1] = hx[v & 15u];
    t[2] = 0;
    return a7r3_txt_put(b, cap, len, t);
}

static unsigned liro_put_frame(char *b, unsigned cap, unsigned len,
                               const unsigned char *f)
{
    unsigned i;

    for (i = 0u; i < LIRO_FRM; i++)
        len = liro_put_hex2(b, cap, len, (unsigned)f[i]);
    return len;
}

static void liro_write_report(void)
{
    unsigned cap = (unsigned)sizeof(g_rep);
    unsigned len = 0u;
    unsigned i, k;
    unsigned long total = 0;
    unsigned long forced = 0;
    unsigned long dropped = 0;

    for (i = 0u; i < LIRO_N; i++) {
        total += g_cnt[i];
        forced += g_fz[i];
        dropped += g_drop[i];
    }

    len = a7r3_txt_put(g_rep, cap, len, "LIRO seq=");
    len = a7r3_txt_dec(g_rep, cap, len, (unsigned)g_seq);
    len = a7r3_txt_put(g_rep, cap, len, " on=");
    len = a7r3_txt_dec(g_rep, cap, len, (unsigned)g_on);
    len = a7r3_txt_put(g_rep, cap, len, " mode=");
    len = a7r3_txt_dec(g_rep, cap, len, (unsigned)g_mode);
    len = a7r3_txt_put(g_rep, cap, len, " hooked=");
    len = a7r3_txt_dec(g_rep, cap, len, g_hooked);
    len = a7r3_txt_put(g_rep, cap, len, "/");
    len = a7r3_txt_dec(g_rep, cap, len, (unsigned)LIRO_N);
    len = a7r3_txt_put(g_rep, cap, len, " skip=");
    len = a7r3_txt_dec(g_rep, cap, len, g_skipped);
    len = a7r3_txt_put(g_rep, cap, len, " total=");
    len = a7r3_txt_dec(g_rep, cap, len, (unsigned)total);
    len = a7r3_txt_put(g_rep, cap, len, " calls=");
    len = a7r3_txt_dec(g_rep, cap, len, (unsigned)g_calls);
    len = a7r3_txt_put(g_rep, cap, len, " forced=");
    len = a7r3_txt_dec(g_rep, cap, len, (unsigned)forced);
    len = a7r3_txt_put(g_rep, cap, len, " dropped=");
    len = a7r3_txt_dec(g_rep, cap, len, (unsigned)dropped);
    len = a7r3_txt_put(g_rep, cap, len, " base=");
    len = a7r3_txt_hex(g_rep, cap, len, g_base);
    len = a7r3_txt_put(g_rep, cap, len, "\n");

    len = a7r3_txt_put(g_rep, cap, len, "gate real=");
    len = liro_put_int(g_rep, cap, len, g_real);
    len = a7r3_txt_put(g_rep, cap, len, " told=");
    len = liro_put_int(g_rep, cap, len, g_strobe);
    len = a7r3_txt_put(g_rep, cap, len, " seq=");
    len = a7r3_txt_hex(g_rep, cap, len, g_seq_this);
    len = a7r3_txt_put(g_rep, cap, len, " q=");
    len = a7r3_txt_hex(g_rep, cap, len, g_seq_queue);
    len = a7r3_txt_put(g_rep, cap, len, " relay=");
    len = a7r3_txt_hex(g_rep, cap, len, g_seq_relay);
    len = a7r3_txt_put(g_rep, cap, len, " found=");
    len = a7r3_txt_dec(g_rep, cap, len, (unsigned)g_seq_found);
    len = a7r3_txt_put(g_rep, cap, len, " miss=");
    len = a7r3_txt_dec(g_rep, cap, len, (unsigned)g_seq_miss);
    len = a7r3_txt_put(g_rep, cap, len, " stale=");
    len = a7r3_txt_dec(g_rep, cap, len, (unsigned)g_seq_stale);
    len = a7r3_txt_put(g_rep, cap, len, " cap=");
    len = a7r3_txt_dec(g_rep, cap, len, (unsigned)g_cap_last);
    len = a7r3_txt_put(g_rep, cap, len, " st=");
    len = a7r3_txt_dec(g_rep, cap, len, (unsigned)g_st_last);
    len = a7r3_txt_put(g_rep, cap, len, " s1=");
    len = a7r3_txt_dec(g_rep, cap, len, (unsigned)g_s1_down);
    len = a7r3_txt_put(g_rep, cap, len, " s2=");
    len = a7r3_txt_dec(g_rep, cap, len, (unsigned)g_s2_down);
    len = a7r3_txt_put(g_rep, cap, len, " inj_ok=");
    len = a7r3_txt_dec(g_rep, cap, len, (unsigned)g_inj_ok);
    len = a7r3_txt_put(g_rep, cap, len, " inj1=");
    len = a7r3_txt_dec(g_rep, cap, len, (unsigned)g_inj_1);
    len = a7r3_txt_put(g_rep, cap, len, " inj0=");
    len = a7r3_txt_dec(g_rep, cap, len, (unsigned)g_inj_0);
    len = a7r3_txt_put(g_rep, cap, len, " injfail=");
    len = a7r3_txt_dec(g_rep, cap, len, (unsigned)g_inj_fail);
    len = a7r3_txt_put(g_rep, cap, len, " steps=");
    len = a7r3_txt_dec(g_rep, cap, len, (unsigned)g_steps);
    len = a7r3_txt_put(g_rep, cap, len, " active=");
    len = a7r3_txt_dec(g_rep, cap, len, (unsigned)g_active_steps);
    len = a7r3_txt_put(g_rep, cap, len, " notif=");
    len = a7r3_txt_dec(g_rep, cap, len, (unsigned)g_notif);
    len = a7r3_txt_put(g_rep, cap, len, " row=");
    len = a7r3_txt_dec(g_rep, cap, len, g_seq_row);
    len = a7r3_txt_put(g_rep, cap, len, " other=");
    len = a7r3_txt_dec(g_rep, cap, len, (unsigned)g_seq_other);
    len = a7r3_txt_put(g_rep, cap, len, " vu2=");
    len = a7r3_txt_hex(g_rep, cap, len, g_vu2_base);
    len = a7r3_txt_put(g_rep, cap, len, "\n");

    len = a7r3_txt_put(g_rep, cap, len, "cmd mwf=");
    len = a7r3_txt_hex(g_rep, cap, len, g_mwf_base);
    len = a7r3_txt_put(g_rep, cap, len, " phys=");
    len = liro_put_int(g_rep, cap, len, g_phys_latched);
    len = a7r3_txt_put(g_rep, cap, len, " pf=");
    len = a7r3_txt_dec(g_rep, cap, len, (unsigned)g_phys_frames);
    len = a7r3_txt_put(g_rep, cap, len, " ext=");
    len = liro_put_int(g_rep, cap, len, g_extst);
    len = a7r3_txt_put(g_rep, cap, len, " want=");
    len = liro_put_int(g_rep, cap, len, g_cmd_want);
    len = a7r3_txt_put(g_rep, cap, len, " ok=");
    len = a7r3_txt_dec(g_rep, cap, len, (unsigned)g_cmd_ok);
    len = a7r3_txt_put(g_rep, cap, len, " fail=");
    len = a7r3_txt_dec(g_rep, cap, len, (unsigned)g_cmd_fail);
    len = a7r3_txt_put(g_rep, cap, len, " noif=");
    len = a7r3_txt_dec(g_rep, cap, len, (unsigned)g_cmd_noif);
    len = a7r3_txt_put(g_rep, cap, len, " rc=");
    len = liro_put_int(g_rep, cap, len, g_cmd_rc);
    len = a7r3_txt_put(g_rep, cap, len, " tries=");
    len = a7r3_txt_dec(g_rep, cap, len, g_cmd_tries);
    len = a7r3_txt_put(g_rep, cap, len, " eframe=");
    len = a7r3_txt_dec(g_rep, cap, len, (unsigned)g_cmd_ext_seq);
    len = a7r3_txt_put(g_rep, cap, len, " strobe= ");
    len = liro_put_int(g_rep, cap, len, g_strobe);
    len = a7r3_txt_put(g_rep, cap, len, "menu=");
    len = liro_put_int(g_rep, cap, len, g_menu_enabled);
    len = a7r3_txt_put(g_rep, cap, len, " stuck=");
    len = a7r3_txt_dec(g_rep, cap, len, (unsigned)g_cmd_stuck);
    len = a7r3_txt_put(g_rep, cap, len, " pb=");
    len = liro_put_int(g_rep, cap, len, g_cmd_pb);
    len = a7r3_txt_put(g_rep, cap, len, "\n");

    for (i = 0u; i < LIRO_N; i++) {
        if (g_skip[i] != 0) {
            len = a7r3_txt_put(g_rep, cap, len, "skip ");
            len = a7r3_txt_dec(g_rep, cap, len, i);
            len = a7r3_txt_put(g_rep, cap, len, " ");
            len = a7r3_txt_put(g_rep, cap, len, k_defs[i].name);
            len = a7r3_txt_put(g_rep, cap, len, " why=");
            len = a7r3_txt_dec(g_rep, cap, len, (unsigned)g_skip[i]);
            len = a7r3_txt_put(g_rep, cap, len, " cur=");
            len = a7r3_txt_hex(g_rep, cap, len, g_skip_cur[i]);
            len = a7r3_txt_put(g_rep, cap, len, " want=");
            len = a7r3_txt_hex(g_rep, cap, len, g_base + k_defs[i].orig);
            len = a7r3_txt_put(g_rep, cap, len, "\n");
            continue;
        }
        if (g_cnt[i] == 0)
            continue;
        len = a7r3_txt_put(g_rep, cap, len, "[");
        len = a7r3_txt_dec(g_rep, cap, len, i);
        len = a7r3_txt_put(g_rep, cap, len, "] ");
        len = a7r3_txt_put(g_rep, cap, len, k_defs[i].name);
        len = a7r3_txt_put(g_rep, cap, len, " n=");
        len = a7r3_txt_dec(g_rep, cap, len, (unsigned)g_cnt[i]);
        len = a7r3_txt_put(g_rep, cap, len, " last#=");
        len = a7r3_txt_dec(g_rep, cap, len, (unsigned)g_ord[i]);
        len = a7r3_txt_put(g_rep, cap, len, " lr=");
        len = a7r3_txt_hex(g_rep, cap, len, g_lr[i]);
        len = a7r3_txt_put(g_rep, cap, len, g_frm_ok[i] ? " f=" : " f=-");
        if (g_frm_ok[i])
            len = liro_put_frame(g_rep, cap, len, g_frm[i]);
        if (i < 2u && (g_sent_ok[i] != 0 || g_drop[i] != 0)) {
            len = a7r3_txt_put(g_rep, cap, len, " sent=");
            if (g_sent_ok[i] != 0)
                len = a7r3_txt_hex(g_rep, cap, len, g_sent[i]);
            else
                len = a7r3_txt_put(g_rep, cap, len, "drop");
        }
        if (g_fz[i] != 0) {
            len = a7r3_txt_put(g_rep, cap, len, " fz=");
            len = a7r3_txt_dec(g_rep, cap, len, (unsigned)g_fz[i]);
        }
        if (g_drop[i] != 0) {
            len = a7r3_txt_put(g_rep, cap, len, " drop=");
            len = a7r3_txt_dec(g_rep, cap, len, (unsigned)g_drop[i]);
        }
        len = a7r3_txt_put(g_rep, cap, len, "\n");
    }

    for (k = 0u; k < 2u; k++) {
        for (i = 0u; i < LIRO_RING; i++) {
            if (g_ring_lr[k][i] == 0)
                continue;
            len = a7r3_txt_put(g_rep, cap, len, "ring");
            len = a7r3_txt_dec(g_rep, cap, len, k);
            len = a7r3_txt_put(g_rep, cap, len, " ");
            len = a7r3_txt_dec(g_rep, cap, len, i);
            len = a7r3_txt_put(g_rep, cap, len, " #=");
            len = a7r3_txt_dec(g_rep, cap, len, (unsigned)g_ring_ord[k][i]);
            len = a7r3_txt_put(g_rep, cap, len, " lr=");
            len = a7r3_txt_hex(g_rep, cap, len, g_ring_lr[k][i]);
            len = a7r3_txt_put(g_rep, cap, len, " f=");
            len = liro_put_frame(g_rep, cap, len, g_ring_frm[k][i]);
            len = a7r3_txt_put(g_rep, cap, len, "\n");
        }
    }

    (void)a7r3_shutter_sfx_write_sd_file(LIRO_REP_DIR, LIRO_REP_REL,
                                         (const uint8_t *)g_rep, len);
    g_seq++;
}

/* g_skip reasons: 1 unreadable, 2 word is not the proven converter,
 * 3 store / read-back failed (page not writable and could not be relaxed). */
static void liro_hook_all(void)
{
    unsigned i;
    /* Production (mode 8 and menu-driven): hook only row 0 (0x4089) and
     * row 1 (0x4098). Debug mode 0 wraps all 62 converters for probing. */
    unsigned limit = (g_mode == 0) ? LIRO_N : 2u;

    g_hooked = 0;
    g_skipped = 0;
    g_calls = 0;
    g_ring_seq[0] = 0;
    g_ring_seq[1] = 0;
    for (i = 0u; i < LIRO_RING; i++) {
        g_ring_lr[0][i] = 0;
        g_ring_lr[1][i] = 0;
    }
    for (i = 0u; i < limit; i++) {
        unsigned long addr = g_base + k_defs[i].slot;
        unsigned long cur = 0;
        unsigned long back = 0;

        g_skip[i] = 0;
        g_skip_cur[i] = 0;
        if (liro_read32(addr, &cur) != 0) {
            g_skip[i] = 1;
            g_skipped++;
            continue;
        }
        g_skip_cur[i] = cur;
        /* The slot is an R_ARM_RELATIVE word: at run time it holds the
         * converter plus the load bias of libObj. */
        if (cur != g_base + k_defs[i].orig && cur != k_defs[i].orig) {
            g_skip[i] = 2;
            g_skipped++;
            continue;
        }

        /* Everything the wrapper reads is in place before the word changes. */
        g_orig[i] = (liro_fn)(void *)cur;
        g_cnt[i] = 0;
        g_lr[i] = 0;
        g_frm_ok[i] = 0;
        g_ord[i] = 0;
        g_fz[i] = 0;
        g_drop[i] = 0;
        if (i < 2u) {
            g_sent[i] = 0;
            g_sent_ok[i] = 0;
        }
        a7r3_dsb();

        if (liro_store32(addr, (unsigned long)(void *)k_wrap[i]) != 0 ||
            liro_read32(addr, &back) != 0 ||
            back != (unsigned long)(void *)k_wrap[i]) {
            (void)liro_store32(addr, cur);
            g_orig[i] = 0;
            g_skip[i] = 3;
            g_skipped++;
            continue;
        }
        g_hooked++;
    }
    for (i = limit; i < LIRO_N; i++) {
        unsigned long addr = g_base + k_defs[i].slot;
        unsigned long cur = 0;

        /* In production mode (mode 8 and menu-driven) keep the 60 probe-only
         * rows untouched; only restore a slot if a previous debug session
         * left our wrapper installed. */
        if (liro_read32(addr, &cur) == 0 &&
            cur == (unsigned long)(void *)k_wrap[i] &&
            g_orig[i] != 0)
            (void)liro_store32(addr, (unsigned long)(void *)g_orig[i]);
    }
}

static void liro_gate_reset(void)
{
    g_s1_down = 0;
    g_s2_down = 0;
    g_act_ms = 0;
    g_real = -1;
    g_strobe = -1;
    g_seq_this = 0;
    g_seq_queue = 0;
    g_seq_relay = 0;
    g_seq_found = 0;
    g_seq_miss = 0;
    g_seq_stale = 0;
    g_send_fn = 0;
    g_cap_fn = 0;
    g_st_fn = 0;
    g_vu2_base = 0;
    g_vu2_try_ms = 0;
    g_st_prev = -1;
    g_shot_prev = 0;
    g_cap_last = 0;
    g_st_last = 0;
    g_inj_ok = 0;
    g_inj_1 = 0;
    g_inj_0 = 0;
    g_inj_fail = 0;
    g_steps = 0;
    g_active_steps = 0;
    g_last_inj = 0;
    g_notify_fn = 0;
    g_notif = 0;
    g_inj_seq = 0;
    g_inj_lock = 0;
    g_seq_row = 0;
    g_seq_other = 0;
    g_mwf_base = 0;
    g_mwf_try_ms = 0;
    g_extst_fn = 0;
    g_extst = -1;
    g_phys_latched = 0;
    g_phys_frames = 0;
    g_cmd_want = -1;
    g_cmd_ext_seq = 0;
    g_cmd_last_ext = 0;
    g_cmd_tries = 0;
    g_cmd_ms = 0;
    g_cmd_pb = 0;
    g_cmd_pb_ms = 0;
    g_cmd_ext_ms = 0;
    g_cmd_stuck = 0;
    g_cmd_stuck_ms = 0;
    g_cmd_ok = 0;
    g_cmd_fail = 0;
    g_cmd_noif = 0;
    g_cmd_relay = LIRO_CMD_RELAY0;
    g_cmd_rc = 0;
    g_menu_enabled = 1;
}

int a7r3_liro_install(void)
{
    int mode;

    if (g_install_called)
        return g_on ? 0 : -1;
    g_install_called = 1;
    g_on = 0;
    g_mode = 0;
    g_hooked = 0;
    g_skipped = 0;
    g_relaxed = 0;
    g_base = 0;
    g_seq = 0;
    g_sd_writes = 0;
    g_last_total = 0;
    g_dirty = 0;
    liro_gate_reset();

    mode = liro_read_gate();
    if (mode < 0) {
        /* v3.3 menu toggle drives mode 8 through the CONFIG.CFG setting; */
        mode = LIRO_MODE_CMD;
        a7r3_log_str("LIRO_MENU_MODE\n");
    }
    a7r3_input_set_liro_cb(liro_key_cb);

    g_base = a7r3_mod_base(LIRO_LIB);
    if (!g_base) {
        /* libObj is not mapped yet: stay armed, the tick retries every 10 s. */
        a7r3_log_str("LIRO_NOBASE\n");
        g_mode = mode;
        g_on = 1;
        g_dirty = 1;
        return 0;
    }
    g_send_fn = (liro_send_fn)(void *)(g_base + LIRO_SEND_OFF + 1u);
    g_notify_fn = (liro_notify_fn)(void *)(g_base + LIRO_NOTIFY_OFF + 1u);
    a7r3_log_hex("LIRO_BASE=", g_base);

    /* Refuse a table liro_force() was not written for. */
    if (k_defs[LIRO_ROW_STROBE].orig != LIRO_STROBE_ORIG ||
        k_defs[LIRO_ROW_LVD].orig != LIRO_LVD_ORIG) {
        a7r3_log_str("LIRO_BAD_TABLE\n");
        return -1;
    }

    g_mode = mode;
    a7r3_dsb();
    liro_hook_all();
    g_on = 1;
    g_dirty = 1;
    a7r3_log_hex("LIRO_HOOKED=", (unsigned long)g_hooked);
    a7r3_log_hex("LIRO_RELAXED=", (unsigned long)g_relaxed);
    a7r3_log_hex("LIRO_MODE=", (unsigned long)g_mode);
    return 0;
}

void a7r3_liro_tick(void)
{
    static unsigned last_ms;
    static unsigned last_sd_ms;
    static unsigned last_base_ms;
    static unsigned last_st_ms;
    static unsigned long last_cmd;
    unsigned now;
    unsigned i;
    unsigned long total = 0;
    int want;

    if (!g_install_called || !g_on)
        return;

    now = a7r3_now_ms();
    if ((g_mode == LIRO_MODE_GATE || g_mode == LIRO_MODE_GATE7 ||
         g_mode == LIRO_MODE_CMD) && g_base)
        liro_gate_step(now, &last_st_ms);

    if ((unsigned)(now - last_ms) < LIRO_TICK_MS)
        return;
    last_ms = now;

    if (!g_base) {
        /* The lookup re-reads /proc/self/maps; do not hammer it. */
        if ((unsigned)(now - last_base_ms) < LIRO_BASE_RETRY_MS)
            return;
        last_base_ms = now;
        g_base = a7r3_mod_base(LIRO_LIB);
        if (!g_base)
            return;
        g_send_fn = (liro_send_fn)(void *)(g_base + LIRO_SEND_OFF + 1u);
        g_notify_fn = (liro_notify_fn)(void *)(g_base + LIRO_NOTIFY_OFF + 1u);
        a7r3_log_hex("LIRO_BASE=", g_base);
        liro_hook_all();
        g_dirty = 1;
    }

    if ((unsigned)(now - last_sd_ms) < LIRO_SD_TICK_MS)
        return;
    last_sd_ms = now;

    want = liro_read_gate();
    if (want < 0)
        want = LIRO_MODE_CMD;       /* no gate: menu-driven mode 8 */
    if (want != g_mode) {
        g_mode = want;
        g_dirty = 1;
        a7r3_log_hex("LIRO_MODE=", (unsigned long)g_mode);
        if (g_base)
            liro_hook_all();
    }

    for (i = 0u; i < LIRO_N; i++)
        total += g_cnt[i];
    if (!g_dirty && total == g_last_total &&
        (g_inj_ok + g_inj_fail) == g_last_inj &&
        (g_cmd_ok + g_cmd_fail + g_cmd_noif) == last_cmd)
        return;
    g_dirty = 0;
    g_last_total = total;
    g_last_inj = g_inj_ok + g_inj_fail;
    last_cmd = g_cmd_ok + g_cmd_fail + g_cmd_noif;
    /* Diagnostic report is for gate-mode probing only; production mode 8
     * must not write A7R3EXT\LIRO.TXT to the SD card. */
    if (liro_read_gate() >= 0 && g_sd_writes < LIRO_SD_MAX) {
        liro_write_report();
        g_sd_writes++;
    }
}

void a7r3_liro_remove(void)
{
    unsigned i;

    if (!g_install_called || !g_on)
        return;

    /* Leave Liro with the truth before the hooks go away. */
    if (g_on && g_mode == LIRO_MODE_CMD && g_menu_enabled) {
        if (g_strobe == 0 && g_mwf_base && liro_cmd_mounted())
            (void)liro_cmd_strobe(1);
    } else if (g_real == 1 && g_strobe == 0) {
        (void)liro_inject(1);
    }
    a7r3_input_set_liro_cb(NULL);

    /* Restore every word that still holds our wrapper.  g_orig[] is left
     * alone: a wrapper that is running right now still needs it. */
    if (g_base) {
        for (i = 0u; i < LIRO_N; i++) {
            unsigned long addr;
            unsigned long cur = 0;

            if (g_skip[i] != 0)
                continue;
            addr = g_base + k_defs[i].slot;
            if (liro_read32(addr, &cur) == 0 &&
                cur == (unsigned long)(void *)k_wrap[i])
                (void)liro_store32(addr, (unsigned long)(void *)g_orig[i]);
        }
    }
    g_on = 0;
    g_mode = 0;
    g_hooked = 0;
    g_base = 0;
    g_install_called = 0;
    a7r3_log_str("LIRO_REMOVED\n");
}

int a7r3_liro_mode(void)
{
    return g_mode;
}

#endif /* A7R3_FEAT_LIRO */
