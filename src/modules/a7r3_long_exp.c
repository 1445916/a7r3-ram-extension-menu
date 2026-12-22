#include "a7r3_long_exp.h"
#include "a7r3_fb.h"
#include "a7r3_focus_bracket.h"
#include "a7r3_input.h"
#include "a7r3_shutter_sfx.h"
#include "a7r3_sys.h"
#include "../kmod/a7r3_fl4_abi.h"
#include <stdint.h>

/* Verified A7R3 v3.10 viewUnified2.so offsets */
#define VU2_DATASVC_READ_GOT    0x008cb978UL /* _ZN11DataService4readE9DM_DATAIDPv */
#define VU2_PARAMLIST_DTOR_GOT  0x008cc77cUL /* _ZN9ParamListD1Ev */
#define VU2_OP_DELETE_GOT       0x008cba00UL /* _ZdlPv */
#define VU2_ICON_SS_VT_SLOT     0x008aee30UL /* ACT_IconShutterSpeed vtable -> 0x004a7889 */
#define VU2_ICON_SS_VT_REAL     0x004a7889UL /* Thumb */
#define VU2_ICON_SS_UPDATE_REAL 0x004a7445UL /* Thumb: ACT_IconShutterSpeed::update */
#define VU2_GET_EXP_MODE_VAL    0x003a0af1UL /* Thumb: CmnViewModelWrpCameraExposureMode::getExposureModeActVal */
#define VU2_PARAMLIST_FIND      0x0015ca35UL /* Thumb: ParamList::find(this, id) */
#define VU2_PARAMINT_GET        0x0015ca2dUL /* Thumb: ParamInt::get(base) */
#define VU2_CAPTURE_STATUS      0x003ce6e1UL /* Thumb: captureStatus() */
#define VU2_STOP_CAPTURE        0x003ce579UL /* Thumb: CmnViewModelWrpStlRecCapture::stopCapture(int) */
#define VU2_GET_SELFTIMER_ST    0x0028a733UL /* Thumb: CmnViewModelWrpStlRecSelfTimer::getSelfTimerStatus */
#define VU2_GET_DRIVE_MODE      0x003c15d1UL /* Thumb: CmnViewModelWrpStlRecDriveMode::getDriveModeActVal */

/* Verified A7R3 v3.10 libObj.so offsets */
#define LIBOBJ_CREATE_REQ_EV_GOT  0x0121bb80UL /* AbstractUtilityManager::createRequestModelExecuteEvent */
#define LIBOBJ_CREATE_REQ_EV_REAL 0x0082f065UL /* Thumb */
#define LIBOBJ_PARAMLIST_DTOR     0x0082d415UL /* Thumb: ParamList::~ParamList */

#define DM_DATAID_SHUTTER_SPEED 1
#define CAM_EV_STEP_SHUTTER     0x1200b02cUL /* verified live from SDK_LEXP_EV_CMD */
#define PARAM_ID_SHUTTER_STEP   0x1a8
#define PARAM_ID_CAP_KEY_TYPE   0x265
#define EXP_MODE_M              4 /* 0x04 verified live from getExposureModeActVal() & ACT_ShutterSpeed 0x52f6ba */
#define SHUTTER_BULB_NUM        0xFFFFu
#define QID_RTOS_REL_MSG_RX     0x00040193u
#define TRANSITION_GRACE_MS     450u
#define MAX_SS_WIDGETS          4u

typedef int   (*ds_read_fn)(int data_id, void *out_buf);
typedef void *(*create_req_ev_fn)(void *self, int model_id_int, unsigned long event_cmd_id, void *params);
typedef void  (*paramlist_dtor_fn)(void *params);
typedef void  (*op_delete_fn)(void *ptr);
typedef void  (*ss_vfn_fn)(void *self);
typedef int   (*get_exp_mode_fn)(void);
typedef void *(*paramlist_find_fn)(void *params, int id);
typedef int   (*paramint_get_fn)(void *param);
typedef int   (*cap_status_fn)(void);
typedef void  (*stop_cap_fn)(int);

struct ss_widget_slot {
    void *obj;
    unsigned long vptr;
};

static const uint16_t g_preset_practical[] = { 45u, 60u, 90u, 120u, 180u, 240u, 300u };
static const uint16_t g_preset_third_ev[]  = { 40u, 50u, 60u, 80u, 100u, 120u };
static const uint16_t g_preset_full_ev[]   = { 60u, 120u, 240u, 480u };

