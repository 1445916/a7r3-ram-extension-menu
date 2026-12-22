#include "a7r3_dual_hud.h"
#include "a7r3_disp_state.h"
#include "a7r3_pb_wave.h"
#include "a7r3_pb_focus.h"
#include "a7r3_sys.h"
#include "a7r3_shutter_sfx.h"

/* Legacy v1 payload (0x29 Level + Hist only) */
#define DUAL_HUD_BIN_PATH       "/tmp_bt/dual_hud_payload.bin"
#define DUAL_HUD_BIN_MAGIC      0x44554844u /* "DHUD" little-endian */
#define DUAL_HUD_PAYLOAD_LEN    2380u
#define DUAL_HUD_BIN_TOTAL_LEN  (12u + DUAL_HUD_PAYLOAD_LEN)
#define DUAL_HUD_SD_REL_PATH    "A7R3EXT\\DUALHUD.BIN"

/* Full native v2 payload:
 *   - 0x29 (mode 4): WITH_INFO (0x26) + cloned Hist (0xd1153927) + cloned Level (0xd1163927)
 *   - 0x2a (mode 5): HIST (0x2a)      + cloned Level (0xd1163927)
 *   - 0x26 (mode 1), 0x27 (mode 2), 0x28 (mode 0), mode 6: untouched. */
#define DUAL_HUD_V2_BIN_PATH    "/tmp_bt/dual_hud_v2_payload.bin"
#define DUAL_HUD_V2_MAGIC       0x32444844u /* "DHU2" little-endian */
#define DUAL_HUD_REC29_LEN      2491u
#define DUAL_HUD_REC2A_LEN      2514u
#define DUAL_HUD_V2_BODY_LEN    (DUAL_HUD_REC29_LEN + DUAL_HUD_REC2A_LEN)
#define DUAL_HUD_V2_TOTAL_LEN   (16u + DUAL_HUD_V2_BODY_LEN)
#define DUAL_HUD_V2_SD_PATH     "A7R3EXT\\DUALHUD2.BIN"

/* Verified A7R3 v3.10 libObj.so & viewUnified2.so GOT / vtable offsets */
#define LIBOBJ_GET_RESID_GOT    0x0121a5c0UL
#define LIBOBJ_REC_DTOR_GOT     0x0121a51cUL
#define LIBOBJ_GET_RESID_REAL   0x00798d31UL /* Thumb */
#define LIBOBJ_REC_DTOR_REAL    0x00798d23UL /* Thumb */
#define LIBOBJ_PARSER_CALL_RET  0x0059fecaUL /* ResourceLayoutParser: blx getResID */

#define VU2_GET_LAYOUT_MODE_GOT 0x008cd0fcUL
#define VU2_GET_LAYOUT_REAL     0x0029c411UL /* Thumb: ViewBaseProduct::UserGetLayoutMode(self, dev) */
#define VU2_LKM_GET_LAYOUT_GOT  0x008ccfd0UL
#define VU2_LKM_GET_LAYOUT_REAL 0x003e48e9UL /* Thumb: static LkmLayoutModeMngrIF::GetLayoutMode(dev) */
#define VU2_SET_DISP_STATE_GOT  0x008cc5fcUL /* LayoutableWidgetBase::setDispState(self, bool) */

#define VU2_WI_ROUTE_SLOT       0x00860434UL
#define VU2_WI_ROUTE_REAL       0x0017a5e1UL /* WITH_INFO (0x26) route */
#define VU2_LEVEL_ROUTE_SLOT    0x008602d4UL
#define VU2_LEVEL_ROUTE_REAL    0x0017a0b1UL /* LEVEL (0x29) route (legacy v1) */
#define VU2_HIST_ROUTE_SLOT     0x00860174UL
#define VU2_HIST_ROUTE_REAL     0x001796e9UL /* HIST (0x2a) route */

