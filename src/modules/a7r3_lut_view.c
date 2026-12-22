#include "a7r3_lut_view.h"
#include "a7r3_lut_view_font.h"
#include "a7r3_config.h"
#include "a7r3_lut.h"
#include "a7r3_menu_touch.h"
#include "a7r3_display_cal.h"
#include "a7r3_fb.h"
#include "a7r3_draw.h"
#include "a7r3_input.h"
#include "a7r3_sys.h"

/*
 * Live-view 1/4-screen opaque LUT sidebar overlay (168x416 at y=32..448).
 * Leaves 75% of live view unobstructed while exposing LUT selection plus all
 * 6 fine-tuning parameters vertically in one view. Rendered into an offscreen
 * RGBA4444 stage and composited onto flipA/flipB/render by a7r3_fb_panel_*.
 */

#define LV_PANEL_W          168
#define LV_PANEL_H          416
#define LV_PANEL_Y          32
#define LV_SIDE_RIGHT_X     ((int)A7R3_FB_W - LV_PANEL_W)

#define LV_ROW_ENABLE       0
#define LV_ROW_LUT          1
#define LV_ROW_STRENGTH     2
#define LV_ROW_CONTRAST     3
#define LV_ROW_SAT          4
#define LV_ROW_HIGHLIGHT    5
#define LV_ROW_SHADOW       6
#define LV_ROW_FADE         7
#define LV_ROW_COUNT        8

#define LONG_PRESS_MS       450u
#define REP_DELAY_MS        320u
#define REP_INTERVAL_MS     90u

#define NAV_RING_SZ         16u /* power of 2 */

/* RGBA4444 sidebar palette */
#define COL_BG              A7R3_RGBA4444(1, 1, 2, 0xf)
#define COL_HDR_BG          A7R3_RGBA4444(2, 2, 3, 0xf)
#define COL_BORDER          A7R3_RGBA4444(4, 4, 5, 0xf)
#define COL_ROW_BG          A7R3_RGBA4444(2, 2, 3, 0xf)
#define COL_ROW_SEL         A7R3_RGBA4444(3, 3, 4, 0xf)
#define COL_ROW_DIS         A7R3_RGBA4444(1, 1, 2, 0xf)
#define COL_ACCENT          A7R3_RGBA4444(0xf, 0xb, 0x2, 0xf)
#define COL_ACCENT_DIM      A7R3_RGBA4444(7, 5, 1, 0xf)
#define COL_TRACK           A7R3_RGBA4444(4, 4, 5, 0xf)
#define COL_TRACK_DIS       A7R3_RGBA4444(2, 2, 3, 0xf)
#define COL_TICK            A7R3_RGBA4444(8, 8, 9, 0xf)
#define COL_TEXT            A7R3_RGBA4444(0xf, 0xf, 0xf, 0xf)
#define COL_DIM             A7R3_RGBA4444(9, 9, 0xa, 0xf)
#define COL_DIS             A7R3_RGBA4444(5, 5, 6, 0xf)
#define COL_FILL_MUTED      A7R3_RGBA4444(9, 9, 0xa, 0xf)
#define COL_BADGE_OK        A7R3_RGBA4444(0x4, 0xe, 0x8, 0xf)
#define COL_BADGE_WARN      A7R3_RGBA4444(0xf, 0x5, 0x3, 0xf)

static int g_installed;
static int g_ready;
static volatile int g_open;

static int g_shortcut_mode = A7R3_LUTVIEW_SHORTCUT_OFF;
static int g_side = A7R3_LUTVIEW_SIDE_LEFT;
static int g_s1_exit = 1;
static int g_dirty;

/* Active values */
static int g_focus = LV_ROW_LUT;
static int g_cur_lut;
static int g_last_nonzero_lut = 1;
static int g_cur_str;
static int g_cur_con;
static int g_cur_sat;
static int g_cur_hi;
static int g_cur_sh;
static int g_cur_fade;
static int g_cur_prof;
static int g_cur_active;
static unsigned g_last_stat_ms;

/* Snapshot for MENU cancel-restore */
static int g_snap_lut;
static int g_snap_str;
static int g_snap_con;
static int g_snap_sat;
static int g_snap_hi;
static int g_snap_sh;
static int g_snap_fade;

/* Deferred launch from Tab 7 menu */
static struct a7r3_menu_exit_sm g_menu_exit;

/* Physical Fn/MENU hold state */
static volatile int g_hold_down;
static volatile int g_hold_fired;
static volatile unsigned g_hold_start_ms;
static volatile unsigned g_hold_key;
static volatile unsigned g_short_reinject_key;

/* Input SPSC nav ring & held repeat state when sidebar is open */
static volatile unsigned g_nav_ring[NAV_RING_SZ];
static volatile unsigned g_nav_head;
static volatile unsigned g_nav_tail;
static volatile int g_rep_down;
static volatile unsigned g_rep_key;
static volatile unsigned g_rep_next_ms;
static volatile int g_req_confirm_close;
static volatile int g_req_yield_close;
static volatile int g_yield_save_cfg;
static volatile unsigned g_yield_code;