static const struct {
    const uint16_t *stops;
    int count;
} g_presets[A7R3_LEXP_PRESET_COUNT] = {
    { NULL,               0 },
    { g_preset_practical, (int)(sizeof(g_preset_practical) / sizeof(g_preset_practical[0])) },
    { g_preset_third_ev,  (int)(sizeof(g_preset_third_ev) / sizeof(g_preset_third_ev[0])) },
    { g_preset_full_ev,   (int)(sizeof(g_preset_full_ev) / sizeof(g_preset_full_ev[0])) },
};

static int g_installed;
static unsigned long g_vu2_base;

/* GOT & vtable hook state */
static volatile unsigned long *g_ds_read_got;
static unsigned long g_orig_ds_read_got;
static ds_read_fn g_real_ds_read;

static volatile unsigned long *g_create_ev_got;
static unsigned long g_orig_create_ev_got;
static create_req_ev_fn g_real_create_ev;

static volatile unsigned long *g_ss_vt_slot;
static unsigned long g_orig_ss_vt;
static ss_vfn_fn g_real_ss_vfn;
static ss_vfn_fn g_ss_update_fn;

static paramlist_dtor_fn g_paramlist_dtor;
static op_delete_fn      g_op_delete;
static get_exp_mode_fn   g_get_exp_mode;
static paramlist_find_fn g_paramlist_find;
static paramint_get_fn   g_paramint_get;
static cap_status_fn     g_cap_status;
static stop_cap_fn       g_stop_cap;
static cap_status_fn     g_get_selftimer_st;
static cap_status_fn     g_get_drive_mode;

static struct ss_widget_slot g_widgets[MAX_SS_WIDGETS];

/* Runtime state */
static int g_kmod_ready;
static int g_kmod_mode;
static volatile int g_preset = A7R3_LEXP_OFF;
static volatile int g_vss_idx = -1;
static volatile unsigned g_enter_bulb_ms;
static volatile uint16_t g_last_real_num;
static volatile uint16_t g_last_real_den;
static volatile int g_last_real_valid;

/* Timed BULB capture state */
enum {
    LEXP_ST_IDLE = 0,
    LEXP_ST_WAIT_OPEN = 1,
    LEXP_ST_EXPOSING = 2
};

static volatile int g_exp_state;
static volatile int g_start_req;
static volatile int g_cancel_req;
static volatile int g_swallowed_s1_rel;
/* External (focus-bracket) request: block the RTOS S2_ON handler with the
 * kernel long-exp patch so a physical shutter full-press takes no photo. */
static volatile int g_ext_s2_on_block;
static volatile int g_self_stopping;
static volatile unsigned g_trig_ms;
static volatile unsigned g_exp_start_ms;
static volatile unsigned g_exp_target_ms;
static volatile unsigned g_shot_seq0;
static volatile int g_st_idle_val;
static volatile int g_saw_st_active;
static volatile unsigned g_st_end_ms;

static const uint16_t *cur_stops(int *out_cnt)
{
    int p = g_preset;
    if (p <= A7R3_LEXP_OFF || p >= A7R3_LEXP_PRESET_COUNT) {
        if (out_cnt)
            *out_cnt = 0;
        return NULL;
    }
    if (out_cnt)
        *out_cnt = g_presets[p].count;
    return g_presets[p].stops;
}

static void record_widget_slot(struct ss_widget_slot *slots, void *obj)
{
    unsigned long vptr;
    unsigned i;

    if (!obj || !a7r3_pm_readable(obj, 0x200u))
        return;
    vptr = *(const unsigned long *)obj;
    if (!vptr)
        return;
    for (i = 0u; i < MAX_SS_WIDGETS; i++) {
        if (slots[i].obj == obj) {
            slots[i].vptr = vptr;
            return;
        }
    }
    for (i = 0u; i < MAX_SS_WIDGETS; i++) {
        if (slots[i].obj == NULL) {
            slots[i].obj = obj;
            slots[i].vptr = vptr;
            return;
        }
    }
    slots[0].obj = obj;
    slots[0].vptr = vptr;
}