#define VU2_SWITCH_PICK_RET     0x001b1f24UL /* switchLcdDisp layout picker */
#define VU2_SWITCH_RAW_RET      0x001b1f06UL /* raw mode query to leave untouched */
#define VU2_GATE1_CALL_RET      0x001ae78cUL /* Gate 1: Histogram */
#define VU2_GATE2_CALL_RET      0x001ae7d8UL /* Gate 2: WaterLeveling */

/* Battery bar/% hide sites that check model prop 0x171 == 4/5 directly */
#define VU2_BATT_HIDE_RET1      0x004bf7b6UL
#define VU2_BATT_HIDE_RET2      0x004bf7d8UL
#define VU2_BATT_HIDE_RET3      0x004bfa24UL

#define RES_ID_WITH_INFO        0x02008026u
#define RES_ID_LEVEL_OUTER      0x02008029u
#define RES_ID_HIST_OUTER       0x0200802au

#define WID_HISTOGRAM           0xc96d8ddcu
#define WID_WATER_LEVELING      0xeded9606u
#define WID_NEW_MASTER          0xd1153927u
#define WID_NEW_LVL_MASTER      0xd1163927u
#define WID_ROOT_MASTER         0x984516c0u
#define SAVED_REC_SLOTS         8u

typedef unsigned (*get_res_id_fn)(void *rec_ptr);
typedef void *(*rec_dtor_fn)(void *rec_ptr);
typedef int (*get_layout_mode_fn)(void *self, int dev);
typedef int (*lkm_get_layout_fn)(int dev);
typedef int (*route_fn)(void *self, unsigned widget_id, unsigned *out_master_id);
typedef void (*set_disp_state_fn)(void *self, int state);

struct saved_rec_slot {
    void *volatile addr;
    void *orig_w0;
};

/* Inline RecordPtr structs (tag = 0 -> bit 31 clear -> inline data at +4). */
static struct {
    uint32_t tag;
    uint8_t payload[DUAL_HUD_PAYLOAD_LEN];
} __attribute__((aligned(4))) g_dual_level_rec;

static struct {
    uint32_t tag;
    uint8_t payload[DUAL_HUD_REC29_LEN];
} __attribute__((aligned(4))) g_dual_rec29;

static struct {
    uint32_t tag;
    uint8_t payload[DUAL_HUD_REC2A_LEN];
} __attribute__((aligned(4))) g_dual_rec2a;

static uint8_t g_dual_bin_buf[DUAL_HUD_V2_TOTAL_LEN + 1u] __attribute__((aligned(4)));
static struct saved_rec_slot g_saved_recs[SAVED_REC_SLOTS];

static unsigned long g_obj_base;
static unsigned long g_vu2_base;

static volatile unsigned long *g_get_resid_got;
static volatile unsigned long *g_rec_dtor_got;
static volatile unsigned long *g_get_layout_got;
static volatile unsigned long *g_lkm_layout_got;
static volatile unsigned long *g_sds_got;
static volatile unsigned long *g_wi_route_slot;
static volatile unsigned long *g_route_slot;
static volatile unsigned long *g_hist_route_slot;

static unsigned long g_orig_get_resid_got;
static unsigned long g_orig_rec_dtor_got;
static unsigned long g_orig_get_layout_got;
static unsigned long g_orig_lkm_layout_got;
static unsigned long g_orig_sds_got;
static unsigned long g_orig_wi_route_slot;
static unsigned long g_orig_route_slot;
static unsigned long g_orig_hist_route_slot;

static get_res_id_fn g_real_get_res_id;
static rec_dtor_fn g_real_rec_dtor;
static get_layout_mode_fn g_real_get_layout_mode;
static lkm_get_layout_fn g_real_lkm_layout;
static set_disp_state_fn g_real_sds;
static route_fn g_real_wi_route;
static route_fn g_real_level_route;
static route_fn g_real_hist_route;