static uint16_t g_stage[LV_PANEL_W * LV_PANEL_H];

static const char *const k_lvl_labels[7] = {
    "-6", "-4", "-2", "0", "+2", "+4", "+6"
};

static const char *const k_fade_labels[10] = {
    "0", "1", "2", "3", "4", "5", "6", "7", "8", "9"
};

static const char *const k_str_labels[20] = {
    "10%", "20%", "30%", "40%", "50%", "60%", "70%", "80%", "90%", "100%",
    "110%", "120%", "130%", "140%", "150%", "160%", "170%", "180%", "190%", "200%"
};

/* Precomputed pixel widths for 148px track (avoids __aeabi_uidiv). */
static const uint8_t k_str_w20[20] = {
    7u, 15u, 22u, 30u, 37u, 44u, 52u, 59u, 67u, 74u,
    81u, 89u, 96u, 104u, 111u, 118u, 126u, 133u, 141u, 148u
};

static const uint8_t k_str_w10[10] = {
    15u, 30u, 44u, 59u, 74u, 89u, 104u, 118u, 133u, 148u
};

static const uint8_t k_fade_w10[10] = {
    0u, 16u, 33u, 49u, 66u, 82u, 99u, 115u, 132u, 148u
};

static const uint8_t k_bip_off[4] = { 0u, 24u, 49u, 74u };

static char *append_str(char *dst, const char *src)
{
    while (*src)
        *dst++ = *src++;
    return dst;
}

static char *append_uint(char *dst, int val)
{
    int tens = 0;
    if (val < 0)
        val = 0;
    while (val >= 10) {
        tens++;
        val -= 10;
    }
    if (tens > 0)
        *dst++ = (char)('0' + tens);
    *dst++ = (char)('0' + val);
    return dst;
}

static int str_len_max(const char *s, int limit)
{
    int n = 0;
    if (!s)
        return 0;
    while (s[n] && n < limit)
        n++;
    return n;
}

static void read_current_lut_state(void)
{
    g_cur_lut  = a7r3_lut_get_selected();
    if (g_cur_lut > 0)
        g_last_nonzero_lut = g_cur_lut;
    g_cur_str  = a7r3_lut_get_strength();
    g_cur_con  = a7r3_lut_get_contrast();
    g_cur_sat  = a7r3_lut_get_sat();
    g_cur_hi   = a7r3_lut_get_highlights();
    g_cur_sh   = a7r3_lut_get_shadows();
    g_cur_fade = a7r3_lut_get_fade();
    (void)a7r3_lut_get_live_status(&g_cur_prof, &g_cur_active);
    g_last_stat_ms = a7r3_now_ms();
}

static void save_lut_snapshot(void)
{
    read_current_lut_state();
    g_snap_lut  = g_cur_lut;
    g_snap_str  = g_cur_str;
    g_snap_con  = g_cur_con;
    g_snap_sat  = g_cur_sat;
    g_snap_hi   = g_cur_hi;
    g_snap_sh   = g_cur_sh;
    g_snap_fade = g_cur_fade;
}

static void restore_lut_snapshot(void)
{
    a7r3_lut_select(g_snap_lut);
    a7r3_lut_set_strength(g_snap_str);
    a7r3_lut_set_contrast(g_snap_con);
    a7r3_lut_set_sat(g_snap_sat);
    a7r3_lut_set_highlights(g_snap_hi);
    a7r3_lut_set_shadows(g_snap_sh);
    a7r3_lut_set_fade(g_snap_fade);
    read_current_lut_state();
}

static void draw_glyph(int x, int y, const struct lv_glyph *g, uint16_t color)
{
    a7r3_draw_alpha4_s(g_stage, LV_PANEL_W, LV_PANEL_W, LV_PANEL_H,
                       x, y, (int)g->w, (int)g->h, g->alpha4, color);
}

static void draw_text_ascii(int x, int y, const char *s, uint16_t color, int scale)
{
    a7r3_draw_text_ascii_s(g_stage, LV_PANEL_W, LV_PANEL_W, LV_PANEL_H,
                           x, y, s, color, scale);
}

static void draw_right_ascii(int right_x, int y, const char *s, uint16_t color, int scale)
{
    int len = str_len_max(s, 32);
    int px_w = (len > 0) ? (len * 6 * scale - scale) : 0;
    draw_text_ascii(right_x - px_w, y, s, color, scale);
}

static void render_header(void)
{
    static const char *const k_prof_names[7] = {
        "CS", "709", "CINE", "SL2", "SL3", "HLG", "PP?"
    };
    int p_idx = (g_cur_prof >= 0 && g_cur_prof < 7) ? g_cur_prof : 6;
    char pill[8];
    char *pp = pill;
    uint16_t pill_col;

    a7r3_draw_fill_rect_s(g_stage, LV_PANEL_W, LV_PANEL_W, LV_PANEL_H,
                          0, 0, LV_PANEL_W, 28, COL_HDR_BG);
    a7r3_draw_fill_rect_s(g_stage, LV_PANEL_W, LV_PANEL_W, LV_PANEL_H,
                          0, 28, LV_PANEL_W, 1, COL_BORDER);

    draw_glyph(10, 4, &LV_GLYPH_TITLE, COL_TEXT);

    pp = append_str(pp, k_prof_names[p_idx]);
    if (g_cur_lut > 0 && !g_cur_active) {
        *pp++ = '!';
        pill_col = COL_BADGE_WARN;
    } else if (g_cur_lut > 0 && g_cur_prof > 0) {
        pill_col = COL_BADGE_OK;
    } else {
        pill_col = COL_DIM;
    }
    *pp = '\0';
    draw_right_ascii(LV_PANEL_W - 10, 10, pill, pill_col, 1);
}