static void refresh_widget_slots(struct ss_widget_slot *slots, ss_vfn_fn update_fn)
{
    unsigned i;
    if (!update_fn)
        return;
    for (i = 0u; i < MAX_SS_WIDGETS; i++) {
        void *obj = slots[i].obj;
        unsigned long vptr = slots[i].vptr;
        if (!obj || !vptr)
            continue;
        if (!a7r3_pm_readable(obj, 0x200u) ||
            *(const unsigned long *)obj != vptr) {
            slots[i].obj = NULL;
            slots[i].vptr = 0UL;
            continue;
        }
        update_fn(obj);
    }
}

static void refresh_ss_widgets(void)
{
    refresh_widget_slots(g_widgets, g_ss_update_fn);
}

static void free_swallowed_params(void *params)
{
    if (!params)
        return;
    if (g_paramlist_dtor)
        g_paramlist_dtor(params);
    if (g_op_delete)
        g_op_delete(params);
}

static int read_step_param(void *params, int *out_step)
{
    void *pbase;
    if (!params || !g_paramlist_find || !g_paramint_get)
        return 0;
    pbase = g_paramlist_find(params, PARAM_ID_SHUTTER_STEP);
    if (!pbase)
        return 0;
    if (out_step)
        *out_step = g_paramint_get(pbase);
    return 1;
}

static void lexp_ss_vtable_hook(void *self)
{
    record_widget_slot(g_widgets, self);
    if (g_real_ss_vfn)
        g_real_ss_vfn(self);
}

static int lexp_ds_read_hook(int data_id, void *out_buf)
{
    int rc = g_real_ds_read ? g_real_ds_read(data_id, out_buf) : 0;

    if (data_id == DM_DATAID_SHUTTER_SPEED && out_buf) {
        uint16_t *u = (uint16_t *)out_buf;
        uint16_t real_num = u[0];
        uint16_t real_den = u[1];
        uint16_t valid = u[6];

        g_last_real_num = real_num;
        g_last_real_den = real_den;
        g_last_real_valid = (valid == 1u) ? 1 : 0;

        if (valid == 1u && g_preset != A7R3_LEXP_OFF && g_vss_idx >= 0) {
            int cnt = 0;
            const uint16_t *stops = cur_stops(&cnt);
            int idx = g_vss_idx;
            if (!stops || idx >= cnt) {
                g_vss_idx = -1;
            } else if (real_num == SHUTTER_BULB_NUM) {
                u[0] = stops[idx];
                u[1] = 1u;
            } else {
                unsigned now = a7r3_now_ms();
                if ((unsigned)(now - g_enter_bulb_ms) >= TRANSITION_GRACE_MS &&
                    (g_exp_state == LEXP_ST_IDLE && !g_start_req)) {
                    /* Camera left BULB externally (e.g. mode dial / MR recall). */
                    g_vss_idx = -1;
                } else {
                    u[0] = stops[idx];
                    u[1] = 1u;
                }
            }
        }
    }
    return rc;
}

