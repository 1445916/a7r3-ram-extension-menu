#include "a7r3_config.h"
#include "a7r3_aspect43.h"
#include "a7r3_bulb14.h"
#include "a7r3_display_cal.h"
#include "a7r3_dual_hud.h"
#include "a7r3_ev_dial.h"
#include "a7r3_fb.h"
#include "a7r3_focus_bracket.h"
#include "a7r3_focus_bracket_view.h"
#include "a7r3_radial_menu.h"
#include "a7r3_frame_mask.h"
#include "a7r3_input.h"
#include "a7r3_liro.h"
#include "a7r3_long_exp.h"
#include "a7r3_lut.h"
#include "a7r3_lut_view.h"
#include "a7r3_menu_touch.h"
#include "a7r3_pb_focus.h"
#include "a7r3_pb_wave.h"
#include "a7r3_lv_wave.h"
#include "a7r3_perf_fix.h"
#include "a7r3_rear_lcd60.h"
#include "a7r3_shutter_sfx.h"
#include "a7r3_staple_track.h"
#include "a7r3_sys.h"
#include "a7r3_video_mod.h"
#include "a7r3_wifi5g.h"

#define CFG_SD_DIR          "A7R3EXT"
#define CFG_SD_REL_PATH     "A7R3EXT\\CONFIG.CFG"
#define CFG_LEGACY_DCAL     "A7R3EXT\\DCAL.CFG"
#define CFG_BUILTIN_SFX     "__builtin__"

#define CFG_BUF_CAP         4096u
#define CFG_MAX_ENTRIES     64u
#define CFG_RAW_VAL_CAP     48u
#define CFG_DEBOUNCE_MS     1500u

typedef enum {
    CFG_TYPE_INT = 0,
    CFG_TYPE_STR = 1,
} a7r3_cfg_type_t;

struct a7r3_cfg_entry {
    const char *key;
    a7r3_cfg_type_t type;
    int min_val;
    int max_val;
    int (*is_ready)(void);
    int (*get_int)(void);
    void (*set_int)(int v);
    void (*get_str)(char *buf, unsigned cap);
    void (*set_str)(const char *s);
};

static volatile int g_auto_save = 1;
static volatile int g_cfg_loading;
static volatile int g_cfg_shutting_down;
static volatile int g_dirty;
static volatile unsigned g_dirty_ms;
static volatile int g_req_save_now;

static uint8_t g_cfg_buf[CFG_BUF_CAP];
static char g_raw_vals[CFG_MAX_ENTRIES][CFG_RAW_VAL_CAP];
static uint8_t g_has_raw[CFG_MAX_ENTRIES];

/* =========================================================================
 * Freestanding String / Formatting Helpers (no libc, no __aeabi_idiv)
 * ========================================================================= */

static char ascii_lo(char c)
{
    if (c >= 'A' && c <= 'Z')
        return (char)(c + ('a' - 'A'));
    return c;
}