static int sanitize_lut_ascii(const char *src, int idx, char *dst, int cap)
{
    int out = 0;
    int prev_space = 1;
    if (!dst || cap <= 1)
        return 0;
    if (src) {
        while (*src && out < cap - 1) {
            unsigned char c = (unsigned char)*src++;
            if (c == ' ') {
                if (!prev_space) {
                    dst[out++] = ' ';
                    prev_space = 1;
                }
            } else if (c > 0x20u && c <= 0x7eu) {
                dst[out++] = (char)c;
                prev_space = 0;
            }
            /* Skip UTF-8 multi-byte / non-ASCII / control bytes instead of drawing '?' */
        }
    }
    while (out > 0 && dst[out - 1] == ' ')
        out--;
    if (out == 0) {
        char *p = dst;
        if (cap > 6) {
            p = append_str(p, "LUT #");
            p = append_uint(p, idx);
            *p = '\0';
            return (int)(p - dst);
        }
        dst[0] = '\0';
        return 0;
    }
    dst[out] = '\0';
    return out;
}

static void draw_row_box(int rx, int ry, int rw, int rh, uint16_t bg, int sel)
{
    a7r3_draw_fill_rect_s(g_stage, LV_PANEL_W, LV_PANEL_W, LV_PANEL_H,
                          rx, ry, rw, rh, bg);
    if (sel) {
        a7r3_draw_stroke_rect_s(g_stage, LV_PANEL_W, LV_PANEL_W, LV_PANEL_H,
                                rx, ry, rw, rh, 1, COL_ACCENT);
        a7r3_draw_fill_rect_s(g_stage, LV_PANEL_W, LV_PANEL_W, LV_PANEL_H,
                              rx, ry, 3, rh, COL_ACCENT);
    } else {
        a7r3_draw_stroke_rect_s(g_stage, LV_PANEL_W, LV_PANEL_W, LV_PANEL_H,
                                rx, ry, rw, rh, 1, COL_BORDER);
    }
}

static void render_enable_row(void)
{
    const int rx = 6;
    const int ry = 32;
    const int rw = LV_PANEL_W - 12; /* 156 */
    const int rh = 26;
    int on = (g_cur_lut > 0);
    int sel = (g_focus == LV_ROW_ENABLE);
    uint16_t bg = sel ? COL_ROW_SEL : COL_ROW_BG;
    uint16_t label_col = sel ? COL_ACCENT : COL_TEXT;
    uint16_t val_col = on ? COL_BADGE_OK : COL_DIM;

    draw_row_box(rx, ry, rw, rh, bg, sel);
    draw_glyph(rx + 6, ry + 6, &LV_GLYPH_ENABLE, label_col);
    draw_right_ascii(rx + rw - 8, ry + 6, on ? "ON" : "OFF", val_col, 2);
}

static void render_lut_row(void)
{
    const int rx = 6;
    const int ry = 61;
    const int rw = LV_PANEL_W - 12; /* 156 */
    const int rh = 44;
    int sel = (g_focus == LV_ROW_LUT);
    int total = a7r3_lut_count();
    int max_idx = (total > 1) ? (total - 1) : 0;
    uint16_t bg = sel ? COL_ROW_SEL : COL_ROW_BG;
    uint16_t label_col = sel ? COL_ACCENT : COL_TEXT;
    char idx_buf[16];
    char *p = idx_buf;

    draw_row_box(rx, ry, rw, rh, bg, sel);

    draw_glyph(rx + 6, ry + 4, &LV_GLYPH_LUT, label_col);

    *p++ = '<';
    *p++ = ' ';
    if (g_cur_lut <= 0) {
        p = append_str(p, "OFF");
    } else {
        p = append_uint(p, g_cur_lut);
        *p++ = '/';
        p = append_uint(p, max_idx);
    }
    *p++ = ' ';
    *p++ = '>';
    *p = '\0';
    draw_right_ascii(rx + rw - 6, ry + 9, idx_buf, sel ? COL_ACCENT : COL_DIM, 1);

    if (g_cur_lut <= 0) {
        draw_glyph(rx + 6, ry + 24, &LV_GLYPH_LUT_OFF, sel ? COL_TEXT : COL_DIM);
    } else {
        const char *name = a7r3_lut_get_name(g_cur_lut);
        char clean[25];
        int len = sanitize_lut_ascii(name, g_cur_lut, clean, (int)sizeof(clean));
        if (len <= 12) {
            draw_text_ascii(rx + 6, ry + 24, clean, COL_TEXT, 2);
        } else {
            draw_text_ascii(rx + 6, ry + 28, clean, COL_TEXT, 1);
        }
    }
}