static void *lexp_create_req_ev_hook(void *self, int model_id_int, unsigned long event_cmd_id, void *params)
{
    int step = 0;
    int exp_mode = -1;
    int cnt = 0;
    const uint16_t *stops;

    if (g_installed && (g_exp_state != LEXP_ST_IDLE || g_start_req)) {
        unsigned long sub = event_cmd_id & 0xffffUL;
        if (sub == 0x0007UL || sub == 0x0008UL) {
            a7r3_log_hex("SDK_LEXP_CAP_EV=", event_cmd_id);
            if (sub == 0x0008UL && !g_self_stopping && params && g_paramlist_find) {
                void *p265 = g_paramlist_find(params, PARAM_ID_CAP_KEY_TYPE);
                if (p265 && a7r3_pm_writable(p265, 0x14u)) {
                    /* Invalid key type makes pvt_ActionExeCaptureStop skip stopping capture. */
                    *(int *)((char *)p265 + 0x10) = 99;
                    a7r3_log_str("SDK_LEXP_BLOCK_STOP\n");
                }
            }
        }
    }

    if (!g_installed || !params || event_cmd_id != CAM_EV_STEP_SHUTTER)
        return g_real_create_ev ? g_real_create_ev(self, model_id_int, event_cmd_id, params) : NULL;

    if (!read_step_param(params, &step) || step == 0)
        return g_real_create_ev ? g_real_create_ev(self, model_id_int, event_cmd_id, params) : NULL;

    if (g_get_exp_mode)
        exp_mode = g_get_exp_mode();

    stops = cur_stops(&cnt);
    if (!stops || cnt <= 0 || exp_mode != EXP_MODE_M ||
        (g_exp_state != LEXP_ST_IDLE || g_start_req))
        return g_real_create_ev ? g_real_create_ev(self, model_id_int, event_cmd_id, params) : NULL;

    /* Sony M-mode dial step convention: negative = slower (30" -> BULB), positive = faster. */
    if (g_vss_idx < 0) {
        if (g_last_real_valid && g_last_real_num == 30u && g_last_real_den == 1u && step < 0) {
            int mag = -step;
            int idx = mag - 1;
            if (idx >= cnt) {
                /* Fast spin stepped straight through virtual stops into BULB. */
                g_vss_idx = -1;
            } else {
                g_vss_idx = idx;
                g_enter_bulb_ms = a7r3_now_ms();
            }
            a7r3_dsb();
            return g_real_create_ev ? g_real_create_ev(self, model_id_int, event_cmd_id, params) : NULL;
        }
        if (g_last_real_valid && g_last_real_num == SHUTTER_BULB_NUM && step > 0) {
            int mag = step;
            int idx = cnt - mag;
            if (idx >= 0) {
                g_vss_idx = idx;
                a7r3_dsb();
                refresh_ss_widgets();
                free_swallowed_params(params);
                return g_real_create_ev ? g_real_create_ev(self, model_id_int, event_cmd_id, NULL) : NULL;
            }
            /* Spun faster past virtual range directly to <= 30". */
            g_vss_idx = -1;
            a7r3_dsb();
            return g_real_create_ev ? g_real_create_ev(self, model_id_int, event_cmd_id, params) : NULL;
        }
        return g_real_create_ev ? g_real_create_ev(self, model_id_int, event_cmd_id, params) : NULL;
    }

    /* Currently on virtual stop g_vss_idx in [0 .. cnt - 1] */
    {
        int new_idx = g_vss_idx - step; /* step < 0 advances toward BULB; step > 0 goes toward 30" */
        if (new_idx >= cnt) {
            /* Crossed slower boundary into real BULB */
            g_vss_idx = -1;
            a7r3_dsb();
            refresh_ss_widgets();
            free_swallowed_params(params);
            return g_real_create_ev ? g_real_create_ev(self, model_id_int, event_cmd_id, NULL) : NULL;
        }
        if (new_idx >= 0) {
            /* Stay inside virtual stops [0 .. cnt - 1] */
            g_vss_idx = new_idx;
            a7r3_dsb();
            refresh_ss_widgets();
            free_swallowed_params(params);
            return g_real_create_ev ? g_real_create_ev(self, model_id_int, event_cmd_id, NULL) : NULL;
        }
        /* Crossed faster boundary back to real <= 30" */
        g_vss_idx = -1;
        a7r3_dsb();
        return g_real_create_ev ? g_real_create_ev(self, model_id_int, event_cmd_id, params) : NULL;
    }
}

static long lexp_kmod_cmd(unsigned cmd)
{
    return a7r3_sys3(A7R3_SYS_WRITE, (long)A7R3_LUT_FD_LONGEXP, 0L, (long)cmd);
}

static void release_timed_bulb_now(const char *tag)
{
    int sw_s1 = g_swallowed_s1_rel;

    g_self_stopping = 1;
    g_exp_state = LEXP_ST_IDLE;
    g_start_req = 0;
    g_cancel_req = 0;
    g_swallowed_s1_rel = 0;
    a7r3_dsb();

    if (g_kmod_ready && g_kmod_mode != (int)A7R3_LEXP_KCMD_OFF) {
        (void)lexp_kmod_cmd(A7R3_LEXP_KCMD_OFF);
        g_kmod_mode = (int)A7R3_LEXP_KCMD_OFF;
    }

    {
        uint8_t s2_off[12] = { 5u, 0u, 0x0fu, 0xd0u, 0u, 0u, 0u, 0u, 1u, 0u, 0u, 0u };
        int uipc_rc = a7r3_input_send_osal_raw(QID_RTOS_REL_MSG_RX, s2_off, (unsigned)sizeof(s2_off));
        a7r3_log_hex("SDK_LEXP_UIPC_RC=", (unsigned long)(unsigned)uipc_rc);
    }

    (void)a7r3_input_send_key_state(A7R3_KEY_S2, 0u);
    if (sw_s1) {
        a7r3_nanosleep_ms(15u);
        (void)a7r3_input_send_key_state(A7R3_KEY_S1, 0u);
    }

    a7r3_nanosleep_ms(80u);
    if (g_cap_status && g_cap_status() != 0 && g_stop_cap) {
        a7r3_log_str("SDK_LEXP_STOP_RETRY\n");
        g_stop_cap(1);
        a7r3_nanosleep_ms(30u);
        g_stop_cap(0);
        a7r3_nanosleep_ms(30u);
        g_stop_cap(4);
    }

    g_self_stopping = 0;
    a7r3_dsb();
    a7r3_log_str(tag);
}