static void str_copy_cap(char *dst, const char *src, unsigned cap)
{
    unsigned i = 0u;
    if (cap == 0u)
        return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    while (i + 1u < cap && src[i]) {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

static void str_copy_sanitized(char *dst, const char *src, unsigned cap)
{
    unsigned i = 0u, o = 0u;
    if (cap == 0u)
        return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    while (src[i] && o + 1u < cap) {
        char c = src[i++];
        if (c == '\r' || c == '\n')
            continue;
        dst[o++] = c;
    }
    dst[o] = '\0';
}

static int str_eq(const char *a, const char *b)
{
    unsigned i = 0u;
    if (!a || !b)
        return 0;
    while (a[i] && b[i]) {
        if (a[i] != b[i])
            return 0;
        i++;
    }
    return a[i] == '\0' && b[i] == '\0';
}

static int str_eq_ci(const char *a, const char *b)
{
    unsigned i = 0u;
    if (!a || !b)
        return 0;
    while (a[i] && b[i]) {
        if (ascii_lo(a[i]) != ascii_lo(b[i]))
            return 0;
        i++;
    }
    return a[i] == '\0' && b[i] == '\0';
}

static int str_eq_len(const char *a, unsigned alen, const char *b)
{
    unsigned i = 0u;
    if (!a || !b)
        return 0;
    while (i < alen && b[i]) {
        if (a[i] != b[i])
            return 0;
        i++;
    }
    return i == alen && b[i] == '\0';
}

static int clamp_int(int v, int lo, int hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static char *buf_append_str(char *dst, const char *end, const char *s)
{
    if (!s)
        return dst;
    while (*s && dst < end)
        *dst++ = *s++;
    return dst;
}

static char *buf_append_sint(char *dst, const char *end, int v)
{
    static const unsigned p10[10] = {
        1000000000u, 100000000u, 10000000u, 1000000u, 100000u,
        10000u, 1000u, 100u, 10u, 1u
    };
    unsigned uv;
    unsigned i;
    int started = 0;

    if (dst >= end)
        return dst;
    if (v < 0) {
        *dst++ = '-';
        uv = (unsigned)(-(v + 1)) + 1u;
    } else {
        uv = (unsigned)v;
    }
    for (i = 0u; i < 10u; i++) {
        unsigned base = p10[i];
        unsigned d = 0u;
        while (uv >= base) {
            uv -= base;
            d++;
        }
        if (d > 0u || started || i == 9u) {
            started = 1;
            if (dst < end)
                *dst++ = (char)('0' + d);
        }
    }
    return dst;
}

static int parse_sint(const char *s, int *out_val)
{
    unsigned i = 0u;
    int sign = 1;
    int v = 0;
    int digits = 0;

    if (!s)
        return 0;
    while (s[i] == ' ' || s[i] == '\t')
        i++;
    if (s[i] == '+' || s[i] == '-') {
        if (s[i] == '-')
            sign = -1;
        i++;
    }
    while (s[i] >= '0' && s[i] <= '9') {
        if (v < 100000)
            v = v * 10 + (int)(s[i] - '0');
        digits++;
        i++;
    }
    while (s[i] == ' ' || s[i] == '\t')
        i++;
    if (digits == 0 || s[i] != '\0')
        return 0;
    *out_val = v * sign;
    return 1;
}

/* =========================================================================
 * Module Adapter Getters / Setters / Ready Guards
 * ========================================================================= */

static int cfg_lut_view_ready(void)
{
    return a7r3_lut_is_ready() && a7r3_lut_view_is_ready();
}

static int cfg_fbview_ready(void)
{
    return a7r3_focus_bracket_is_ready() && a7r3_focus_bracket_view_is_ready();
}

static int cfg_radial_ready(void)
{
    return a7r3_radial_menu_is_ready();
}

static void cfg_sfx_file_get(char *buf, unsigned cap)
{
    int sel = a7r3_shutter_sfx_get_selected();
    if (sel <= 0) {
        str_copy_cap(buf, CFG_BUILTIN_SFX, cap);
        return;
    }
    str_copy_cap(buf, a7r3_shutter_sfx_name(sel), cap);
}

static void cfg_sfx_file_set(const char *s)
{
    int cnt, i;

    if (!s || !s[0] || str_eq(s, CFG_BUILTIN_SFX)) {
        (void)a7r3_shutter_sfx_select(0);
        return;
    }
    if (a7r3_shutter_sfx_sd_count() == 0)
        (void)a7r3_shutter_sfx_rescan_sd_sync();
    cnt = a7r3_shutter_sfx_count();
    for (i = A7R3_SFX_BUILTIN_CNT; i < cnt; i++) {
        if (str_eq_ci(a7r3_shutter_sfx_name(i), s)) {
            (void)a7r3_shutter_sfx_select(i);
            return;
        }
    }
    (void)a7r3_shutter_sfx_select(0);
}

static void cfg_lut_pack_get(char *buf, unsigned cap)
{
    int cnt = a7r3_lut_pack_count();
    int sel = a7r3_lut_pack_selected();
    if (cnt <= 0 || sel < 0 || sel >= cnt) {
        str_copy_cap(buf, "", cap);
        return;
    }
    str_copy_cap(buf, a7r3_lut_pack_name(sel), cap);
}

static void cfg_lut_pack_set(const char *s)
{
    int cnt, cur, i;

    if (!s || !s[0] || !a7r3_lut_is_ready())
        return;
    cnt = a7r3_lut_pack_count();
    cur = a7r3_lut_pack_selected();
    for (i = 0; i < cnt; i++) {
        if (str_eq_ci(a7r3_lut_pack_name(i), s)) {
            if (i != cur)
                (void)a7r3_lut_pack_select(i);
            return;
        }
    }
}

static void cfg_lut_item_get(char *buf, unsigned cap)
{
    int sel = a7r3_lut_get_selected();
    if (sel <= 0) {
        str_copy_cap(buf, "", cap);
        return;
    }
    str_copy_cap(buf, a7r3_lut_get_name(sel), cap);
}

static void cfg_lut_item_set(const char *s)
{
    int cnt, i;

    if (!a7r3_lut_is_ready())
        return;
    if (!s || !s[0]) {
        a7r3_lut_select(0);
        return;
    }
    cnt = a7r3_lut_count();
    for (i = 1; i < cnt; i++) {
        if (str_eq_ci(a7r3_lut_get_name(i), s)) {
            a7r3_lut_select(i);
            return;
        }
    }
    a7r3_lut_select(0);
}

static void cfg_radial_shortcut_set(int v)
{
    if (v != 0 && a7r3_lut_view_get_shortcut() == v)
        a7r3_lut_view_set_shortcut(A7R3_LUTVIEW_SHORTCUT_OFF);
    if (v != 0 && a7r3_display_cal_get_shortcut() == v)
        a7r3_display_cal_set_shortcut(A7R3_DCAL_SHORTCUT_OFF);
    if (v != 0 && a7r3_ev_dial_get_hold_key() == v)
        a7r3_ev_dial_set_hold_key(A7R3_EV_HOLD_OFF);
    if (v != 0 && a7r3_focus_bracket_view_get_shortcut() == v)
        a7r3_focus_bracket_view_set_shortcut(A7R3_FBVIEW_SHORTCUT_OFF);
    a7r3_radial_menu_set_shortcut(v);
}

static void cfg_fb_shortcut_set(int v)
{
    if (v != 0 && a7r3_lut_view_get_shortcut() == v)
        a7r3_lut_view_set_shortcut(A7R3_LUTVIEW_SHORTCUT_OFF);
    if (v != 0 && a7r3_display_cal_get_shortcut() == v)
        a7r3_display_cal_set_shortcut(A7R3_DCAL_SHORTCUT_OFF);
    if (v != 0 && a7r3_ev_dial_get_hold_key() == v)
        a7r3_ev_dial_set_hold_key(A7R3_EV_HOLD_OFF);
    if (v != 0 && a7r3_radial_menu_get_shortcut() == v)
        a7r3_radial_menu_set_shortcut(A7R3_RADIAL_SHORTCUT_OFF);
    a7r3_focus_bracket_view_set_shortcut(v);
}

static void cfg_lut_shortcut_set(int v)
{
    if (v != 0 && a7r3_display_cal_get_shortcut() == v)
        a7r3_display_cal_set_shortcut(A7R3_DCAL_SHORTCUT_OFF);
    if (v != 0 && a7r3_ev_dial_get_hold_key() == v)
        a7r3_ev_dial_set_hold_key(A7R3_EV_HOLD_OFF);
    if (v != 0 && a7r3_focus_bracket_view_get_shortcut() == v)
        a7r3_focus_bracket_view_set_shortcut(A7R3_FBVIEW_SHORTCUT_OFF);
    if (v != 0 && a7r3_radial_menu_get_shortcut() == v)
        a7r3_radial_menu_set_shortcut(A7R3_RADIAL_SHORTCUT_OFF);
    a7r3_lut_view_set_shortcut(v);
}

static void cfg_dcal_shortcut_set(int v)
{
    if (v != 0 && a7r3_lut_view_get_shortcut() == v)
        a7r3_lut_view_set_shortcut(A7R3_LUTVIEW_SHORTCUT_OFF);
    if (v != 0 && a7r3_ev_dial_get_hold_key() == v)
        a7r3_ev_dial_set_hold_key(A7R3_EV_HOLD_OFF);
    if (v != 0 && a7r3_focus_bracket_view_get_shortcut() == v)
        a7r3_focus_bracket_view_set_shortcut(A7R3_FBVIEW_SHORTCUT_OFF);
    if (v != 0 && a7r3_radial_menu_get_shortcut() == v)
        a7r3_radial_menu_set_shortcut(A7R3_RADIAL_SHORTCUT_OFF);
    a7r3_display_cal_set_shortcut(v);
}

static void cfg_ev_hold_key_set(int v)
{
    if (v >= 1 && v <= 6) {
        if (a7r3_lut_view_get_shortcut() == v)
            a7r3_lut_view_set_shortcut(A7R3_LUTVIEW_SHORTCUT_OFF);
        if (a7r3_display_cal_get_shortcut() == v)
            a7r3_display_cal_set_shortcut(A7R3_DCAL_SHORTCUT_OFF);
        if (a7r3_focus_bracket_view_get_shortcut() == v)
            a7r3_focus_bracket_view_set_shortcut(A7R3_FBVIEW_SHORTCUT_OFF);
        if (a7r3_radial_menu_get_shortcut() == v)
            a7r3_radial_menu_set_shortcut(A7R3_RADIAL_SHORTCUT_OFF);
    }
    a7r3_ev_dial_set_hold_key(v);
}

static void cfg_rear_lcd60_set(int v)
{
    a7r3_rear_lcd60_set_enabled(v, 0);
}

#define DECL_DCAL_PARAM_WRAPPERS(NAME, PARAM_ID) \
    static int cfg_dcal_##NAME##_get(void) { return a7r3_display_cal_get_param(PARAM_ID); } \
    static void cfg_dcal_##NAME##_set(int v) { a7r3_display_cal_set_param_noapply(PARAM_ID, v); }

DECL_DCAL_PARAM_WRAPPERS(temp,  A7R3_DCAL_PARAM_TEMP)
DECL_DCAL_PARAM_WRAPPERS(tint,  A7R3_DCAL_PARAM_TINT)
DECL_DCAL_PARAM_WRAPPERS(sat,   A7R3_DCAL_PARAM_SAT)
DECL_DCAL_PARAM_WRAPPERS(hue,   A7R3_DCAL_PARAM_HUE)
DECL_DCAL_PARAM_WRAPPERS(rgain, A7R3_DCAL_PARAM_RGAIN)
DECL_DCAL_PARAM_WRAPPERS(ggain, A7R3_DCAL_PARAM_GGAIN)
DECL_DCAL_PARAM_WRAPPERS(bgain, A7R3_DCAL_PARAM_BGAIN)

/* CONFIG.CFG load applies liro.menu without implying a flash is mounted;
 * only the menu toggle itself latches physical flash presence. */
static void cfg_liro_menu_set(int on)
{
    a7r3_liro_menu_set_enabled(on);
    if (g_cfg_loading && a7r3_liro_menu_enabled())
        a7r3_liro_menu_clear_phys_latch();
}

/* =========================================================================
 * Declarative Parameter Table (ordered strictly by runtime dependency!)
 * ========================================================================= */

#define CFG_INT(KEY, MINV, MAXV, READY, GETF, SETF) \
    { (KEY), CFG_TYPE_INT, (MINV), (MAXV), (READY), (GETF), (SETF), NULL, NULL }

#define CFG_STR(KEY, READY, GETS, SETS) \
    { (KEY), CFG_TYPE_STR, 0, 0, (READY), NULL, NULL, (GETS), (SETS) }

static const struct a7r3_cfg_entry g_cfg_table[] = {
    CFG_INT("cfg.autosave",     0, 1,  NULL,                          a7r3_config_get_auto_save,         a7r3_config_set_auto_save),

    /* Page 1: UI / overlays / input */
    CFG_INT("ev_shield",        0, 1,  NULL,                          a7r3_input_get_ev_dial_shield,     a7r3_input_set_ev_dial_shield),
    CFG_INT("ev_hold_key",      0, A7R3_EV_HOLD_COUNT - 1, a7r3_ev_dial_is_ready, a7r3_ev_dial_get_hold_key, cfg_ev_hold_key_set),
    CFG_INT("dual_hud",         0, 1,  a7r3_dual_hud_has_payload,     a7r3_dual_hud_get_enabled,         a7r3_dual_hud_set_enabled),
    CFG_INT("pb_focus",         0, 2,  NULL,                          a7r3_pb_focus_get_mode,            a7r3_pb_focus_set_mode),
    CFG_INT("pb_wave",          0, A7R3_PB_WAVE_MODE_COUNT - 1, NULL, a7r3_pb_wave_get_mode, a7r3_pb_wave_set_mode),
    CFG_INT("lv_wave",          0, A7R3_LV_WAVE_MODE_COUNT - 1, NULL, a7r3_lv_wave_get_mode, a7r3_lv_wave_set_mode),
    CFG_INT("menu_touch",       0, 1,  NULL,                          a7r3_menu_touch_get_enabled,       a7r3_menu_touch_set_enabled),
    CFG_INT("frame_mask.style", 0, 2,  NULL,                          a7r3_frame_mask_get_style,         a7r3_frame_mask_set_style),
    CFG_INT("frame_mask",       0, 3,  NULL,                          a7r3_frame_mask_get_ratio,         a7r3_frame_mask_set_ratio),
    CFG_INT("rec_frame",        0, 1,  a7r3_frame_mask_rec_frame_is_ready, a7r3_frame_mask_get_rec_frame, a7r3_frame_mask_set_rec_frame),
    CFG_INT("perf_fix",         0, 1,  a7r3_perf_fix_is_ready,        a7r3_perf_fix_get_enabled,         a7r3_perf_fix_set_enabled),

    /* Shutter SFX: volume & WAV before trigger mode */
    CFG_INT("sfx.vol",          0, 2,  NULL,                          a7r3_shutter_sfx_get_volume,       a7r3_shutter_sfx_set_volume),
    CFG_STR("sfx.file",                NULL,                          cfg_sfx_file_get,                  cfg_sfx_file_set),
    CFG_INT("sfx.mode",         0, 3,  NULL,                          a7r3_shutter_sfx_get_mode,         a7r3_shutter_sfx_set_mode),

    /* LUT: pack first -> sliders -> item -> live sidebar prefs */
    CFG_STR("lut.pack",                a7r3_lut_is_ready,             cfg_lut_pack_get,                  cfg_lut_pack_set),
    CFG_INT("lut.strength",     0, 19, a7r3_lut_is_ready,             a7r3_lut_get_strength,             a7r3_lut_set_strength),
    CFG_INT("lut.contrast",     0, 6,  a7r3_lut_is_ready,             a7r3_lut_get_contrast,             a7r3_lut_set_contrast),
    CFG_INT("lut.sat",          0, 6,  a7r3_lut_is_ready,             a7r3_lut_get_sat,                  a7r3_lut_set_sat),
    CFG_INT("lut.highlights",   0, 6,  a7r3_lut_is_ready,             a7r3_lut_get_highlights,           a7r3_lut_set_highlights),
    CFG_INT("lut.shadows",      0, 6,  a7r3_lut_is_ready,             a7r3_lut_get_shadows,              a7r3_lut_set_shadows),
    CFG_INT("lut.fade",         0, 9,  a7r3_lut_is_ready,             a7r3_lut_get_fade,                 a7r3_lut_set_fade),
    CFG_INT("lut.mode",         0, A7R3_LUT_MODE_COUNT - 1, a7r3_lut_is_ready, a7r3_lut_get_mode,      a7r3_lut_set_mode),
    CFG_STR("lut.item",                a7r3_lut_is_ready,             cfg_lut_item_get,                  cfg_lut_item_set),
    CFG_INT("lut.shortcut",     0, 6,  cfg_lut_view_ready,            a7r3_lut_view_get_shortcut,        cfg_lut_shortcut_set),
    CFG_INT("lut.side",         0, 1,  cfg_lut_view_ready,            a7r3_lut_view_get_side,            a7r3_lut_view_set_side),
    CFG_INT("lut.s1_exit",      0, 1,  cfg_lut_view_ready,            a7r3_lut_view_get_s1_exit,         a7r3_lut_view_set_s1_exit),

    /* DisplayCal: sliders without VPH write first -> sidebar prefs -> preset (applies matrix) */
    CFG_INT("dcal.temp",      -10, 10, a7r3_display_cal_is_ready,     cfg_dcal_temp_get,                 cfg_dcal_temp_set),
    CFG_INT("dcal.tint",      -10, 10, a7r3_display_cal_is_ready,     cfg_dcal_tint_get,                 cfg_dcal_tint_set),
    CFG_INT("dcal.sat",       -10, 10, a7r3_display_cal_is_ready,     cfg_dcal_sat_get,                  cfg_dcal_sat_set),
    CFG_INT("dcal.hue",       -10, 10, a7r3_display_cal_is_ready,     cfg_dcal_hue_get,                  cfg_dcal_hue_set),
    CFG_INT("dcal.r_gain",    -10, 10, a7r3_display_cal_is_ready,     cfg_dcal_rgain_get,                cfg_dcal_rgain_set),
    CFG_INT("dcal.g_gain",    -10, 10, a7r3_display_cal_is_ready,     cfg_dcal_ggain_get,                cfg_dcal_ggain_set),
    CFG_INT("dcal.b_gain",    -10, 10, a7r3_display_cal_is_ready,     cfg_dcal_bgain_get,                cfg_dcal_bgain_set),
    CFG_INT("dcal.side",        0, 1,  a7r3_display_cal_is_ready,     a7r3_display_cal_get_side,         a7r3_display_cal_set_side),
    CFG_INT("dcal.s1_exit",     0, 1,  a7r3_display_cal_is_ready,     a7r3_display_cal_get_s1_exit,      a7r3_display_cal_set_s1_exit),
    CFG_INT("dcal.shortcut",    0, 6,  a7r3_display_cal_is_ready,     a7r3_display_cal_get_shortcut,     cfg_dcal_shortcut_set),
    CFG_INT("dcal.preset",      0, 5,  a7r3_display_cal_is_ready,     a7r3_display_cal_get_preset,       a7r3_display_cal_set_preset),

    /* Focus Bracketing */
    CFG_INT("fb.shots",         0, 8,  a7r3_focus_bracket_is_ready,   a7r3_focus_bracket_get_shots_idx,  a7r3_focus_bracket_set_shots_idx),
    CFG_INT("fb.step",          0, 9,  a7r3_focus_bracket_is_ready,   a7r3_focus_bracket_get_step_idx,   a7r3_focus_bracket_set_step_idx),
    CFG_INT("fb.dir",           0, 2,  a7r3_focus_bracket_is_ready,   a7r3_focus_bracket_get_dir,        a7r3_focus_bracket_set_dir),
    CFG_INT("fb.return",        0, 1,  a7r3_focus_bracket_is_ready,   a7r3_focus_bracket_get_auto_return,a7r3_focus_bracket_set_auto_return),
    CFG_INT("fb.group",         0, 1,  a7r3_focus_bracket_is_ready,   a7r3_focus_bracket_get_group_photos,a7r3_focus_bracket_set_group_photos),
    CFG_INT("fb.hud",           0, 1,  a7r3_focus_bracket_is_ready,   a7r3_focus_bracket_get_hud_sticky,  a7r3_focus_bracket_set_hud_sticky),
    CFG_INT("fb.shortcut",      0, 6,  cfg_fbview_ready,              a7r3_focus_bracket_view_get_shortcut, cfg_fb_shortcut_set),
    CFG_INT("radial.shortcut",  0, 6,  cfg_radial_ready,             a7r3_radial_menu_get_shortcut,     cfg_radial_shortcut_set),

    /* Video Mod: sub-options before master enable */
    CFG_INT("vid.os",           0, 2,  a7r3_video_mod_is_ready,       a7r3_video_mod_get_os_mode,        a7r3_video_mod_set_os_mode),
    CFG_INT("vid.gop",          0, 2,  a7r3_video_mod_is_ready,       a7r3_video_mod_get_gop_mode,       a7r3_video_mod_set_gop_mode),
    CFG_INT("vid.tier",         0, 1,  a7r3_video_mod_is_ready,       a7r3_video_mod_get_max_tier,       a7r3_video_mod_set_max_tier),
    CFG_INT("vid.codec",        0, 1,  a7r3_video_mod_is_ready,       a7r3_video_mod_get_codec,          a7r3_video_mod_set_codec),
    CFG_INT("vid.chroma",       0, 2,  a7r3_video_mod_is_ready,       a7r3_video_mod_get_chroma,         a7r3_video_mod_set_chroma),
    CFG_INT("vid.enable",       0, 1,  a7r3_video_mod_is_ready,       a7r3_video_mod_get_enabled,        a7r3_video_mod_set_enabled),
    CFG_INT("vid.nr",           0, 2,  a7r3_video_mod_nr_is_ready,    a7r3_video_mod_get_nr_mode,        a7r3_video_mod_set_nr_mode),
    CFG_INT("vid.dcv",          0, 1,  a7r3_video_mod_dcv_is_ready,   a7r3_video_mod_get_dcv_mode,       a7r3_video_mod_set_dcv_mode),

    /* Kernel & firmware switches */
    CFG_INT("bulb14",           0, 1,  a7r3_bulb14_is_ready,          a7r3_bulb14_get_enabled,           a7r3_bulb14_set_enabled),
    CFG_INT("aspect43",         0, 1,  a7r3_aspect43_is_ready,        a7r3_aspect43_get_enabled,         a7r3_aspect43_set_enabled),
    CFG_INT("wifi5g",           0, 5,  a7r3_wifi5g_is_ready,          a7r3_wifi5g_get_mode,              a7r3_wifi5g_set_mode),
    CFG_INT("staple",           0, 1,  a7r3_staple_track_is_ready,    a7r3_staple_track_get_enabled,     a7r3_staple_track_set_enabled),
    CFG_INT("rear_lcd60",       0, 1,  a7r3_rear_lcd60_is_ready,      a7r3_rear_lcd60_get_enabled,       cfg_rear_lcd60_set),
    CFG_INT("long_exp.preset",  0, A7R3_LEXP_PRESET_COUNT - 1, a7r3_long_exp_is_ready, a7r3_long_exp_get_preset, a7r3_long_exp_set_preset),
    CFG_INT("liro.menu",        0, 1,  NULL, a7r3_liro_menu_enabled, cfg_liro_menu_set),
};

#define CFG_TABLE_COUNT ((unsigned)(sizeof(g_cfg_table) / sizeof(g_cfg_table[0])))

/* =========================================================================
 * Parsing / Serialization / Persistence
 * ========================================================================= */

static int find_table_idx(const char *key, unsigned klen)
{
    unsigned i;
    for (i = 0u; i < CFG_TABLE_COUNT; i++) {
        if (str_eq_len(key, klen, g_cfg_table[i].key))
            return (int)i;
    }
    return -1;
}

static int find_legacy_dcal_idx(const char *key, unsigned klen)
{
    static const char *const legacy_keys[11] = {
        "preset", "side", "s1_exit", "shortcut",
        "temp", "tint", "sat", "hue", "r_gain", "g_gain", "b_gain"
    };
    static const char *const new_keys[11] = {
        "dcal.preset", "dcal.side", "dcal.s1_exit", "dcal.shortcut",
        "dcal.temp", "dcal.tint", "dcal.sat", "dcal.hue",
        "dcal.r_gain", "dcal.g_gain", "dcal.b_gain"
    };
    unsigned i;
    for (i = 0u; i < 11u; i++) {
        if (str_eq_len(key, klen, legacy_keys[i])) {
            unsigned k = 0u;
            while (new_keys[i][k])
                k++;
            return find_table_idx(new_keys[i], k);
        }
    }
    return -1;
}

static void clear_raw_cache(void)
{
    unsigned i;
    for (i = 0u; i < CFG_MAX_ENTRIES; i++) {
        g_has_raw[i] = 0u;
        g_raw_vals[i][0] = '\0';
    }
}

static int parse_cfg_buffer(const char *buf, int len, int is_legacy, int require_end)
{
    int pos = 0;
    int seen_end = 0;

    clear_raw_cache();

    while (pos < len) {
        int ls = pos;
        int le;
        int eq = -1;

        while (pos < len && buf[pos] != '\n' && buf[pos] != '\r') {
            if (eq < 0 && buf[pos] == '=')
                eq = pos;
            pos++;
        }
        le = pos;
        while (pos < len && (buf[pos] == '\n' || buf[pos] == '\r'))
            pos++;

        if (ls >= le || buf[ls] == '#' || eq <= ls)
            continue;

        {
            const char *key = buf + ls;
            unsigned klen = (unsigned)(eq - ls);
            const char *val_s = buf + eq + 1;
            unsigned vlen = (unsigned)(le - (eq + 1));
            int idx;

            if (str_eq_len(key, klen, "end")) {
                if (vlen >= 1u && val_s[0] == '1')
                    seen_end = 1;
                continue;
            }
            if (str_eq_len(key, klen, "version"))
                continue;

            idx = is_legacy ? find_legacy_dcal_idx(key, klen) : find_table_idx(key, klen);
            if (idx >= 0 && (unsigned)idx < CFG_MAX_ENTRIES) {
                unsigned cpy = (vlen < CFG_RAW_VAL_CAP - 1u) ? vlen : (CFG_RAW_VAL_CAP - 1u);
                unsigned k;
                for (k = 0u; k < cpy; k++)
                    g_raw_vals[idx][k] = val_s[k];
                g_raw_vals[idx][cpy] = '\0';
                g_has_raw[idx] = 1u;
            }
        }
    }

    if (require_end && !seen_end) {
        clear_raw_cache();
        return -1;
    }
    return 0;
}

static unsigned format_cfg_buffer(char *buf, unsigned cap)
{
    char *p = buf;
    char *end = buf + cap;
    char val_buf[CFG_RAW_VAL_CAP];
    unsigned i;

    p = buf_append_str(p, end, "# A7R3 Extension Config\n");
    p = buf_append_str(p, end, "version=1\n");

    for (i = 0u; i < CFG_TABLE_COUNT && i < CFG_MAX_ENTRIES; i++) {
        const struct a7r3_cfg_entry *e = &g_cfg_table[i];
        int ready = e->is_ready ? e->is_ready() : 1;

        if (!ready) {
            if (!g_has_raw[i])
                continue;
            p = buf_append_str(p, end, e->key);
            if (p < end) *p++ = '=';
            p = buf_append_str(p, end, g_raw_vals[i]);
            if (p < end) *p++ = '\n';
            continue;
        }

        if (e->type == CFG_TYPE_INT) {
            int v = clamp_int(e->get_int(), e->min_val, e->max_val);
            char *vs = val_buf;
            char *ve = buf_append_sint(vs, val_buf + sizeof(val_buf) - 1u, v);
            *ve = '\0';
            str_copy_cap(g_raw_vals[i], val_buf, CFG_RAW_VAL_CAP);
            g_has_raw[i] = 1u;
            p = buf_append_str(p, end, e->key);
            if (p < end) *p++ = '=';
            p = buf_append_str(p, end, val_buf);
            if (p < end) *p++ = '\n';
        } else {
            e->get_str(val_buf, sizeof(val_buf));
            str_copy_sanitized(g_raw_vals[i], val_buf, CFG_RAW_VAL_CAP);
            g_has_raw[i] = 1u;
            p = buf_append_str(p, end, e->key);
            if (p < end) *p++ = '=';
            p = buf_append_str(p, end, g_raw_vals[i]);
            if (p < end) *p++ = '\n';
        }
    }

    p = buf_append_str(p, end, "end=1\n");
    return (unsigned)(p - buf);
}

static int execute_save_cfg(int show_toast)
{
    unsigned len = format_cfg_buffer((char *)g_cfg_buf, CFG_BUF_CAP);
    int rc = a7r3_shutter_sfx_write_sd_file(CFG_SD_DIR, CFG_SD_REL_PATH,
                                            g_cfg_buf, len);
    if (show_toast) {
        a7r3_fb_toast_show(rc >= 0 ? "CONFIG SAVED" : "CONFIG SAVE ERR", 1800u);
        a7r3_log_hex("SDK_CFG_SAVE_MANUAL=", (unsigned long)(rc >= 0 ? 1u : 0u));
    } else {
        a7r3_log_hex("SDK_CFG_SAVE_AUTO=", (unsigned long)(rc >= 0 ? 1u : 0u));
    }
    return rc >= 0 ? 0 : -1;
}

int a7r3_config_load_and_apply(void)
{
    int n;
    int is_legacy = 0;
    unsigned i;
    unsigned applied = 0u;

    n = a7r3_shutter_sfx_read_sd_file(CFG_SD_REL_PATH, g_cfg_buf, CFG_BUF_CAP - 1u);
    if (n <= 0) {
        n = a7r3_shutter_sfx_read_sd_file(CFG_LEGACY_DCAL, g_cfg_buf, CFG_BUF_CAP - 1u);
        if (n <= 0) {
            a7r3_log_hex("SDK_CFG_LOAD=", 0UL);
            return -1;
        }
        is_legacy = 1;
    }
    g_cfg_buf[n] = '\0';

    if (parse_cfg_buffer((const char *)g_cfg_buf, n, is_legacy, is_legacy ? 0 : 1) != 0) {
        a7r3_log_hex("SDK_CFG_TRUNC=", 1UL);
        return -1;
    }

    g_cfg_loading = 1;
    a7r3_dsb();

    for (i = 0u; i < CFG_TABLE_COUNT && i < CFG_MAX_ENTRIES; i++) {
        const struct a7r3_cfg_entry *e = &g_cfg_table[i];
        if (!g_has_raw[i])
            continue;
        if (e->is_ready && !e->is_ready())
            continue;
        if (e->type == CFG_TYPE_INT) {
            int val = 0;
            if (!parse_sint(g_raw_vals[i], &val))
                continue;
            val = clamp_int(val, e->min_val, e->max_val);
            e->set_int(val);
            applied++;
        } else {
            e->set_str(g_raw_vals[i]);
            applied++;
        }
    }

    a7r3_dsb();
    g_cfg_loading = 0;
    g_dirty = 0;
    g_req_save_now = 0;
    a7r3_dsb();

    a7r3_log_hex("SDK_CFG_LOAD=", ((unsigned long)is_legacy << 16) | applied);
    return 0;
}

void a7r3_config_tick(void)
{
    unsigned now;

    if (g_cfg_shutting_down)
        return;

    /* Avoid SD I/O contention during active focus bracketing or live sidebar interaction. */
    if (a7r3_focus_bracket_is_running() ||
        a7r3_lut_view_is_open() ||
        a7r3_display_cal_is_view_open()) {
        return;
    }

    if (g_req_save_now) {
        g_req_save_now = 0;
        g_dirty = 0;
        a7r3_dsb();
        (void)execute_save_cfg(1);
        return;
    }

    if (!g_dirty)
        return;

    now = a7r3_now_ms();
    if ((unsigned)(now - g_dirty_ms) >= CFG_DEBOUNCE_MS) {
        g_dirty = 0;
        a7r3_dsb();
        (void)execute_save_cfg(0);
    }
}

void a7r3_config_mark_dirty(void)
{
    if (g_cfg_loading || g_cfg_shutting_down || !g_auto_save)
        return;
    g_dirty_ms = a7r3_now_ms();
    a7r3_dsb();
    g_dirty = 1;
    a7r3_dsb();
}

void a7r3_config_mark_dirty_force(void)
{
    if (g_cfg_loading || g_cfg_shutting_down)
        return;
    g_dirty_ms = a7r3_now_ms();
    a7r3_dsb();
    g_dirty = 1;
    a7r3_dsb();
}

void a7r3_config_request_save_now(void)
{
    if (g_cfg_shutting_down)
        return;
    g_req_save_now = 1;
    a7r3_dsb();
}

int a7r3_config_get_auto_save(void)
{
    return g_auto_save ? 1 : 0;
}

void a7r3_config_set_auto_save(int on)
{
    g_auto_save = on ? 1 : 0;
    if (!g_auto_save)
        g_dirty = 0;
    a7r3_dsb();
}

void a7r3_config_reset(void)
{
    g_auto_save = 1;
    clear_raw_cache();
    a7r3_dsb();
    a7r3_config_mark_dirty();
}

void a7r3_config_shutdown(void)
{
    g_cfg_shutting_down = 1;
    g_dirty = 0;
    g_req_save_now = 0;
    a7r3_dsb();
}