static void render_param_row(int row_idx, int ry, const struct lv_glyph *label,
                             const char *val_str, int val, int abi, int mode)
{
    /* mode: 0 = strength, 1 = bipolar (0..6, center=3), 2 = fade (0..9) */
    const int rx = 6;
    const int rw = LV_PANEL_W - 12; /* 156 */
    const int rh = 42;
    const int bar_x = 10;
    const int bar_w = 148;
    const int bar_y = ry + 27;
    const int bar_h = 8;
    int enabled = (g_cur_lut > 0);
    int sel = (enabled && g_focus == row_idx);
    uint16_t bg = !enabled ? COL_ROW_DIS : (sel ? COL_ROW_SEL : COL_ROW_BG);
    uint16_t fg_lbl = !enabled ? COL_DIS : (sel ? COL_ACCENT : COL_TEXT);
    uint16_t fg_val = !enabled ? COL_DIS : (sel ? COL_ACCENT : COL_TEXT);
    uint16_t fill_col = !enabled ? COL_DIS : (sel ? COL_ACCENT : COL_FILL_MUTED);
    uint16_t trk_col = !enabled ? COL_TRACK_DIS : COL_TRACK;

    draw_row_box(rx, ry, rw, rh, bg, sel);

    draw_glyph(10, ry + 4, label, fg_lbl);
    draw_right_ascii(LV_PANEL_W - 10, ry + 5, val_str, fg_val, 2);

    a7r3_draw_fill_rect_s(g_stage, LV_PANEL_W, LV_PANEL_W, LV_PANEL_H,
                          bar_x, bar_y, bar_w, bar_h, trk_col);

    if (mode == 0) {
        int fw;
        if (abi == 1) {
            if (val < 0) val = 0;
            if (val > 9) val = 9;
            fw = (int)k_str_w10[val];
        } else {
            if (val < 0) val = 0;
            if (val > 19) val = 19;
            fw = (int)k_str_w20[val];
            /* Subtle tick at 100% midpoint */
            a7r3_draw_fill_rect_s(g_stage, LV_PANEL_W, LV_PANEL_W, LV_PANEL_H,
                                  bar_x + 74, bar_y - 2, 1, bar_h + 4,
                                  enabled ? COL_TICK : COL_DIS);
        }
        if (fw > 0)
            a7r3_draw_fill_rect_s(g_stage, LV_PANEL_W, LV_PANEL_W, LV_PANEL_H,
                                  bar_x, bar_y, fw, bar_h, fill_col);
    } else if (mode == 1) {
        int cx = bar_x + 74;
        if (val < 0) val = 0;
        if (val > 6) val = 6;
        if (val < 3) {
            int off = (int)k_bip_off[3 - val];
            a7r3_draw_fill_rect_s(g_stage, LV_PANEL_W, LV_PANEL_W, LV_PANEL_H,
                                  cx - off, bar_y, off, bar_h, fill_col);
        } else if (val > 3) {
            int off = (int)k_bip_off[val - 3];
            a7r3_draw_fill_rect_s(g_stage, LV_PANEL_W, LV_PANEL_W, LV_PANEL_H,
                                  cx, bar_y, off, bar_h, fill_col);
        } else {
            a7r3_draw_fill_rect_s(g_stage, LV_PANEL_W, LV_PANEL_W, LV_PANEL_H,
                                  cx - 2, bar_y, 4, bar_h, fill_col);
        }
        a7r3_draw_fill_rect_s(g_stage, LV_PANEL_W, LV_PANEL_W, LV_PANEL_H,
                              cx - 1, bar_y - 2, 2, bar_h + 4,
                              enabled ? COL_TICK : COL_DIS);
    } else {
        int fw;
        if (val < 0) val = 0;
        if (val > 9) val = 9;
        fw = (int)k_fade_w10[val];
        if (fw > 0)
            a7r3_draw_fill_rect_s(g_stage, LV_PANEL_W, LV_PANEL_W, LV_PANEL_H,
                                  bar_x, bar_y, fw, bar_h, fill_col);
    }
}