static volatile int g_dual_has_payload;
static volatile int g_dual_has_v2;
static volatile int g_dual_installed;
static volatile int g_dual_enabled;
static volatile int g_dual_ever_parsed;
static volatile int g_real_mode = -1;

static volatile unsigned g_parse_hits;
static volatile unsigned g_gate1_hits;
static volatile unsigned g_route_hits;

static unsigned g_last_parse_hits;
static unsigned g_last_gate1_hits;
static unsigned g_last_route_hits;

static uint32_t dual_fnv1a32(const uint8_t *buf, unsigned len)
{
    uint32_t h = 2166136261u;
    unsigned i;

    for (i = 0u; i < len; i++) {
        h ^= (uint32_t)buf[i];
        h *= 16777619u;
    }
    return h;
}

static int dual_read_exact(int fd, uint8_t *dst, unsigned len)
{
    unsigned done = 0u;

    while (done < len) {
        long r = a7r3_read(fd, dst + done, (size_t)(len - done));
        if (r <= 0)
            return -1;
        done += (unsigned)r;
    }
    return 0;
}

static uint32_t dual_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int dual_read_tmp_exact(const char *path, uint8_t *buf, unsigned exact_len)
{
    uint8_t extra = 0u;
    int fd = a7r3_open(path, A7R3_O_RDONLY, 0);
    if (fd < 0)
        return -1;
    if (dual_read_exact(fd, buf, exact_len) != 0 ||
        a7r3_read(fd, &extra, 1u) != 0) {
        a7r3_close(fd);
        return -1;
    }
    a7r3_close(fd);
    return 0;
}

static int dual_accept_v2(const uint8_t *img)
{
    unsigned i;

    if (dual_le32(img) != DUAL_HUD_V2_MAGIC ||
        dual_le32(img + 4u) != DUAL_HUD_REC29_LEN ||
        dual_le32(img + 8u) != DUAL_HUD_REC2A_LEN ||
        dual_fnv1a32(img + 16u, DUAL_HUD_V2_BODY_LEN) != dual_le32(img + 12u))
        return 0;

    for (i = 0u; i < DUAL_HUD_REC29_LEN; i++)
        g_dual_rec29.payload[i] = img[16u + i];
    for (i = 0u; i < DUAL_HUD_REC2A_LEN; i++)
        g_dual_rec2a.payload[i] = img[16u + DUAL_HUD_REC29_LEN + i];
    g_dual_rec29.tag = 0u;
    g_dual_rec2a.tag = 0u;
    a7r3_dsb();
    return 1;
}

static int dual_accept_v1(const uint8_t *img)
{
    unsigned i;

    if (dual_le32(img) != DUAL_HUD_BIN_MAGIC ||
        dual_le32(img + 4u) != DUAL_HUD_PAYLOAD_LEN ||
        dual_fnv1a32(img + 12u, DUAL_HUD_PAYLOAD_LEN) != dual_le32(img + 8u))
        return 0;

    for (i = 0u; i < DUAL_HUD_PAYLOAD_LEN; i++)
        g_dual_level_rec.payload[i] = img[12u + i];
    g_dual_level_rec.tag = 0u;
    a7r3_dsb();
    return 1;
}