static int lexp_key_intercept_cb(unsigned code, unsigned status)
{
    int sec;

    if (!g_installed || a7r3_focus_bracket_is_running())
        return 0;

    if (g_exp_state != LEXP_ST_IDLE || g_start_req) {
        if (code == A7R3_KEY_S2) {
            if (status != 0u) {
                /* Second shutter press cancels active countdown or timed BULB early. */
                g_cancel_req = 1;
                a7r3_dsb();
            }
            return 1;
        }
        if (code == A7R3_KEY_S1 && status == 0u) {
            g_swallowed_s1_rel = 1;
            a7r3_dsb();
            return 1;
        }
        return 0;
    }

    sec = a7r3_long_exp_get_active_sec();
    if (sec <= 0 || !g_last_real_valid || g_last_real_num != SHUTTER_BULB_NUM ||
        !g_kmod_ready || g_kmod_mode != (int)A7R3_LEXP_KCMD_BLOCK_OFF)
        return 0;

    if (code == A7R3_KEY_S2 && status != 0u) {
        g_exp_target_ms = (unsigned)sec * 1000u;
        g_swallowed_s1_rel = 0;
        g_cancel_req = 0;
        g_start_req = 1;
        a7r3_dsb();
        a7r3_log_hex("SDK_LEXP_EXP_REQ=", (unsigned long)(unsigned)sec);
        return 0; /* pass physical S2 press natively with RTOS S2_OFF blocked */
    }
    return 0;
}