static void render_and_present(void)
{
    int abi = a7r3_lut_get_abi();
    int str_idx = g_cur_str;
    int con_idx = g_cur_con;
    int sat_idx = g_cur_sat;
    int hi_idx  = g_cur_hi;
    int sh_idx  = g_cur_sh;
    int fad_idx = g_cur_fade;
    int px_x;

    if (str_idx < 0) str_idx = 0;
    if (abi == 1 && str_idx > 9) str_idx = 9;
    if (str_idx > 19) str_idx = 19;
    if (con_idx < 0) con_idx = 0;
    if (con_idx > 6) con_idx = 6;
    if (sat_idx < 0) sat_idx = 0;
    if (sat_idx > 6) sat_idx = 6;
    if (hi_idx < 0) hi_idx = 0;
    if (hi_idx > 6) hi_idx = 6;
    if (sh_idx < 0) sh_idx = 0;
    if (sh_idx > 6) sh_idx = 6;
    if (fad_idx < 0) fad_idx = 0;
    if (fad_idx > 9) fad_idx = 9;

    if (g_cur_lut <= 0 && g_focus > LV_ROW_LUT)
        g_focus = LV_ROW_LUT;

    a7r3_draw_fill_rect_s(g_stage, LV_PANEL_W, LV_PANEL_W, LV_PANEL_H,
                          0, 0, LV_PANEL_W, LV_PANEL_H, COL_BG);

    render_header();
    render_enable_row();
    render_lut_row();

    render_param_row(LV_ROW_STRENGTH,  108, &LV_GLYPH_STRENGTH,  k_str_labels[str_idx],  str_idx, abi, 0);
    render_param_row(LV_ROW_CONTRAST,  153, &LV_GLYPH_CONTRAST,  k_lvl_labels[con_idx],  con_idx, abi, 1);
    render_param_row(LV_ROW_SAT,       198, &LV_GLYPH_SAT,       k_lvl_labels[sat_idx],  sat_idx, abi, 1);
    render_param_row(LV_ROW_HIGHLIGHT, 243, &LV_GLYPH_HIGHLIGHT, k_lvl_labels[hi_idx],   hi_idx,  abi, 1);
    render_param_row(LV_ROW_SHADOW,    288, &LV_GLYPH_SHADOW,    k_lvl_labels[sh_idx],   sh_idx,  abi, 1);
    render_param_row(LV_ROW_FADE,      333, &LV_GLYPH_FADE,      k_fade_labels[fad_idx], fad_idx, abi, 2);

    /* Footer hint */
    a7r3_draw_fill_rect_s(g_stage, LV_PANEL_W, LV_PANEL_W, LV_PANEL_H,
                          0, 384, LV_PANEL_W, 1, COL_BORDER);
    draw_glyph((LV_PANEL_W - (int)LV_GLYPH_HINT.w) >> 1, 392, &LV_GLYPH_HINT, COL_DIM);

    /* Outer border & live-view side gold accent edge */
    a7r3_draw_stroke_rect_s(g_stage, LV_PANEL_W, LV_PANEL_W, LV_PANEL_H,
                            0, 0, LV_PANEL_W, LV_PANEL_H, 1, COL_BORDER);
    if (g_side == A7R3_LUTVIEW_SIDE_RIGHT) {
        a7r3_draw_fill_rect_s(g_stage, LV_PANEL_W, LV_PANEL_W, LV_PANEL_H,
                              0, 0, 2, LV_PANEL_H, COL_ACCENT_DIM);
        px_x = LV_SIDE_RIGHT_X;
    } else {
        a7r3_draw_fill_rect_s(g_stage, LV_PANEL_W, LV_PANEL_W, LV_PANEL_H,
                              LV_PANEL_W - 2, 0, 2, LV_PANEL_H, COL_ACCENT_DIM);
        px_x = 0;
    }

    a7r3_fb_panel_set(px_x, LV_PANEL_Y, LV_PANEL_W, LV_PANEL_H, g_stage);
}

static void open_panel(void)
{
    if (!g_ready || g_open || !a7r3_lut_is_ready() || a7r3_display_cal_is_view_open() ||
        a7r3_fb_panel_is_active())
        return;

    save_lut_snapshot();
    g_focus = LV_ROW_LUT;
    g_nav_head = g_nav_tail;
    g_rep_down = 0;
    g_rep_key = 0u;
    g_req_confirm_close = 0;
    g_req_yield_close = 0;
    g_yield_code = 0u;
    g_dirty = 0;
    g_open = 1;
    a7r3_dsb();

    render_and_present();
    a7r3_log_hex("SDK_LUTVIEW_OPEN=", (unsigned long)g_cur_lut);
}

static void close_panel(int commit)
{
    if (g_req_yield_close) {
        unsigned yc = g_yield_code;
        int save = g_yield_save_cfg;
        g_req_yield_close = 0;
        g_yield_code = 0u;
        a7r3_dsb();
        if (save)
            a7r3_config_mark_dirty();
        a7r3_log_hex("SDK_LUTVIEW_YIELD=", (unsigned long)yc);
    }

    if (!g_open)
        return;

    if (!commit) {
        restore_lut_snapshot();
        a7r3_log_hex("SDK_LUTVIEW_CANCEL=", (unsigned long)g_snap_lut);
    } else {
        a7r3_config_mark_dirty();
        a7r3_log_hex("SDK_LUTVIEW_OK=", (unsigned long)g_cur_lut);
    }

    g_open = 0;
    g_rep_down = 0;
    g_rep_key = 0u;
    g_req_confirm_close = 0;
    g_req_yield_close = 0;
    g_yield_code = 0u;
    g_dirty = 0;
    g_nav_head = g_nav_tail;
    a7r3_dsb();

    a7r3_fb_panel_hide();
}