static int dual_load_runtime_payloads(void)
{
    uint8_t *img = g_dual_bin_buf;
    int n;

    g_dual_has_v2 = 0;
    g_dual_level_rec.tag = 0u;
    g_dual_rec29.tag = 0u;
    g_dual_rec2a.tag = 0u;

    /* Prefer v2 payload (/tmp_bt then SD). */
    if (dual_read_tmp_exact(DUAL_HUD_V2_BIN_PATH, img, DUAL_HUD_V2_TOTAL_LEN) == 0 &&
        dual_accept_v2(img)) {
        g_dual_has_v2 = 1;
        a7r3_log_str("SDK_DUAL_PAYLOAD=V2_TMP\n");
        return 1;
    }
    n = a7r3_shutter_sfx_read_sd_file(DUAL_HUD_V2_SD_PATH, img, (unsigned)sizeof(g_dual_bin_buf));
    if (n == (int)DUAL_HUD_V2_TOTAL_LEN && dual_accept_v2(img)) {
        g_dual_has_v2 = 1;
        a7r3_log_str("SDK_DUAL_PAYLOAD=V2_SD\n");
        return 1;
    }

    /* Fall back cleanly to legacy v1 payload. */
    if (dual_read_tmp_exact(DUAL_HUD_BIN_PATH, img, DUAL_HUD_BIN_TOTAL_LEN) == 0 &&
        dual_accept_v1(img)) {
        a7r3_log_str("SDK_DUAL_PAYLOAD=TMP\n");
        return 1;
    }
    n = a7r3_shutter_sfx_read_sd_file(DUAL_HUD_SD_REL_PATH, img, (unsigned)sizeof(g_dual_bin_buf));
    if (n == (int)DUAL_HUD_BIN_TOTAL_LEN && dual_accept_v1(img)) {
        a7r3_log_str("SDK_DUAL_PAYLOAD=SD\n");
        return 1;
    }

    a7r3_log_str("SDK_DUAL_PAYLOAD=NONE\n");
    return 0;
}

static void dual_save_and_swap(void *rec_ptr, const void *new_w0)
{
    void *orig_w0 = *(void *const *)rec_ptr;
    unsigned i;

    if (orig_w0 == new_w0)
        return;
    for (i = 0u; i < SAVED_REC_SLOTS; i++) {
        if (g_saved_recs[i].addr == rec_ptr || g_saved_recs[i].addr == NULL) {
            g_saved_recs[i].orig_w0 = orig_w0;
            a7r3_dsb();
            g_saved_recs[i].addr = rec_ptr;
            a7r3_dsb();
            break;
        }
    }
    *(const void **)rec_ptr = new_w0;
    g_dual_ever_parsed = 1;
    g_parse_hits++;
    a7r3_dsb();
}

__attribute__((noinline))
static unsigned dual_get_res_id_hook(void *rec_ptr)
{
    unsigned long lr = (unsigned long)(uintptr_t)__builtin_return_address(0);
    unsigned res_id = g_real_get_res_id(rec_ptr);

    if ((lr & ~1UL) == (g_obj_base + LIBOBJ_PARSER_CALL_RET)) {
        a7r3_disp_state_on_res(res_id);
        if (g_dual_has_payload && g_dual_enabled && rec_ptr != NULL) {
            if (g_dual_has_v2) {
                if (res_id == RES_ID_WITH_INFO && g_real_mode == 4)
                    dual_save_and_swap(rec_ptr, (const void *)&g_dual_rec29);
                else if (res_id == RES_ID_HIST_OUTER)
                    dual_save_and_swap(rec_ptr, (const void *)&g_dual_rec2a);
            } else if (res_id == RES_ID_LEVEL_OUTER) {
                dual_save_and_swap(rec_ptr, (const void *)&g_dual_level_rec);
            }
        }
    }
    return res_id;
}

__attribute__((noinline))
static void *dual_rec_dtor_hook(void *rec_ptr)
{
    if (rec_ptr != NULL) {
        const void *cur = *(const void *const *)rec_ptr;
        if (cur == (const void *)&g_dual_rec29 ||
            cur == (const void *)&g_dual_rec2a ||
            cur == (const void *)&g_dual_level_rec) {
            unsigned i;
            for (i = 0u; i < SAVED_REC_SLOTS; i++) {
                if (g_saved_recs[i].addr == rec_ptr) {
                    *(void **)rec_ptr = g_saved_recs[i].orig_w0;
                    a7r3_dsb();
                    g_saved_recs[i].addr = NULL;
                    a7r3_dsb();
                    break;
                }
            }
        }
    }
    return g_real_rec_dtor(rec_ptr);
}