int a7r3_long_exp_install(void)
{
    unsigned long vu2_base;
    unsigned long libobj_base;
    volatile unsigned long *ds_slot;
    volatile unsigned long *create_ev_slot;
    volatile unsigned long *dtor_slot;
    volatile unsigned long *del_slot;
    volatile unsigned long *ss_vt_slot;
    uint8_t dummy[32];
    unsigned i;

    if (g_installed)
        return 0;

    vu2_base = a7r3_mod_base("/viewUnified2.so");
    if (!vu2_base) {
        a7r3_log_str("SDK_LEXP_NO_VU2\n");
        return -1;
    }
    libobj_base = a7r3_mod_base("/libObj.so");
    if (!libobj_base) {
        a7r3_log_str("SDK_LEXP_NO_LIBOBJ\n");
        return -1;
    }
    g_vu2_base = vu2_base;

    ds_slot        = (volatile unsigned long *)(vu2_base + VU2_DATASVC_READ_GOT);
    create_ev_slot = (volatile unsigned long *)(libobj_base + LIBOBJ_CREATE_REQ_EV_GOT);
    dtor_slot      = (volatile unsigned long *)(vu2_base + VU2_PARAMLIST_DTOR_GOT);
    del_slot       = (volatile unsigned long *)(vu2_base + VU2_OP_DELETE_GOT);
    ss_vt_slot     = (volatile unsigned long *)(vu2_base + VU2_ICON_SS_VT_SLOT);

    if (!a7r3_pm_writable((const void *)ds_slot, 4u) ||
        !a7r3_pm_writable((const void *)create_ev_slot, 4u) ||
        !a7r3_pm_writable((const void *)ss_vt_slot, 4u)) {
        a7r3_log_str("SDK_LEXP_BAD_ADDR\n");
        return -2;
    }

    /* Trigger lazy GOT resolution before saving original slot values if safe. */
    if (*ds_slot) {
        ds_read_fn probe_ds = (ds_read_fn)(uintptr_t)(*ds_slot);
        for (i = 0u; i < sizeof(dummy); i++)
            dummy[i] = 0u;
        (void)probe_ds(DM_DATAID_SHUTTER_SPEED, dummy);
        if (dummy[12] == 1u) {
            g_last_real_num = (uint16_t)(dummy[0] | ((uint16_t)dummy[1] << 8));
            g_last_real_den = (uint16_t)(dummy[2] | ((uint16_t)dummy[3] << 8));
            g_last_real_valid = 1;
        }
    }
    if (a7r3_pm_readable((const void *)del_slot, 4u) && *del_slot) {
        op_delete_fn probe_del = (op_delete_fn)(uintptr_t)(*del_slot);
        probe_del(NULL);
    }

    g_orig_ds_read_got = *ds_slot;
    g_real_ds_read = (ds_read_fn)(uintptr_t)g_orig_ds_read_got;

    g_orig_create_ev_got = *create_ev_slot;
    g_real_create_ev = (create_req_ev_fn)(uintptr_t)(libobj_base + LIBOBJ_CREATE_REQ_EV_REAL);

    g_paramlist_dtor = (paramlist_dtor_fn)(uintptr_t)(libobj_base + LIBOBJ_PARAMLIST_DTOR);
    if (!g_paramlist_dtor && a7r3_pm_readable((const void *)dtor_slot, 4u))
        g_paramlist_dtor = (paramlist_dtor_fn)(uintptr_t)(*dtor_slot);
    g_op_delete = a7r3_pm_readable((const void *)del_slot, 4u)
        ? (op_delete_fn)(uintptr_t)(*del_slot) : NULL;

    g_get_exp_mode     = (get_exp_mode_fn)(uintptr_t)(vu2_base + VU2_GET_EXP_MODE_VAL);
    g_paramlist_find   = (paramlist_find_fn)(uintptr_t)(vu2_base + VU2_PARAMLIST_FIND);
    g_paramint_get     = (paramint_get_fn)(uintptr_t)(vu2_base + VU2_PARAMINT_GET);
    g_ss_update_fn     = (ss_vfn_fn)(uintptr_t)(vu2_base + VU2_ICON_SS_UPDATE_REAL);
    g_cap_status       = (cap_status_fn)(uintptr_t)(vu2_base + VU2_CAPTURE_STATUS);
    g_stop_cap         = (stop_cap_fn)(uintptr_t)(vu2_base + VU2_STOP_CAPTURE);
    g_get_selftimer_st = (cap_status_fn)(uintptr_t)(vu2_base + VU2_GET_SELFTIMER_ST);
    g_get_drive_mode   = (cap_status_fn)(uintptr_t)(vu2_base + VU2_GET_DRIVE_MODE);

    {
        long krc = lexp_kmod_cmd(A7R3_LEXP_KCMD_QUERY);
        if (krc >= 0L) {
            g_kmod_ready = 1;
            g_kmod_mode = (int)krc;
            if (g_kmod_mode != (int)A7R3_LEXP_KCMD_OFF) {
                (void)lexp_kmod_cmd(A7R3_LEXP_KCMD_OFF);
                g_kmod_mode = (int)A7R3_LEXP_KCMD_OFF;
            }
            a7r3_log_hex("SDK_LEXP_KMOD=", 0x10000UL | (unsigned long)(unsigned)g_kmod_mode);
        } else {
            g_kmod_ready = 0;
            g_kmod_mode = (int)A7R3_LEXP_KCMD_OFF;
            a7r3_log_hex("SDK_LEXP_KMOD=", 0UL);
        }
    }

    g_orig_ss_vt = *ss_vt_slot;
    g_real_ss_vfn = (ss_vfn_fn)(uintptr_t)g_orig_ss_vt;

    a7r3_log_hex("SDK_LEXP_DS_GOT=", g_orig_ds_read_got);
    a7r3_log_hex("SDK_LEXP_EV_GOT=", g_orig_create_ev_got);
    a7r3_log_hex("SDK_LEXP_SS_VT=", g_orig_ss_vt);

    a7r3_dsb();
    *ds_slot        = (unsigned long)(uintptr_t)&lexp_ds_read_hook;
    *create_ev_slot = (unsigned long)(uintptr_t)&lexp_create_req_ev_hook;
    *ss_vt_slot     = (unsigned long)(uintptr_t)&lexp_ss_vtable_hook;
    a7r3_dsb();

    g_ds_read_got   = ds_slot;
    g_create_ev_got = create_ev_slot;
    g_ss_vt_slot    = ss_vt_slot;
    g_installed     = 1;

    a7r3_input_set_long_exp_cb(lexp_key_intercept_cb);
    a7r3_log_hex("SDK_LEXP_READY=", 1UL);
    return 0;
}