static void adjust_focused(int delta)
{
    int total, abi, max_str, nv;

    switch (g_focus) {
    case LV_ROW_ENABLE:
        (void)delta;
        if (g_cur_lut > 0) {
            g_last_nonzero_lut = g_cur_lut;
            a7r3_lut_select(0);
        } else {
            total = a7r3_lut_count();
            if (total <= 1)
                return;
            nv = g_last_nonzero_lut;
            if (nv < 1 || nv >= total)
                nv = 1;
            a7r3_lut_select(nv);
        }
        read_current_lut_state();
        g_dirty = 1;
        break;

    case LV_ROW_LUT:
        total = a7r3_lut_count();
        if (total <= 1)
            return;
        nv = g_cur_lut + delta;
        if (nv < 0)
            nv = total - 1;
        else if (nv >= total)
            nv = 0;
        a7r3_lut_select(nv);
        read_current_lut_state();
        g_dirty = 1;
        break;

    case LV_ROW_STRENGTH:
        if (g_cur_lut <= 0)
            return;
        abi = a7r3_lut_get_abi();
        max_str = (abi == 1) ? 9 : 19;
        nv = g_cur_str + delta;
        if (nv < 0) nv = 0;
        if (nv > max_str) nv = max_str;
        if (nv != g_cur_str) {
            a7r3_lut_set_strength(nv);
            g_cur_str = a7r3_lut_get_strength();
            g_dirty = 1;
        }
        break;

    case LV_ROW_CONTRAST:
        if (g_cur_lut <= 0)
            return;
        nv = g_cur_con + delta;
        if (nv < 0) nv = 0;
        if (nv > 6) nv = 6;
        if (nv != g_cur_con) {
            a7r3_lut_set_contrast(nv);
            g_cur_con = a7r3_lut_get_contrast();
            g_dirty = 1;
        }
        break;

    case LV_ROW_SAT:
        if (g_cur_lut <= 0)
            return;
        nv = g_cur_sat + delta;
        if (nv < 0) nv = 0;
        if (nv > 6) nv = 6;
        if (nv != g_cur_sat) {
            a7r3_lut_set_sat(nv);
            g_cur_sat = a7r3_lut_get_sat();
            g_dirty = 1;
        }
        break;

    case LV_ROW_HIGHLIGHT:
        if (g_cur_lut <= 0)
            return;
        nv = g_cur_hi + delta;
        if (nv < 0) nv = 0;
        if (nv > 6) nv = 6;
        if (nv != g_cur_hi) {
            a7r3_lut_set_highlights(nv);
            g_cur_hi = a7r3_lut_get_highlights();
            g_dirty = 1;
        }
        break;

    case LV_ROW_SHADOW:
        if (g_cur_lut <= 0)
            return;
        nv = g_cur_sh + delta;
        if (nv < 0) nv = 0;
        if (nv > 6) nv = 6;
        if (nv != g_cur_sh) {
            a7r3_lut_set_shadows(nv);
            g_cur_sh = a7r3_lut_get_shadows();
            g_dirty = 1;
        }
        break;

    case LV_ROW_FADE:
        if (g_cur_lut <= 0)
            return;
        nv = g_cur_fade + delta;
        if (nv < 0) nv = 0;
        if (nv > 9) nv = 9;
        if (nv != g_cur_fade) {
            a7r3_lut_set_fade(nv);
            g_cur_fade = a7r3_lut_get_fade();
            g_dirty = 1;
        }
        break;

    default:
        break;
    }
}

static void handle_nav_key(unsigned code)
{
    if (g_req_yield_close) {
        unsigned yc = g_yield_code;
        int save = g_yield_save_cfg;
        g_req_yield_close = 0;
        g_yield_code = 0u;
        a7r3_dsb();
        if (save)
            a7r3_config_mark_dirty();
        a7r3_log_hex("SDK_LUTVIEW_YIELD=", (unsigned long)yc);
    }

    if (!g_open)
        return;

    switch (code) {
    case A7R3_KEY_UP:
        if (g_cur_lut > 0) {
            g_focus = (g_focus <= 0) ? (LV_ROW_COUNT - 1) : (g_focus - 1);
        } else {
            g_focus = (g_focus == LV_ROW_ENABLE) ? LV_ROW_LUT : LV_ROW_ENABLE;
        }
        g_dirty = 1;
        break;

    case A7R3_KEY_DOWN:
        if (g_cur_lut > 0) {
            g_focus = (g_focus + 1 >= LV_ROW_COUNT) ? 0 : (g_focus + 1);
        } else {
            g_focus = (g_focus == LV_ROW_ENABLE) ? LV_ROW_LUT : LV_ROW_ENABLE;
        }
        g_dirty = 1;
        break;

    case A7R3_KEY_LEFT:
        adjust_focused(-1);
        break;

    case A7R3_KEY_RIGHT:
        adjust_focused(1);
        break;

    case A7R3_KEY_ENTER:
        close_panel(1);
        break;

    case A7R3_KEY_MENU:
        close_panel(0);
        break;

    default:
        break;
    }
}

/* =========================================================================
 * OSAL Input Callback (runs on Sony input thread; keep non-blocking!)
 * ========================================================================= */

static void push_nav_key(unsigned code)
{
    unsigned head = g_nav_head;
    unsigned next = (head + 1u) & (NAV_RING_SZ - 1u);
    if (next == g_nav_tail)
        return;
    g_nav_ring[head] = code;
    a7r3_dsb();
    g_nav_head = next;
    a7r3_dsb();
}