__attribute__((noinline))
static int dual_wi_route_hook(void *self, unsigned widget_id, unsigned *out_master_id)
{
    if (g_dual_has_v2 && (g_dual_enabled || g_dual_ever_parsed) &&
        out_master_id != NULL && g_real_mode == 4) {
        if (widget_id == WID_HISTOGRAM) {
            *out_master_id = WID_NEW_MASTER;
            g_route_hits++;
            return 0;
        }
        if (widget_id == WID_NEW_MASTER) {
            *out_master_id = WID_ROOT_MASTER;
            g_route_hits++;
            return 0;
        }
        if (widget_id == WID_WATER_LEVELING) {
            *out_master_id = WID_NEW_LVL_MASTER;
            g_route_hits++;
            return 0;
        }
        if (widget_id == WID_NEW_LVL_MASTER) {
            *out_master_id = WID_ROOT_MASTER;
            g_route_hits++;
            return 0;
        }
    }
    return g_real_wi_route(self, widget_id, out_master_id);
}

__attribute__((noinline))
static int dual_hist_route_hook(void *self, unsigned widget_id, unsigned *out_master_id)
{
    if (g_dual_has_v2 && (g_dual_enabled || g_dual_ever_parsed) && out_master_id != NULL) {
        if (widget_id == WID_WATER_LEVELING) {
            *out_master_id = WID_NEW_LVL_MASTER;
            g_route_hits++;
            return 0;
        }
        if (widget_id == WID_NEW_LVL_MASTER) {
            *out_master_id = WID_ROOT_MASTER;
            g_route_hits++;
            return 0;
        }
    }
    return g_real_hist_route(self, widget_id, out_master_id);
}

__attribute__((noinline))
static int dual_level_route_hook(void *self, unsigned widget_id, unsigned *out_master_id)
{
    if (g_dual_has_payload && !g_dual_has_v2 &&
        (g_dual_enabled || g_dual_ever_parsed) && out_master_id != NULL) {
        if (widget_id == WID_HISTOGRAM) {
            *out_master_id = WID_NEW_MASTER;
            g_route_hits++;
            return 0;
        }
        if (widget_id == WID_NEW_MASTER) {
            *out_master_id = WID_ROOT_MASTER;
            g_route_hits++;
            return 0;
        }
    }
    return g_real_level_route(self, widget_id, out_master_id);
}

__attribute__((noinline))
static int dual_get_layout_mode_hook(void *self, int dev)
{
    unsigned long lr = (unsigned long)(uintptr_t)__builtin_return_address(0);
    unsigned long pc = lr & ~1UL;
    int mode = g_real_get_layout_mode(self, dev);

    if (dev == 2) {
        a7r3_pb_focus_on_disp_mode(mode);
        a7r3_pb_wave_note_layout(self, dev, mode);
    }

    if (pc == (g_vu2_base + VU2_SWITCH_PICK_RET)) {
        g_real_mode = mode;
        if (g_dual_has_v2 && g_dual_enabled && mode == 4)
            return 1; /* Instantiate native WITH_INFO (0x26, mode 1) C++ object! */
    }

    if (g_dual_has_payload && g_dual_enabled) {
        if (g_dual_has_v2) {
            if (mode == 4 && pc == (g_vu2_base + VU2_GATE1_CALL_RET)) {
                g_gate1_hits++;
                return 5;
            }
            if ((mode == 4 || mode == 5) && pc == (g_vu2_base + VU2_GATE2_CALL_RET)) {
                return 4;
            }
            if (mode == 4 && dev == 0 && pc != (g_vu2_base + VU2_SWITCH_RAW_RET)) {
                return 1;
            }
        } else if (mode == 4 && pc == (g_vu2_base + VU2_GATE1_CALL_RET)) {
            g_gate1_hits++;
            return 5;
        }
    }
    return mode;
}