void a7r3_long_exp_remove(void)
{
    a7r3_input_set_long_exp_cb(NULL);
    if (g_exp_state != LEXP_ST_IDLE || g_start_req)
        release_timed_bulb_now("SDK_LEXP_EXP_ABORT_QUIT\n");

    if (g_kmod_ready) {
        (void)lexp_kmod_cmd(A7R3_LEXP_KCMD_OFF);
        g_kmod_mode = (int)A7R3_LEXP_KCMD_OFF;
    }

    g_vss_idx = -1;
    a7r3_dsb();

    if (g_ss_vt_slot) {
        *g_ss_vt_slot = g_orig_ss_vt;
        g_ss_vt_slot = NULL;
    }
    if (g_create_ev_got) {
        *g_create_ev_got = g_orig_create_ev_got;
        g_create_ev_got = NULL;
    }
    if (g_ds_read_got) {
        *g_ds_read_got = g_orig_ds_read_got;
        g_ds_read_got = NULL;
    }
    a7r3_dsb();
    a7r3_nanosleep_ms(20u);

    if (g_installed) {
        g_installed = 0;
        a7r3_log_hex("SDK_LEXP_RESTORED=", 1UL);
    }
}

void a7r3_long_exp_tick(void)
{
    unsigned now;

    if (!g_installed)
        return;

    if (g_kmod_ready && g_exp_state == LEXP_ST_IDLE && !g_start_req && !g_self_stopping) {
        int want;
        if (g_ext_s2_on_block)
            want = (int)A7R3_LEXP_KCMD_BLOCK_ON;
        else
            want = (g_vss_idx >= 0 && g_last_real_valid && g_last_real_num == SHUTTER_BULB_NUM &&
                    (!g_cap_status || g_cap_status() == 0))
                ? (int)A7R3_LEXP_KCMD_BLOCK_OFF
                : (int)A7R3_LEXP_KCMD_OFF;
        if (want != g_kmod_mode) {
            if (lexp_kmod_cmd((unsigned)want) >= 0L) {
                g_kmod_mode = want;
                a7r3_log_hex("SDK_LEXP_KMODE=", (unsigned long)(unsigned)want);
            }
        }
    }

    if (g_start_req && g_exp_state == LEXP_ST_IDLE) {
        int st_pre = g_get_selftimer_st ? g_get_selftimer_st() : 2;
        int cap_pre = g_cap_status ? g_cap_status() : 0;
        int drv_pre = g_get_drive_mode ? g_get_drive_mode() : 0;

        g_start_req = 0;
        a7r3_log_hex("SDK_LEXP_TRIG_PRE=",
                     (((unsigned long)(drv_pre & 0xff)) << 24) |
                     (((unsigned long)(st_pre & 0xff)) << 16) |
                     ((unsigned long)(cap_pre & 0xffff)));

        g_st_idle_val = st_pre;
        g_saw_st_active = 0;
        g_st_end_ms = 0u;
        g_shot_seq0 = a7r3_shutter_sfx_get_shot_seq();
        g_trig_ms = a7r3_now_ms();
        g_exp_state = LEXP_ST_WAIT_OPEN;
        a7r3_dsb();
        return;
    }

    if (g_exp_state == LEXP_ST_IDLE)
        return;

    if (g_cancel_req) {
        release_timed_bulb_now("SDK_LEXP_EXP_CANCEL\n");
        return;
    }

    now = a7r3_now_ms();

    if (g_exp_state == LEXP_ST_WAIT_OPEN) {
        int st_now = g_get_selftimer_st ? g_get_selftimer_st() : g_st_idle_val;
        int cap_now = g_cap_status ? g_cap_status() : 0;
        unsigned seq_now = a7r3_shutter_sfx_get_shot_seq();
        unsigned waited = (unsigned)(now - g_trig_ms);

        if (st_now != g_st_idle_val) {
            if (!g_saw_st_active) {
                g_saw_st_active = 1;
                a7r3_log_hex("SDK_LEXP_ST_COUNT=", (unsigned long)(unsigned)st_now);
            }
            g_st_end_ms = 0u;
            if (waited >= 15000u)
                release_timed_bulb_now("SDK_LEXP_ST_TMO\n");
            return;
        }

        if (g_saw_st_active && g_st_end_ms == 0u) {
            g_st_end_ms = now;
            a7r3_log_hex("SDK_LEXP_ST_END=", waited);
        }

        if ((seq_now != g_shot_seq0) ||
            (cap_now != 0 && (g_saw_st_active || waited >= 120u)) ||
            (g_saw_st_active && (unsigned)(now - g_st_end_ms) >= 350u)) {
            g_exp_start_ms = now;
            g_exp_state = LEXP_ST_EXPOSING;
            a7r3_dsb();
            a7r3_log_hex("SDK_LEXP_OPENED=",
                         ((waited & 0xffffu) << 16) |
                         ((unsigned long)(cap_now & 0xff) << 8));
            return;
        }

        if (waited >= (g_saw_st_active ? 15000u : 2500u))
            release_timed_bulb_now("SDK_LEXP_TRIG_TMO\n");
        return;
    }

    if (g_exp_state == LEXP_ST_EXPOSING) {
        if ((unsigned)(now - g_exp_start_ms) >= g_exp_target_ms) {
            release_timed_bulb_now("SDK_LEXP_EXP_DONE\n");
            return;
        }
        if ((unsigned)(now - g_exp_start_ms) >= 1500u &&
            g_cap_status && g_cap_status() == 0) {
            release_timed_bulb_now("SDK_LEXP_EXP_EXT_STOP\n");
        }
    }
}