static int lutview_shortcut_cb(unsigned code, unsigned status)
{
    if (!g_ready)
        return 0;

    if (g_open) {
        /* Swallow release of the shortcut key that triggered open */
        if (g_hold_down && code == g_hold_key && status == 0u) {
            g_hold_down = 0;
            g_hold_fired = 0;
            a7r3_dsb();
            return 1;
        }

        if (code == A7R3_KEY_S1 || code == A7R3_KEY_REMOTE_S1 ||
            code == A7R3_KEY_S2 || code == A7R3_KEY_REMOTE_S2) {
            if (status == 1u && g_s1_exit) {
                g_yield_code = code;
                a7r3_lut_view_force_close(1);
            }
            return 0; /* always pass shutter press/release through to Sony */
        }

        if (code == A7R3_KEY_UP || code == A7R3_KEY_DOWN ||
            code == A7R3_KEY_LEFT || code == A7R3_KEY_RIGHT ||
            code == A7R3_KEY_ENTER || code == A7R3_KEY_MENU) {
            if (status == 1u) {
                push_nav_key(code);
                if (code != A7R3_KEY_ENTER && code != A7R3_KEY_MENU) {
                    unsigned now = a7r3_now_ms();
                    g_rep_key = code;
                    g_rep_next_ms = now + REP_DELAY_MS;
                    a7r3_dsb();
                    g_rep_down = 1;
                    a7r3_dsb();
                }
            } else if (status == 0u && code == g_rep_key) {
                g_rep_down = 0;
                g_rep_key = 0u;
                a7r3_dsb();
            }
            return 1;
        }

        if (a7r3_input_is_passive_sensor(code) ||
            code == A7R3_KEY_EV_DIAL1 || code == A7R3_KEY_EV_DIAL2)
            return 0;

        /* Auto-yield immediately on EVF/LCD switch, power off, mode dial, playback, etc. */
        g_yield_code = code;
        a7r3_lut_view_force_close(1);
        return 0;
    }

    if (!a7r3_lut_is_ready() || a7r3_display_cal_is_view_open() || a7r3_menu_touch_menu_open() ||
        a7r3_fb_panel_is_active())
        return 0;

    if (!a7r3_input_match_shortcut(g_shortcut_mode, code))
        return 0;

    if (status == 1u) {
        if (!g_hold_down) {
            g_hold_start_ms = a7r3_now_ms();
            g_hold_fired = 0;
            g_hold_key = code;
            a7r3_dsb();
            g_hold_down = 1;
            a7r3_dsb();
        }
        return 1;
    }

    if (status == 0u && g_hold_down && code == g_hold_key) {
        g_hold_down = 0;
        a7r3_dsb();
        if (!g_hold_fired) {
            g_short_reinject_key = g_hold_key;
            a7r3_dsb();
        }
        return 1;
    }

    return 0;
}

/* =========================================================================
 * Public Lifecycle & Settings API
 * ========================================================================= */

int a7r3_lut_view_install(void)
{
    if (g_installed)
        return 0;
    g_installed = 1;
    g_ready = 0;
    g_open = 0;
    g_focus = LV_ROW_LUT;
    a7r3_menu_exit_cancel(&g_menu_exit);
    g_hold_down = 0;
    g_hold_fired = 0;
    g_short_reinject_key = 0u;
    g_nav_head = 0u;
    g_nav_tail = 0u;
    g_rep_down = 0;
    g_rep_key = 0u;
    g_req_confirm_close = 0;
    g_req_yield_close = 0;
    g_yield_code = 0u;

    if (a7r3_fb_open() < 0)
        a7r3_log_str("SDK_LUTVIEW_FB_WARN=1\n");
    if (a7r3_fb_install_ioctl_hook() < 0) {
        a7r3_log_str("SDK_LUTVIEW_READY=0 (ioctl)\n");
        return -1;
    }

    a7r3_input_set_shortcut_cb(lutview_shortcut_cb);
    g_ready = 1;
    a7r3_log_hex("SDK_LUTVIEW_READY=", 1UL);
    return 0;
}

void a7r3_lut_view_remove(void)
{
    if (!g_installed)
        return;

    a7r3_input_set_shortcut_cb(NULL);
    g_shortcut_mode = A7R3_LUTVIEW_SHORTCUT_OFF;
    g_hold_down = 0;
    g_hold_fired = 0;
    g_short_reinject_key = 0u;
    a7r3_menu_exit_cancel(&g_menu_exit);

    if (g_open) {
        g_open = 0;
        a7r3_fb_panel_hide();
        a7r3_nanosleep_ms(60u);
    }

    g_ready = 0;
    g_rep_down = 0;
    g_rep_key = 0u;
    g_req_confirm_close = 0;
    g_req_yield_close = 0;
    g_yield_code = 0u;
    g_focus = LV_ROW_LUT;
    a7r3_dsb();
    g_installed = 0;
    a7r3_log_str("SDK_LUTVIEW_REMOVED=1\n");
}

int a7r3_lut_view_is_ready(void)
{
    return g_ready;
}

int a7r3_lut_view_is_open(void)
{
    return g_open;
}