__attribute__((noinline))
static int dual_lkm_layout_hook(int dev)
{
    int mode = g_real_lkm_layout(dev);
    if (g_dual_has_v2 && g_dual_enabled && mode == 4 && g_real_mode == 4 && dev == 0)
        return 1;
    return mode;
}

__attribute__((noinline))
static void dual_set_disp_state_hook(void *self, int state)
{
    if (g_dual_has_v2 && g_dual_enabled && g_real_mode == 4 && state == 0) {
        unsigned long lr = (unsigned long)(uintptr_t)__builtin_return_address(0);
        unsigned long off = (lr & ~1UL) - g_vu2_base;
        if (off == VU2_BATT_HIDE_RET1 || off == VU2_BATT_HIDE_RET2 || off == VU2_BATT_HIDE_RET3)
            return; /* Keep Battery icon + % visible on mode 4 (0x29) */
    }
    g_real_sds(self, state);
}

int a7r3_dual_hud_install(void)
{
    unsigned long vu2_base, obj_base;
    volatile unsigned long *layout_slot, *resid_slot;

    if (g_dual_installed)
        return 0;

    vu2_base = a7r3_mod_base("/viewUnified2.so");
    obj_base = a7r3_mod_base("/libObj.so");
    if (!vu2_base || !obj_base) {
        a7r3_log_str("SDK_DUAL_NO_MOD\n");
        return -1;
    }

    layout_slot = (volatile unsigned long *)(vu2_base + VU2_GET_LAYOUT_MODE_GOT);
    resid_slot  = (volatile unsigned long *)(obj_base + LIBOBJ_GET_RESID_GOT);
    if (!a7r3_pm_writable((const void *)layout_slot, 4u) ||
        !a7r3_pm_writable((const void *)resid_slot, 4u)) {
        a7r3_log_str("SDK_DUAL_BAD_SLOT\n");
        return -2;
    }

    g_vu2_base = vu2_base;
    g_obj_base = obj_base;
    g_orig_get_layout_got  = *layout_slot;
    g_orig_get_resid_got   = *resid_slot;
    g_real_get_layout_mode = (get_layout_mode_fn)(vu2_base + VU2_GET_LAYOUT_REAL);
    g_real_get_res_id      = (get_res_id_fn)(obj_base + LIBOBJ_GET_RESID_REAL);

    g_dual_has_payload = dual_load_runtime_payloads();

    if (g_dual_has_payload) {
        volatile unsigned long *dtor_slot = (volatile unsigned long *)(obj_base + LIBOBJ_REC_DTOR_GOT);
        unsigned i;

        if (!a7r3_pm_writable((const void *)dtor_slot, 4u)) {
            a7r3_log_str("SDK_DUAL_BAD_SLOT\n");
            return -2;
        }
        g_orig_rec_dtor_got = *dtor_slot;
        g_real_rec_dtor     = (rec_dtor_fn)(obj_base + LIBOBJ_REC_DTOR_REAL);

        for (i = 0u; i < SAVED_REC_SLOTS; i++) {
            g_saved_recs[i].addr = NULL;
            g_saved_recs[i].orig_w0 = NULL;
        }

        if (g_dual_has_v2) {
            volatile unsigned long *lkm_slot  = (volatile unsigned long *)(vu2_base + VU2_LKM_GET_LAYOUT_GOT);
            volatile unsigned long *sds_slot  = (volatile unsigned long *)(vu2_base + VU2_SET_DISP_STATE_GOT);
            volatile unsigned long *wi_slot   = (volatile unsigned long *)(vu2_base + VU2_WI_ROUTE_SLOT);
            volatile unsigned long *hist_slot = (volatile unsigned long *)(vu2_base + VU2_HIST_ROUTE_SLOT);

            if (!a7r3_pm_writable((const void *)lkm_slot, 4u) ||
                !a7r3_pm_writable((const void *)sds_slot, 4u) ||
                !a7r3_pm_writable((const void *)wi_slot, 4u) ||
                !a7r3_pm_writable((const void *)hist_slot, 4u)) {
                a7r3_log_str("SDK_DUAL_BAD_SLOT\n");
                return -2;
            }
            if (*wi_slot != (vu2_base + VU2_WI_ROUTE_REAL) ||
                *hist_slot != (vu2_base + VU2_HIST_ROUTE_REAL)) {
                a7r3_log_hex("SDK_DUAL_WI_MISMATCH=", *wi_slot);
                a7r3_log_hex("SDK_DUAL_HIST_MISMATCH=", *hist_slot);
                return -3;
            }

            g_orig_lkm_layout_got  = *lkm_slot;
            g_orig_sds_got         = *sds_slot;
            g_orig_wi_route_slot   = *wi_slot;
            g_orig_hist_route_slot = *hist_slot;

            g_real_lkm_layout = (lkm_get_layout_fn)(vu2_base + VU2_LKM_GET_LAYOUT_REAL);
            g_real_sds        = (set_disp_state_fn)g_orig_sds_got;
            g_real_wi_route   = (route_fn)(vu2_base + VU2_WI_ROUTE_REAL);
            g_real_hist_route = (route_fn)(vu2_base + VU2_HIST_ROUTE_REAL);

            a7r3_dsb();
            *dtor_slot = (unsigned long)(uintptr_t)&dual_rec_dtor_hook;
            a7r3_dsb();
            *resid_slot  = (unsigned long)(uintptr_t)&dual_get_res_id_hook;
            *layout_slot = (unsigned long)(uintptr_t)&dual_get_layout_mode_hook;
            *lkm_slot    = (unsigned long)(uintptr_t)&dual_lkm_layout_hook;
            *sds_slot    = (unsigned long)(uintptr_t)&dual_set_disp_state_hook;
            *wi_slot     = (unsigned long)(uintptr_t)&dual_wi_route_hook;
            *hist_slot   = (unsigned long)(uintptr_t)&dual_hist_route_hook;
            a7r3_dsb();

            g_rec_dtor_got    = dtor_slot;
            g_lkm_layout_got  = lkm_slot;
            g_sds_got         = sds_slot;
            g_wi_route_slot   = wi_slot;
            g_hist_route_slot = hist_slot;
            g_dual_enabled    = 1;
            a7r3_log_hex("SDK_DUAL_V2_OK=", 1UL);
        } else {
            volatile unsigned long *route_slot = (volatile unsigned long *)(vu2_base + VU2_LEVEL_ROUTE_SLOT);
            if (!a7r3_pm_writable((const void *)route_slot, 4u)) {
                a7r3_log_str("SDK_DUAL_BAD_SLOT\n");
                return -2;
            }
            if (*route_slot != (vu2_base + VU2_LEVEL_ROUTE_REAL)) {
                a7r3_log_hex("SDK_DUAL_ROUTE_MISMATCH=", *route_slot);
                return -3;
            }
            g_orig_route_slot  = *route_slot;
            g_real_level_route = (route_fn)(vu2_base + VU2_LEVEL_ROUTE_REAL);

            a7r3_dsb();
            *dtor_slot = (unsigned long)(uintptr_t)&dual_rec_dtor_hook;
            a7r3_dsb();
            *resid_slot  = (unsigned long)(uintptr_t)&dual_get_res_id_hook;
            *layout_slot = (unsigned long)(uintptr_t)&dual_get_layout_mode_hook;
            *route_slot  = (unsigned long)(uintptr_t)&dual_level_route_hook;
            a7r3_dsb();

            g_rec_dtor_got = dtor_slot;
            g_route_slot   = route_slot;
            a7r3_log_hex("SDK_DUAL_PAYLOAD_OK=", 1UL);
        }
    } else {
        /* Still install getResID (for a7r3_disp_state) & layout_mode (for playback). */
        a7r3_dsb();
        *resid_slot  = (unsigned long)(uintptr_t)&dual_get_res_id_hook;
        *layout_slot = (unsigned long)(uintptr_t)&dual_get_layout_mode_hook;
        a7r3_dsb();
        a7r3_log_str("SDK_DUAL_NO_PAYLOAD_BIN\n");
    }

    g_get_resid_got  = resid_slot;
    g_get_layout_got = layout_slot;
    g_dual_installed = 1;
    a7r3_dsb();
    a7r3_log_hex("SDK_DUAL_HOOKS=", 1UL);
    return 0;
}