int a7r3_long_exp_is_ready(void)
{
    return g_installed ? 1 : 0;
}

void a7r3_long_exp_set_s2_on_block(int on)
{
    int want;

    on = on ? 1 : 0;
    if (g_ext_s2_on_block == on)
        return;
    g_ext_s2_on_block = on;
    a7r3_dsb();
    a7r3_log_hex("SDK_LEXP_EXTBLOCK=", (unsigned long)on);
    if (!g_installed || !g_kmod_ready) {
        a7r3_log_hex("SDK_LEXP_EXTBLOCK_NA=", 1UL);
        return;
    }
    if (g_exp_state != LEXP_ST_IDLE || g_start_req || g_self_stopping)
        return;
    if (on)
        want = (int)A7R3_LEXP_KCMD_BLOCK_ON;
    else
        want = (g_vss_idx >= 0 && g_last_real_valid && g_last_real_num == SHUTTER_BULB_NUM &&
                (!g_cap_status || g_cap_status() == 0))
            ? (int)A7R3_LEXP_KCMD_BLOCK_OFF
            : (int)A7R3_LEXP_KCMD_OFF;
    if (want != g_kmod_mode && lexp_kmod_cmd((unsigned)want) >= 0L) {
        g_kmod_mode = want;
        a7r3_log_hex("SDK_LEXP_KMODE=", (unsigned long)(unsigned)want);
    }
}

int a7r3_long_exp_get_preset(void)
{
    return g_preset;
}

void a7r3_long_exp_set_preset(int preset)
{
    if (preset < A7R3_LEXP_OFF || preset >= A7R3_LEXP_PRESET_COUNT)
        preset = A7R3_LEXP_OFF;
    if (g_exp_state != LEXP_ST_IDLE || g_start_req)
        release_timed_bulb_now("SDK_LEXP_EXP_ABORT_CFG\n");
    g_preset = preset;
    g_vss_idx = -1;
    a7r3_dsb();
    if (g_installed && g_last_real_valid && g_last_real_num == SHUTTER_BULB_NUM)
        refresh_ss_widgets();
    a7r3_log_hex("SDK_LEXP_PRESET=", (unsigned long)(unsigned)preset);
}

void a7r3_long_exp_reset(void)
{
    a7r3_long_exp_set_preset(A7R3_LEXP_OFF);
    a7r3_long_exp_set_s2_on_block(0);
}

int a7r3_long_exp_get_active_sec(void)
{
    int cnt = 0;
    const uint16_t *stops = cur_stops(&cnt);
    int idx = g_vss_idx;
    if (!stops || idx < 0 || idx >= cnt)
        return 0;
    return (int)stops[idx];
}

int a7r3_long_exp_is_exposing(void)
{
    return (g_exp_state != LEXP_ST_IDLE || g_start_req) ? 1 : 0;
}