void a7r3_lut_view_request_open_from_menu(void)
{
    if (!g_ready || !a7r3_lut_is_ready() || g_open || a7r3_display_cal_is_view_open() ||
        a7r3_fb_panel_is_active())
        return;
    a7r3_menu_exit_begin(&g_menu_exit);
}

void a7r3_lut_view_force_close(int save_cfg)
{
    a7r3_menu_exit_cancel(&g_menu_exit);
    g_hold_down = 0;
    g_hold_fired = 0;
    if (!g_open)
        return;
    g_open = 0;
    g_rep_down = 0;
    g_rep_key = 0u;
    g_dirty = 0;
    g_req_confirm_close = 0;
    g_nav_head = g_nav_tail;
    g_yield_save_cfg = save_cfg ? 1 : 0;
    a7r3_dsb();
    g_req_yield_close = 1;
    a7r3_dsb();
    a7r3_fb_panel_drop();
}

int a7r3_lut_view_get_shortcut(void)
{
    return g_shortcut_mode;
}

void a7r3_lut_view_set_shortcut(int mode)
{
    if (mode < 0 || mode >= A7R3_LUTVIEW_SHORTCUT_COUNT)
        mode = A7R3_LUTVIEW_SHORTCUT_OFF;
    g_shortcut_mode = mode;
    g_hold_down = 0;
    g_hold_fired = 0;
    a7r3_dsb();
    a7r3_log_hex("SDK_LUTVIEW_KEY=", (unsigned long)mode);
}

int a7r3_lut_view_get_side(void)
{
    return g_side;
}

void a7r3_lut_view_set_side(int side)
{
    if (side < 0 || side >= A7R3_LUTVIEW_SIDE_COUNT)
        side = A7R3_LUTVIEW_SIDE_LEFT;
    g_side = side;
    if (g_open)
        g_dirty = 1;
    a7r3_dsb();
    a7r3_log_hex("SDK_LUTVIEW_SIDE=", (unsigned long)side);
}

int a7r3_lut_view_get_s1_exit(void)
{
    return g_s1_exit;
}

void a7r3_lut_view_set_s1_exit(int enable)
{
    g_s1_exit = enable ? 1 : 0;
    a7r3_dsb();
    a7r3_log_hex("SDK_LUTVIEW_S1EXIT=", (unsigned long)g_s1_exit);
}

void a7r3_lut_view_reset(void)
{
    a7r3_lut_view_set_shortcut(A7R3_LUTVIEW_SHORTCUT_OFF);
    a7r3_lut_view_set_side(A7R3_LUTVIEW_SIDE_LEFT);
    a7r3_lut_view_set_s1_exit(1);
}

void a7r3_lut_view_tick(void)
{
    unsigned now;
    int budget = 16;

    if (!g_ready)
        return;

    a7r3_fb_panel_pump();
    now = a7r3_now_ms();

    if (g_short_reinject_key != 0u) {
        unsigned k = g_short_reinject_key;
        g_short_reinject_key = 0u;
        a7r3_dsb();
        (void)a7r3_input_send_key_click_passthrough(k, 20u);
    }

    if (!g_open && g_hold_down && !g_hold_fired &&
        (unsigned)(now - g_hold_start_ms) >= LONG_PRESS_MS) {
        g_hold_fired = 1;
        a7r3_dsb();
        open_panel();
        return;
    }

    if (a7r3_menu_exit_step(&g_menu_exit, now)) {
        open_panel();
        return;
    }

    if (g_req_yield_close) {
        unsigned yc = g_yield_code;
        int save = g_yield_save_cfg;
        g_req_yield_close = 0;
        g_yield_code = 0u;
        a7r3_dsb();
        if (save)
            a7r3_config_mark_dirty();
        a7r3_log_hex("SDK_LUTVIEW_YIELD=", (unsigned long)yc);
    }

    if (!g_open)
        return;

    if (g_req_confirm_close) {
        g_req_confirm_close = 0;
        a7r3_dsb();
        close_panel(1);
        return;
    }

    while (g_open && budget > 0 && g_nav_tail != g_nav_head) {
        unsigned tail = g_nav_tail;
        unsigned code = g_nav_ring[tail];
        a7r3_dsb();
        g_nav_tail = (tail + 1u) & (NAV_RING_SZ - 1u);
        a7r3_dsb();
        handle_nav_key(code);
        budget--;
    }

    if (g_open && g_rep_down && (int)(now - g_rep_next_ms) >= 0) {
        unsigned rk = g_rep_key;
        g_rep_next_ms = now + REP_INTERVAL_MS;
        a7r3_dsb();
        handle_nav_key(rk);
    }

    if (g_open && (unsigned)(now - g_last_stat_ms) >= 250u) {
        int np = g_cur_prof, na = g_cur_active;
        g_last_stat_ms = now;
        if (a7r3_lut_get_live_status(&np, &na) >= 0 &&
            (np != g_cur_prof || na != g_cur_active)) {
            g_cur_prof = np;
            g_cur_active = na;
            g_dirty = 1;
        }
    }

    if (g_open && g_dirty) {
        g_dirty = 0;
        render_and_present();
    }
}