void a7r3_dual_hud_remove(void)
{
    if (!g_dual_installed)
        return;

    g_dual_enabled = 0;
    a7r3_dsb();

    /* Restore getResID first and drain any active ResourceLayoutParser frame
     * before restoring ~RecordPtr. */
    if (g_get_resid_got) {
        *g_get_resid_got = g_orig_get_resid_got;
        g_get_resid_got = NULL;
        a7r3_dsb();
        a7r3_nanosleep_ms(30u);
    }

    if (g_rec_dtor_got) {
        *g_rec_dtor_got = g_orig_rec_dtor_got;
        g_rec_dtor_got = NULL;
    }
    if (g_wi_route_slot) {
        *g_wi_route_slot = g_orig_wi_route_slot;
        g_wi_route_slot = NULL;
    }
    if (g_hist_route_slot) {
        *g_hist_route_slot = g_orig_hist_route_slot;
        g_hist_route_slot = NULL;
    }
    if (g_route_slot) {
        *g_route_slot = g_orig_route_slot;
        g_route_slot = NULL;
    }
    if (g_sds_got) {
        *g_sds_got = g_orig_sds_got;
        g_sds_got = NULL;
    }
    if (g_lkm_layout_got) {
        *g_lkm_layout_got = g_orig_lkm_layout_got;
        g_lkm_layout_got = NULL;
    }
    if (g_get_layout_got) {
        *g_get_layout_got = g_orig_get_layout_got;
        g_get_layout_got = NULL;
    }
    a7r3_dsb();
    a7r3_nanosleep_ms(30u);

    g_dual_has_payload = 0;
    g_dual_has_v2 = 0;
    g_dual_installed = 0;
    a7r3_log_hex("SDK_DUAL_RESTORED=", 1UL);
}

int a7r3_dual_hud_has_payload(void)
{
    return g_dual_has_payload;
}

int a7r3_dual_hud_has_v2(void)
{
    return g_dual_has_v2;
}

int a7r3_dual_hud_get_lcd_mode(void)
{
    return g_real_mode;
}

void a7r3_dual_hud_set_enabled(int enable)
{
    int on = enable ? 1 : 0;
    if (on && !g_dual_has_payload) {
        a7r3_log_str("SDK_DUAL_NO_PAYLOAD\n");
        g_dual_enabled = 0;
        return;
    }
    if (on == g_dual_enabled)
        return;
    g_dual_enabled = on;
    a7r3_dsb();
    a7r3_log_hex("SDK_DUAL_HUD=", (unsigned long)on);
}

int a7r3_dual_hud_get_enabled(void)
{
    return g_dual_enabled;
}

int a7r3_dual_hud_take_stats(unsigned *out_parse, unsigned *out_gate1, unsigned *out_route)
{
    unsigned p = g_parse_hits;
    unsigned g = g_gate1_hits;
    unsigned r = g_route_hits;

    if (p == g_last_parse_hits && g == g_last_gate1_hits && r == g_last_route_hits)
        return 0;

    g_last_parse_hits = p;
    g_last_gate1_hits = g;
    g_last_route_hits = r;

    if (out_parse)
        *out_parse = p;
    if (out_gate1)
        *out_gate1 = g;
    if (out_route)
        *out_route = r;
    return 1;
}
