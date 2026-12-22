#include "a7r3_display_cal.h"
#include "a7r3_display_cal_font.h"
#include "a7r3_config.h"
#include "a7r3_lut_view.h"
#include "a7r3_menu_touch.h"
#include "a7r3_fb.h"
#include "a7r3_draw.h"
#include "a7r3_input.h"
#include "a7r3_sys.h"

/* CXD90045 VPH output 3x3 CCM MMIO (shared between Rear LCD & OLED EVF, av-cam.bin 0x47ae34) */
#define VPH_CCM_PAGE_PA     0xF3445000UL
#define VPH_CCM_OFF         0x300u
#define VPH_MAP_BYTES       4096u
#define VPH_MAP_SHARED      1

/* Active display device in RTOS RAM (av-cam.bin 0x7a0982 / VA 0x64399A8C) */
#define VPH_DEV_PAGE_PA     0x04399000UL
#define VPH_DEV_OFF         0xA8Cu

#define VPH_SNAP_PATH       "/tmp_bt/vph_lcd_stock.bin"
#define VPH_SNAP_MAGIC      0x56504832u /* "VPH2" */

/* Sidebar geometry & timing */
#define DC_PANEL_W          168
#define DC_PANEL_H          416
#define DC_PANEL_Y          32
#define DC_SIDE_RIGHT_X     ((int)A7R3_FB_W - DC_PANEL_W)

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
#define COL_ACCENT          A7R3_RGBA4444(0xf, 0xb, 0x2, 0xf)
#define COL_ACCENT_DIM      A7R3_RGBA4444(7, 5, 1, 0xf)
#define COL_ORIG_BADGE      A7R3_RGBA4444(4, 0xd, 0xf, 0xf)
#define COL_TRACK           A7R3_RGBA4444(4, 4, 5, 0xf)
#define COL_TICK            A7R3_RGBA4444(8, 8, 9, 0xf)
#define COL_TEXT            A7R3_RGBA4444(0xf, 0xf, 0xf, 0xf)
#define COL_DIM             A7R3_RGBA4444(9, 9, 0xa, 0xf)
#define COL_FILL_MUTED      A7R3_RGBA4444(9, 9, 0xa, 0xf)

/* Relative 3x3 correction matrices (Q2.9, 512 = 1.0) composed onto A7R3 factory LCD CCM */
static const int16_t g_rel_ccm[4][9] = {
    /* 1: 轻度去绿 */
    { 522,  -6,  -4,   -4, 492,  -2,   -4,  -6, 520 },
    /* 2: 暖白偏移 */
    { 532,   0,   0,    0, 504,   0,    0,   0, 480 },
    /* 3: 冷白偏移 */
    { 492,   0,   0,    0, 504,   0,    0,   0, 536 },
    /* 4: 轻度增艳 (row sums = 512 so neutral grays stay neutral) */
    { 548, -26, -10,  -12, 536, -12,  -10, -26, 548 },
};

/* Precomputed Q2.9 cos/sin for hue degrees -10..+10 (index = deg + 10) */
static const int16_t k_hue_cos[21] = {
    504, 506, 507, 508, 509, 510, 511, 511, 512, 512,
    512,
    512, 512, 511, 511, 510, 509, 508, 507, 506, 504
};

static const int16_t k_hue_sin[21] = {
    -89, -80, -71, -62, -54, -45, -36, -27, -18,  -9,
      0,
      9,  18,  27,  36,  45,  54,  62,  71,  80,  89
};

/* Precomputed half-bar pixel offsets for steps 0..10 on 148px track */
static const uint8_t k_bip10_off[11] = {
    0u, 7u, 15u, 22u, 30u, 37u, 44u, 52u, 59u, 67u, 74u
};

static int g_dcal_installed;
static int g_dcal_ready;
static volatile int g_preset;
static int g_params[A7R3_DCAL_PARAM_COUNT];
static volatile int g_compare_stock;
static int g_stock_saved;
static uint32_t g_stock_regs[6];
static uint32_t g_want_regs[6];
static uint32_t g_rearm_cnt;
static volatile unsigned g_dcal_lock;
static long g_dev_mmap_err;
static uint32_t g_last_dev = 0xFFFFFFFFu;

/* Live sidebar UI state */
static volatile int g_view_open;
static int g_shortcut_mode = A7R3_DCAL_SHORTCUT_OFF;
static int g_side = A7R3_DCAL_SIDE_LEFT;
static int g_s1_exit = 1;
static int g_view_focus;
static int g_view_dirty;
static int g_snap_preset;
static int g_snap_params[A7R3_DCAL_PARAM_COUNT];
static struct a7r3_menu_exit_sm g_menu_exit;
static volatile int g_hold_down;
static volatile int g_hold_fired;
static volatile unsigned g_hold_start_ms;
static volatile unsigned g_hold_key;
static volatile unsigned g_short_reinject_key;
static volatile int g_req_s1_close;
static volatile int g_req_yield_close;
static volatile int g_yield_save_cfg;
static volatile unsigned g_yield_code;
static volatile unsigned g_nav_ring[NAV_RING_SZ];
static volatile unsigned g_nav_head;
static volatile unsigned g_nav_tail;
static volatile int g_rep_down;
static volatile unsigned g_rep_key;
static volatile unsigned g_rep_next_ms;

static uint16_t g_stage[DC_PANEL_W * DC_PANEL_H];

static int is_lcd_dev(uint32_t dev)
{
    /* 0 = default/USB/LCD standby, 1..2 = Rear LCD active; 3..4 = OLED EVF, 0xFFFFFFFF = error */
    return (dev <= 2u);
}

static int clamp_int(int v, int lo, int hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static int32_t round_shift9(int32_t acc)
{
    return (acc >= 0) ? ((acc + 256) >> 9) : -((-acc + 256) >> 9);
}

static void dcal_lock_acquire(void)
{
    while (__sync_lock_test_and_set(&g_dcal_lock, 1u) != 0u)
        a7r3_nanosleep_ms(1u);
}

static void dcal_lock_release(void)
{
    __sync_lock_release(&g_dcal_lock);
}

static int open_dev_mem(void)
{
    int fd = a7r3_open("/dev/mem", A7R3_O_RDWR_SYNC, 0);
    if (fd < 0)
        fd = a7r3_open("/dev/mem", A7R3_O_RDWR, 0);
    return fd;
}

static volatile uint32_t *map_vph_regs(int fd, void **out_map)
{
    void *m = a7r3_mmap2(NULL, VPH_MAP_BYTES,
                         A7R3_PROT_READ | A7R3_PROT_WRITE,
                         VPH_MAP_SHARED, fd,
                         VPH_CCM_PAGE_PA >> 12);
    if (!m)
        return NULL;
    *out_map = m;
    return (volatile uint32_t *)((uint8_t *)m + VPH_CCM_OFF);
}

static uint32_t read_disp_dev(int fd)
{
    long mr = a7r3_sys4(A7R3_SYS_MMAP2, 0, VPH_MAP_BYTES,
                        A7R3_PROT_READ, VPH_MAP_SHARED, fd,
                        VPH_DEV_PAGE_PA >> 12);
    uint32_t dev;

    if (mr < 0 && mr > -4096) {
        g_dev_mmap_err = -mr;
        return 0xFFFFFFFFu;
    }
    g_dev_mmap_err = 0;
    dev = *(const volatile uint32_t *)((const uint8_t *)(uintptr_t)mr + VPH_DEV_OFF);
    a7r3_munmap((void *)(uintptr_t)mr, VPH_MAP_BYTES);
    return dev;
}

static int is_dead_bus(const volatile uint32_t *reg)
{
    return (reg[0] == 0xFFFFFFFFu && reg[5] == 0xFFFFFFFFu);
}

static int16_t unpack_s11(uint32_t u)
{
    u &= 0x7FFu;
    if (u & 0x400u)
        return (int16_t)((int32_t)u - 0x800);
    return (int16_t)u;
}

static void extract_stock_matrix(const uint32_t regs[6], int16_t out[9])
{
    if ((regs[5] & 1u) == 0u) {
        out[0] = 512; out[1] = 0;   out[2] = 0;
        out[3] = 0;   out[4] = 512; out[5] = 0;
        out[6] = 0;   out[7] = 0;   out[8] = 512;
        return;
    }
    out[0] = unpack_s11(regs[0] >> 16);
    out[1] = unpack_s11(regs[0]);
    out[2] = unpack_s11(regs[1] >> 16);
    out[3] = unpack_s11(regs[1]);
    out[4] = unpack_s11(regs[2] >> 16);
    out[5] = unpack_s11(regs[2]);
    out[6] = unpack_s11(regs[3] >> 16);
    out[7] = unpack_s11(regs[3]);
    out[8] = unpack_s11(regs[4]);
}

static void compose_ccm(const int16_t rel[9], const int16_t stk[9], int16_t out[9])
{
    int r, c;

    for (r = 0; r < 3; r++) {
        for (c = 0; c < 3; c++) {
            int32_t acc = (int32_t)rel[r * 3 + 0] * (int32_t)stk[0 * 3 + c] +
                          (int32_t)rel[r * 3 + 1] * (int32_t)stk[1 * 3 + c] +
                          (int32_t)rel[r * 3 + 2] * (int32_t)stk[2 * 3 + c];
            out[r * 3 + c] = (int16_t)clamp_int((int)round_shift9(acc), -1024, 1023);
        }
    }
}

static void fix_row_sum_512(int16_t m[9])
{
    int r;
    for (r = 0; r < 3; r++) {
        int sum = (int)m[r * 3 + 0] + (int)m[r * 3 + 1] + (int)m[r * 3 + 2];
        m[r * 3 + r] = (int16_t)((int)m[r * 3 + r] + (512 - sum));
    }
}

static void build_manual_rel_ccm(int16_t out[9])
{
    static const int16_t lum[3] = { 109, 366, 37 };
    static const int16_t bmat[9] = {
         403, -366,  -37,
        -109,  146,  -37,
        -109, -366,  475
    };
    static const int16_t cmat[9] = {
        -109, -366,  475,
          73,   72, -145,
        -403,  366,   37
    };
    int temp  = clamp_int(g_params[A7R3_DCAL_PARAM_TEMP],  A7R3_DCAL_SLIDER_MIN, A7R3_DCAL_SLIDER_MAX);
    int tint  = clamp_int(g_params[A7R3_DCAL_PARAM_TINT],  A7R3_DCAL_SLIDER_MIN, A7R3_DCAL_SLIDER_MAX);
    int sat   = clamp_int(g_params[A7R3_DCAL_PARAM_SAT],   A7R3_DCAL_SLIDER_MIN, A7R3_DCAL_SLIDER_MAX);
    int hue   = clamp_int(g_params[A7R3_DCAL_PARAM_HUE],   A7R3_DCAL_SLIDER_MIN, A7R3_DCAL_SLIDER_MAX);
    int rgain = clamp_int(g_params[A7R3_DCAL_PARAM_RGAIN], A7R3_DCAL_SLIDER_MIN, A7R3_DCAL_SLIDER_MAX);
    int ggain = clamp_int(g_params[A7R3_DCAL_PARAM_GGAIN], A7R3_DCAL_SLIDER_MIN, A7R3_DCAL_SLIDER_MAX);
    int bgain = clamp_int(g_params[A7R3_DCAL_PARAM_BGAIN], A7R3_DCAL_SLIDER_MIN, A7R3_DCAL_SLIDER_MAX);
    int16_t m_sat[9], m_hue[9], m_wb[9], tmp[9];
    int32_t s = 512 + 20 * sat;
    int32_t om = -20 * sat;
    int32_t cs = k_hue_cos[hue + 10];
    int32_t sn = k_hue_sin[hue + 10];
    int r, c;

    /* 1. Luminance-preserving saturation */
    for (r = 0; r < 3; r++) {
        for (c = 0; c < 3; c++) {
            int32_t v = round_shift9(om * (int32_t)lum[c]);
            if (r == c)
                v += s;
            m_sat[r * 3 + c] = (int16_t)v;
        }
    }
    fix_row_sum_512(m_sat);

    /* 2. Luminance-preserving hue rotation */
    for (r = 0; r < 3; r++) {
        for (c = 0; c < 3; c++) {
            int idx = r * 3 + c;
            int32_t v = (int32_t)lum[c] +
                        round_shift9(cs * (int32_t)bmat[idx]) +
                        round_shift9(sn * (int32_t)cmat[idx]);
            m_hue[idx] = (int16_t)v;
        }
    }
    fix_row_sum_512(m_hue);

    /* 3. White-balance & per-channel gain diagonal */
    for (r = 0; r < 9; r++)
        m_wb[r] = 0;
    m_wb[0] = (int16_t)clamp_int(512 + 4 * temp + 2 * tint + 4 * rgain, 320, 720);
    m_wb[4] = (int16_t)clamp_int(512 - 4 * tint + 4 * ggain,            320, 720);
    m_wb[8] = (int16_t)clamp_int(512 - 5 * temp + 2 * tint + 4 * bgain, 320, 720);

    compose_ccm(m_hue, m_sat, tmp);
    compose_ccm(m_wb, tmp, out);
}

static uint32_t pack_pair_11(uint32_t orig, int16_t hi11, int16_t lo11)
{
    uint32_t keep = orig & ~((0x7FFu << 16) | 0x7FFu);
    return keep | (((uint32_t)((uint16_t)hi11 & 0x7FFu)) << 16) |
           ((uint32_t)((uint16_t)lo11 & 0x7FFu));
}

static uint32_t pack_lo_11(uint32_t orig, int16_t lo11)
{
    return (orig & ~0x7FFu) | ((uint32_t)((uint16_t)lo11 & 0x7FFu));
}

static void build_want_regs(int preset)
{
    int16_t m_stk[9];
    int16_t m_man[9];
    int16_t m_out[9];
    const int16_t *rel;

    if (preset <= A7R3_DCAL_PRESET_STOCK || preset >= A7R3_DCAL_PRESET_COUNT)
        return;

    extract_stock_matrix(g_stock_regs, m_stk);
    if (preset == A7R3_DCAL_PRESET_CUSTOM) {
        build_manual_rel_ccm(m_man);
        rel = m_man;
    } else {
        rel = g_rel_ccm[preset - 1];
    }
    compose_ccm(rel, m_stk, m_out);

    g_want_regs[0] = pack_pair_11(g_stock_regs[0], m_out[0], m_out[1]);
    g_want_regs[1] = pack_pair_11(g_stock_regs[1], m_out[2], m_out[3]);
    g_want_regs[2] = pack_pair_11(g_stock_regs[2], m_out[4], m_out[5]);
    g_want_regs[3] = pack_pair_11(g_stock_regs[3], m_out[6], m_out[7]);
    g_want_regs[4] = pack_lo_11(g_stock_regs[4], m_out[8]);
    g_want_regs[5] = (g_stock_regs[5] & ~1u) | 1u;
}

static int load_stock_snap(void)
{
    uint32_t rec[7];
    int fd = a7r3_open(VPH_SNAP_PATH, A7R3_O_RDONLY, 0);
    long r;
    int i;

    if (fd < 0)
        return 0;
    r = a7r3_read(fd, rec, sizeof(rec));
    a7r3_close(fd);
    if (r != (long)sizeof(rec) || rec[0] != VPH_SNAP_MAGIC)
        return 0;
    for (i = 0; i < 6; i++)
        g_stock_regs[i] = rec[i + 1];
    g_stock_saved = 1;
    return 1;
}

static void save_stock_snap(void)
{
    uint32_t rec[7];
    int fd;
    int i;

    rec[0] = VPH_SNAP_MAGIC;
    for (i = 0; i < 6; i++)
        rec[i + 1] = g_stock_regs[i];
    fd = a7r3_open(VPH_SNAP_PATH, A7R3_O_WRONLY | A7R3_O_CREAT | A7R3_O_TRUNC, 0644);
    if (fd >= 0) {
        (void)a7r3_write(fd, rec, sizeof(rec));
        a7r3_close(fd);
    }
}

static void log_stock_regs_once(void)
{
    static const char *const tags[6] = {
        "SDK_DCAL_STK0=", "SDK_DCAL_STK1=", "SDK_DCAL_STK2=",
        "SDK_DCAL_STK3=", "SDK_DCAL_STK4=", "SDK_DCAL_STK5="
    };
    int i;
    for (i = 0; i < 6; i++)
        a7r3_log_hex(tags[i], (unsigned long)g_stock_regs[i]);
}

/* Caller must verify is_lcd_dev(dev) and !is_dead_bus(reg). */
static void capture_lcd_stock_locked(const volatile uint32_t *reg)
{
    int i;

    if (g_stock_saved)
        return;
    if (!load_stock_snap()) {
        for (i = 0; i < 6; i++)
            g_stock_regs[i] = reg[i];
        g_stock_saved = 1;
        save_stock_snap();
    }
    log_stock_regs_once();
}

static int apply_current_locked(void)
{
    int fd;
    uint32_t dev;
    void *m = NULL;
    volatile uint32_t *reg;
    int i;
    int eff_preset = g_compare_stock ? A7R3_DCAL_PRESET_STOCK : g_preset;

    fd = open_dev_mem();
    if (fd < 0)
        return -1;

    dev = read_disp_dev(fd);
    if (!is_lcd_dev(dev)) {
        /* Never overwrite VPH CCM while OLED EVF (or mmap error) is active */
        a7r3_close(fd);
        return 0;
    }

    reg = map_vph_regs(fd, &m);
    if (!reg) {
        a7r3_close(fd);
        return -2;
    }

    if (is_dead_bus(reg)) {
        a7r3_munmap(m, VPH_MAP_BYTES);
        a7r3_close(fd);
        return -3;
    }

    if (!g_stock_saved)
        capture_lcd_stock_locked(reg);

    if (eff_preset <= A7R3_DCAL_PRESET_STOCK) {
        if (g_stock_saved) {
            for (i = 0; i < 6; i++)
                reg[i] = g_stock_regs[i];
            a7r3_dsb();
        }
    } else {
        build_want_regs(eff_preset);
        for (i = 0; i < 6; i++)
            reg[i] = g_want_regs[i];
        a7r3_dsb();
    }

    a7r3_munmap(m, VPH_MAP_BYTES);
    a7r3_close(fd);
    return 0;
}

/* =========================================================================
 * 1/4-Screen Live Calibration Sidebar (168x416 @ Left x=0 / Right x=472)
 * ========================================================================= */

static const struct dc_glyph *const k_row_glyphs[A7R3_DCAL_PARAM_COUNT] = {
    &DC_GLYPH_TEMP,
    &DC_GLYPH_TINT,
    &DC_GLYPH_SAT,
    &DC_GLYPH_HUE,
    &DC_GLYPH_RGAIN,
    &DC_GLYPH_GGAIN,
    &DC_GLYPH_BGAIN,
};

static const char *const k_lvl21_labels[A7R3_DCAL_SLIDER_STEPS] = {
    "-10", "-9", "-8", "-7", "-6", "-5", "-4", "-3", "-2", "-1",
    "0",
    "+1", "+2", "+3", "+4", "+5", "+6", "+7", "+8", "+9", "+10"
};

static int str_len_max(const char *s, int limit)
{
    int n = 0;
    if (!s)
        return 0;
    while (s[n] && n < limit)
        n++;
    return n;
}

static void draw_glyph(int x, int y, const struct dc_glyph *g, uint16_t color)
{
    a7r3_draw_alpha4_s(g_stage, DC_PANEL_W, DC_PANEL_W, DC_PANEL_H,
                       x, y, (int)g->w, (int)g->h, g->alpha4, color);
}

static void draw_right_ascii(int right_x, int y, const char *s, uint16_t color, int scale)
{
    int len = str_len_max(s, 32);
    int px_w = (len > 0) ? (len * 6 * scale - scale) : 0;
    a7r3_draw_text_ascii_s(g_stage, DC_PANEL_W, DC_PANEL_W, DC_PANEL_H,
                           right_x - px_w, y, s, color, scale);
}

static void render_and_present(void)
{
    int i, px_x;
    const char *badge;
    uint16_t badge_col;

    a7r3_draw_fill_rect_s(g_stage, DC_PANEL_W, DC_PANEL_W, DC_PANEL_H,
                          0, 0, DC_PANEL_W, DC_PANEL_H, COL_BG);

    /* Header */
    a7r3_draw_fill_rect_s(g_stage, DC_PANEL_W, DC_PANEL_W, DC_PANEL_H,
                          0, 0, DC_PANEL_W, 30, COL_HDR_BG);
    a7r3_draw_fill_rect_s(g_stage, DC_PANEL_W, DC_PANEL_W, DC_PANEL_H,
                          0, 30, DC_PANEL_W, 1, COL_BORDER);
    draw_glyph(10, 5, &DC_GLYPH_TITLE, COL_TEXT);

    if (g_compare_stock) {
        badge = "ORIG";
        badge_col = COL_ORIG_BADGE;
    } else if (g_preset == A7R3_DCAL_PRESET_CUSTOM) {
        badge = "CUSTOM";
        badge_col = COL_ACCENT;
    } else if (g_preset == A7R3_DCAL_PRESET_STOCK) {
        badge = "STOCK";
        badge_col = COL_DIM;
    } else {
        badge = "PRESET";
        badge_col = COL_ACCENT;
    }
    draw_right_ascii(DC_PANEL_W - 10, 11, badge, badge_col, 1);

    /* 7 manual parameters vertically */
    for (i = 0; i < A7R3_DCAL_PARAM_COUNT; i++) {
        const int rx = 6;
        const int rw = DC_PANEL_W - 12; /* 156 */
        const int rh = 46;
        const int ry = 34 + i * 50;
        const int bar_x = 10;
        const int bar_w = 148;
        const int bar_y = ry + 30;
        const int bar_h = 8;
        const int cx = bar_x + 74;
        int sel = (g_view_focus == i);
        int val = clamp_int(g_params[i], A7R3_DCAL_SLIDER_MIN, A7R3_DCAL_SLIDER_MAX);
        uint16_t bg = sel ? COL_ROW_SEL : COL_ROW_BG;
        uint16_t fg = sel ? COL_ACCENT : COL_TEXT;
        uint16_t fill_col = sel ? COL_ACCENT : COL_FILL_MUTED;

        a7r3_draw_fill_rect_s(g_stage, DC_PANEL_W, DC_PANEL_W, DC_PANEL_H,
                              rx, ry, rw, rh, bg);
        if (sel) {
            a7r3_draw_stroke_rect_s(g_stage, DC_PANEL_W, DC_PANEL_W, DC_PANEL_H,
                                    rx, ry, rw, rh, 1, COL_ACCENT);
            a7r3_draw_fill_rect_s(g_stage, DC_PANEL_W, DC_PANEL_W, DC_PANEL_H,
                                  rx, ry, 3, rh, COL_ACCENT);
        } else {
            a7r3_draw_stroke_rect_s(g_stage, DC_PANEL_W, DC_PANEL_W, DC_PANEL_H,
                                    rx, ry, rw, rh, 1, COL_BORDER);
        }

        draw_glyph(10, ry + 5, k_row_glyphs[i], fg);
        draw_right_ascii(DC_PANEL_W - 10, ry + 6, k_lvl21_labels[val + 10], fg, 2);

        a7r3_draw_fill_rect_s(g_stage, DC_PANEL_W, DC_PANEL_W, DC_PANEL_H,
                              bar_x, bar_y, bar_w, bar_h, COL_TRACK);
        if (val < 0) {
            int off = (int)k_bip10_off[-val];
            a7r3_draw_fill_rect_s(g_stage, DC_PANEL_W, DC_PANEL_W, DC_PANEL_H,
                                  cx - off, bar_y, off, bar_h, fill_col);
        } else if (val > 0) {
            int off = (int)k_bip10_off[val];
            a7r3_draw_fill_rect_s(g_stage, DC_PANEL_W, DC_PANEL_W, DC_PANEL_H,
                                  cx, bar_y, off, bar_h, fill_col);
        } else {
            a7r3_draw_fill_rect_s(g_stage, DC_PANEL_W, DC_PANEL_W, DC_PANEL_H,
                                  cx - 2, bar_y, 4, bar_h, fill_col);
        }
        a7r3_draw_fill_rect_s(g_stage, DC_PANEL_W, DC_PANEL_W, DC_PANEL_H,
                              cx - 1, bar_y - 2, 2, bar_h + 4, COL_TICK);
    }

    /* Footer hint */
    a7r3_draw_fill_rect_s(g_stage, DC_PANEL_W, DC_PANEL_W, DC_PANEL_H,
                          0, 389, DC_PANEL_W, 1, COL_BORDER);
    draw_glyph((DC_PANEL_W - (int)DC_GLYPH_HINT.w) >> 1, 396, &DC_GLYPH_HINT, COL_DIM);

    /* Outer border & live-view side gold accent edge */
    a7r3_draw_stroke_rect_s(g_stage, DC_PANEL_W, DC_PANEL_W, DC_PANEL_H,
                            0, 0, DC_PANEL_W, DC_PANEL_H, 1, COL_BORDER);
    if (g_side == A7R3_DCAL_SIDE_RIGHT) {
        a7r3_draw_fill_rect_s(g_stage, DC_PANEL_W, DC_PANEL_W, DC_PANEL_H,
                              0, 0, 2, DC_PANEL_H, COL_ACCENT_DIM);
        px_x = DC_SIDE_RIGHT_X;
    } else {
        a7r3_draw_fill_rect_s(g_stage, DC_PANEL_W, DC_PANEL_W, DC_PANEL_H,
                              DC_PANEL_W - 2, 0, 2, DC_PANEL_H, COL_ACCENT_DIM);
        px_x = 0;
    }

    a7r3_fb_panel_set(px_x, DC_PANEL_Y, DC_PANEL_W, DC_PANEL_H, g_stage);
}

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

static int dcal_panel_cb(unsigned code, unsigned status)
{
    if (!g_dcal_ready)
        return 0;

    if (g_view_open) {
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
                a7r3_display_cal_view_force_close(1);
            }
            return 0; /* always pass shutter press/release through to Sony */
        }

        if (code == A7R3_KEY_UP || code == A7R3_KEY_DOWN ||
            code == A7R3_KEY_LEFT || code == A7R3_KEY_RIGHT ||
            code == A7R3_KEY_ENTER || code == A7R3_KEY_MENU ||
            code == A7R3_KEY_FN) {
            if (status == 1u) {
                push_nav_key(code);
                if (code == A7R3_KEY_UP || code == A7R3_KEY_DOWN ||
                    code == A7R3_KEY_LEFT || code == A7R3_KEY_RIGHT) {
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
        a7r3_display_cal_view_force_close(1);
        return 0;
    }

    if (a7r3_lut_view_is_open() || a7r3_menu_touch_menu_open() || a7r3_fb_panel_is_active())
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

static void open_view(void)
{
    int i;

    if (!g_dcal_ready || g_view_open || a7r3_lut_view_is_open() ||
        a7r3_fb_panel_is_active())
        return;

    dcal_lock_acquire();
    g_snap_preset = g_preset;
    for (i = 0; i < A7R3_DCAL_PARAM_COUNT; i++)
        g_snap_params[i] = g_params[i];
    g_compare_stock = 0;
    dcal_lock_release();

    g_view_focus = 0;
    g_nav_head = g_nav_tail;
    g_rep_down = 0;
    g_rep_key = 0u;
    g_req_s1_close = 0;
    g_req_yield_close = 0;
    g_yield_code = 0u;
    g_view_dirty = 0;
    g_view_open = 1;
    a7r3_dsb();

    render_and_present();
    a7r3_log_hex("SDK_DCAL_VIEW_OPEN=", (unsigned long)g_preset);
}

static void close_view(int commit)
{
    int i;

    if (g_req_yield_close) {
        unsigned yc = g_yield_code;
        int save = g_yield_save_cfg;
        g_req_yield_close = 0;
        g_yield_code = 0u;
        a7r3_dsb();
        if (g_compare_stock) {
            dcal_lock_acquire();
            g_compare_stock = 0;
            (void)apply_current_locked();
            dcal_lock_release();
        }
        if (save)
            a7r3_config_mark_dirty();
        a7r3_log_hex("SDK_DCAL_VIEW_YIELD=", (unsigned long)yc);
    }

    if (!g_view_open)
        return;

    g_view_open = 0;
    g_rep_down = 0;
    g_rep_key = 0u;
    g_req_s1_close = 0;
    g_req_yield_close = 0;
    g_yield_code = 0u;
    g_view_dirty = 0;
    g_nav_head = g_nav_tail;
    a7r3_dsb();

    a7r3_fb_panel_hide();

    dcal_lock_acquire();
    g_compare_stock = 0;
    if (!commit) {
        g_preset = g_snap_preset;
        for (i = 0; i < A7R3_DCAL_PARAM_COUNT; i++)
            g_params[i] = g_snap_params[i];
    }
    (void)apply_current_locked();
    dcal_lock_release();

    if (commit)
        a7r3_config_mark_dirty();

    a7r3_log_hex(commit ? "SDK_DCAL_VIEW_OK=" : "SDK_DCAL_VIEW_CANCEL=",
                 (unsigned long)g_preset);
}

static void handle_view_key(unsigned code)
{
    int nv;

    if (g_req_yield_close) {
        unsigned yc = g_yield_code;
        int save = g_yield_save_cfg;
        g_req_yield_close = 0;
        g_yield_code = 0u;
        a7r3_dsb();
        if (g_compare_stock) {
            dcal_lock_acquire();
            g_compare_stock = 0;
            (void)apply_current_locked();
            dcal_lock_release();
        }
        if (save)
            a7r3_config_mark_dirty();
        a7r3_log_hex("SDK_DCAL_VIEW_YIELD=", (unsigned long)yc);
    }

    if (!g_view_open)
        return;

    switch (code) {
    case A7R3_KEY_UP:
        g_view_focus = (g_view_focus <= 0) ? (A7R3_DCAL_PARAM_COUNT - 1) : (g_view_focus - 1);
        g_view_dirty = 1;
        break;

    case A7R3_KEY_DOWN:
        g_view_focus = (g_view_focus + 1 >= A7R3_DCAL_PARAM_COUNT) ? 0 : (g_view_focus + 1);
        g_view_dirty = 1;
        break;

    case A7R3_KEY_LEFT:
    case A7R3_KEY_RIGHT:
        nv = g_params[g_view_focus] + (code == A7R3_KEY_RIGHT ? 1 : -1);
        nv = clamp_int(nv, A7R3_DCAL_SLIDER_MIN, A7R3_DCAL_SLIDER_MAX);
        if (nv != g_params[g_view_focus] ||
            g_preset != A7R3_DCAL_PRESET_CUSTOM || g_compare_stock) {
            a7r3_display_cal_set_param(g_view_focus, nv);
            g_view_dirty = 1;
        }
        break;

    case A7R3_KEY_FN:
        dcal_lock_acquire();
        g_compare_stock = g_compare_stock ? 0 : 1;
        (void)apply_current_locked();
        dcal_lock_release();
        g_view_dirty = 1;
        break;

    case A7R3_KEY_ENTER:
        close_view(1);
        break;

    case A7R3_KEY_MENU:
        close_view(0);
        break;

    default:
        break;
    }
}

/* =========================================================================
 * Public API
 * ========================================================================= */

int a7r3_display_cal_install(void)
{
    int fd, i;
    uint32_t dev;
    void *m = NULL;
    volatile uint32_t *reg;

    if (g_dcal_installed)
        return g_dcal_ready ? 0 : -1;

    g_dcal_installed = 1;
    g_dcal_ready = 0;
    g_preset = A7R3_DCAL_PRESET_STOCK;
    g_compare_stock = 0;
    g_view_open = 0;
    a7r3_menu_exit_cancel(&g_menu_exit);
    g_hold_down = 0;
    g_hold_fired = 0;
    g_short_reinject_key = 0u;
    g_req_s1_close = 0;
    g_req_yield_close = 0;
    g_yield_code = 0u;
    g_rep_down = 0;
    g_rep_key = 0u;
    g_nav_head = 0u;
    g_nav_tail = 0u;
    g_rearm_cnt = 0u;
    for (i = 0; i < A7R3_DCAL_PARAM_COUNT; i++)
        g_params[i] = 0;

    dcal_lock_acquire();
    fd = open_dev_mem();
    if (fd < 0) {
        dcal_lock_release();
        a7r3_log_str("SDK_DCAL_READY=0 (devmem)\n");
        return -1;
    }

    reg = map_vph_regs(fd, &m);
    if (!reg) {
        a7r3_close(fd);
        dcal_lock_release();
        a7r3_log_str("SDK_DCAL_READY=0 (mmap)\n");
        return -1;
    }

    if (is_dead_bus(reg)) {
        a7r3_munmap(m, VPH_MAP_BYTES);
        a7r3_close(fd);
        dcal_lock_release();
        a7r3_log_str("SDK_DCAL_READY=0 (deadbus)\n");
        return -1;
    }

    dev = read_disp_dev(fd);
    g_last_dev = dev;
    a7r3_log_hex("SDK_DCAL_DEV=", (unsigned long)dev);
    if (g_dev_mmap_err)
        a7r3_log_hex("SDK_DCAL_DEV_ERR=", (unsigned long)g_dev_mmap_err);

    /* Load previous LCD snapshot if present, or capture now only if Rear LCD is active */
    if (!load_stock_snap()) {
        if (is_lcd_dev(dev))
            capture_lcd_stock_locked(reg);
    } else {
        log_stock_regs_once();
    }

    a7r3_munmap(m, VPH_MAP_BYTES);
    a7r3_close(fd);
    g_dcal_ready = 1;
    dcal_lock_release();

    a7r3_input_set_panel_cb(dcal_panel_cb);

    a7r3_log_hex("SDK_DCAL_READY=", 1UL);
    return 0;
}

void a7r3_display_cal_remove(void)
{
    int i;

    if (!g_dcal_installed)
        return;

    a7r3_input_set_panel_cb(NULL);
    a7r3_menu_exit_cancel(&g_menu_exit);
    g_hold_down = 0;
    g_hold_fired = 0;
    g_short_reinject_key = 0u;
    g_req_s1_close = 0;
    g_req_yield_close = 0;
    g_yield_code = 0u;
    g_rep_down = 0;
    g_rep_key = 0u;
    if (g_view_open) {
        g_view_open = 0;
        a7r3_fb_panel_hide();
        a7r3_nanosleep_ms(60u);
    }

    dcal_lock_acquire();
    g_compare_stock = 0;
    if (g_dcal_ready && g_preset != A7R3_DCAL_PRESET_STOCK && g_stock_saved) {
        g_preset = A7R3_DCAL_PRESET_STOCK;
        (void)apply_current_locked();
    }
    g_preset = A7R3_DCAL_PRESET_STOCK;
    for (i = 0; i < A7R3_DCAL_PARAM_COUNT; i++)
        g_params[i] = 0;
    g_dcal_ready = 0;
    g_dcal_installed = 0;
    dcal_lock_release();

    a7r3_log_str("SDK_DCAL_REMOVED=1\n");
}

int a7r3_display_cal_is_ready(void)
{
    return g_dcal_ready;
}

int a7r3_display_cal_get_preset(void)
{
    return g_preset;
}

void a7r3_display_cal_set_preset(int preset)
{
    int rc;

    if (!g_dcal_ready)
        return;
    preset = clamp_int(preset, 0, A7R3_DCAL_PRESET_COUNT - 1);

    dcal_lock_acquire();
    g_compare_stock = 0;
    g_preset = preset;
    rc = apply_current_locked();
    dcal_lock_release();

    if (rc == 0)
        a7r3_log_hex("SDK_DCAL_SET=", (unsigned long)g_preset);
    else
        a7r3_log_hex("SDK_DCAL_ERR=", (unsigned long)(-rc));
}

int a7r3_display_cal_get_param(int param)
{
    if (param < 0 || param >= A7R3_DCAL_PARAM_COUNT)
        return 0;
    return g_params[param];
}

void a7r3_display_cal_set_param(int param, int val)
{
    int rc;

    if (!g_dcal_ready || param < 0 || param >= A7R3_DCAL_PARAM_COUNT)
        return;
    val = clamp_int(val, A7R3_DCAL_SLIDER_MIN, A7R3_DCAL_SLIDER_MAX);

    dcal_lock_acquire();
    g_params[param] = val;
    g_compare_stock = 0;
    g_preset = A7R3_DCAL_PRESET_CUSTOM;
    rc = apply_current_locked();
    dcal_lock_release();

    if (rc != 0)
        a7r3_log_hex("SDK_DCAL_PERR=", (unsigned long)(-rc));
}

void a7r3_display_cal_set_param_noapply(int param, int val)
{
    if (!g_dcal_ready || param < 0 || param >= A7R3_DCAL_PARAM_COUNT)
        return;
    val = clamp_int(val, A7R3_DCAL_SLIDER_MIN, A7R3_DCAL_SLIDER_MAX);

    dcal_lock_acquire();
    g_params[param] = val;
    dcal_lock_release();
}

int a7r3_display_cal_get_shortcut(void)
{
    return g_shortcut_mode;
}

void a7r3_display_cal_set_shortcut(int mode)
{
    if (mode < 0 || mode >= A7R3_DCAL_SHORTCUT_COUNT)
        mode = A7R3_DCAL_SHORTCUT_OFF;
    g_shortcut_mode = mode;
    g_hold_down = 0;
    g_hold_fired = 0;
    a7r3_dsb();
    a7r3_log_hex("SDK_DCAL_KEY=", (unsigned long)mode);
}

int a7r3_display_cal_get_side(void)
{
    return g_side;
}

void a7r3_display_cal_set_side(int side)
{
    if (side < 0 || side >= A7R3_DCAL_SIDE_COUNT)
        side = A7R3_DCAL_SIDE_LEFT;
    g_side = side;
    if (g_view_open)
        g_view_dirty = 1;
    a7r3_dsb();
    a7r3_log_hex("SDK_DCAL_SIDE=", (unsigned long)side);
}

int a7r3_display_cal_get_s1_exit(void)
{
    return g_s1_exit;
}

void a7r3_display_cal_set_s1_exit(int enable)
{
    g_s1_exit = enable ? 1 : 0;
    a7r3_dsb();
    a7r3_log_hex("SDK_DCAL_S1EXIT=", (unsigned long)g_s1_exit);
}

void a7r3_display_cal_request_open_from_menu(void)
{
    if (!g_dcal_ready || g_view_open || a7r3_lut_view_is_open() ||
        a7r3_fb_panel_is_active())
        return;
    a7r3_menu_exit_begin(&g_menu_exit);
}

void a7r3_display_cal_view_force_close(int save_cfg)
{
    a7r3_menu_exit_cancel(&g_menu_exit);
    g_hold_down = 0;
    g_hold_fired = 0;
    if (!g_view_open)
        return;
    g_view_open = 0;
    g_rep_down = 0;
    g_rep_key = 0u;
    g_view_dirty = 0;
    g_req_s1_close = 0;
    g_nav_head = g_nav_tail;
    g_yield_save_cfg = save_cfg ? 1 : 0;
    a7r3_dsb();
    g_req_yield_close = 1;
    a7r3_dsb();
    a7r3_fb_panel_drop();
}

void a7r3_display_cal_request_save_sd(void)
{
    a7r3_config_request_save_now();
}

int a7r3_display_cal_is_view_open(void)
{
    return g_view_open;
}

void a7r3_display_cal_reset(void)
{
    int i;

    if (!g_dcal_ready)
        return;

    dcal_lock_acquire();
    for (i = 0; i < A7R3_DCAL_PARAM_COUNT; i++)
        g_params[i] = 0;
    g_compare_stock = 0;
    g_preset = A7R3_DCAL_PRESET_STOCK;
    (void)apply_current_locked();
    dcal_lock_release();

    a7r3_log_hex("SDK_DCAL_SET=", 0UL);
}

void a7r3_display_cal_tick(void)
{
    int fd;
    uint32_t dev;
    void *m = NULL;
    volatile uint32_t *reg;
    int i;

    if (!g_dcal_ready || g_preset <= A7R3_DCAL_PRESET_STOCK || g_compare_stock)
        return;
    if (__sync_lock_test_and_set(&g_dcal_lock, 1u) != 0u)
        return;

    if (g_dcal_ready && g_preset > A7R3_DCAL_PRESET_STOCK && !g_compare_stock) {
        fd = open_dev_mem();
        if (fd >= 0) {
            dev = read_disp_dev(fd);
            if (dev != g_last_dev) {
                g_last_dev = dev;
                a7r3_log_hex("SDK_DCAL_DEV_CHG=", (unsigned long)dev);
            }
            if (is_lcd_dev(dev)) {
                reg = map_vph_regs(fd, &m);
                if (reg) {
                    if (!is_dead_bus(reg)) {
                        if (!g_stock_saved) {
                            capture_lcd_stock_locked(reg);
                            build_want_regs(g_preset);
                        }
                        if (g_stock_saved &&
                            (reg[0] != g_want_regs[0] || reg[2] != g_want_regs[2] ||
                             reg[4] != g_want_regs[4] || (reg[5] & 1u) != 1u)) {
                            for (i = 0; i < 6; i++)
                                reg[i] = g_want_regs[i];
                            a7r3_dsb();
                            g_rearm_cnt++;
                        }
                    }
                    a7r3_munmap(m, VPH_MAP_BYTES);
                }
            }
            a7r3_close(fd);
        }
    }

    __sync_lock_release(&g_dcal_lock);
}

void a7r3_display_cal_view_tick(void)
{
    unsigned now;
    int budget = 16;

    if (!g_dcal_ready)
        return;

    now = a7r3_now_ms();

    if (g_short_reinject_key != 0u) {
        unsigned k = g_short_reinject_key;
        g_short_reinject_key = 0u;
        a7r3_dsb();
        (void)a7r3_input_send_key_click_passthrough(k, 20u);
    }

    if (!g_view_open && g_hold_down && !g_hold_fired &&
        (unsigned)(now - g_hold_start_ms) >= LONG_PRESS_MS) {
        g_hold_fired = 1;
        a7r3_dsb();
        open_view();
        return;
    }

    if (a7r3_menu_exit_step(&g_menu_exit, now)) {
        open_view();
        return;
    }

    if (g_req_yield_close) {
        unsigned yc = g_yield_code;
        int save = g_yield_save_cfg;
        g_req_yield_close = 0;
        g_yield_code = 0u;
        a7r3_dsb();
        if (g_compare_stock) {
            dcal_lock_acquire();
            g_compare_stock = 0;
            (void)apply_current_locked();
            dcal_lock_release();
        }
        if (save)
            a7r3_config_mark_dirty();
        a7r3_log_hex("SDK_DCAL_VIEW_YIELD=", (unsigned long)yc);
    }

    if (!g_view_open)
        return;

    if (g_req_s1_close) {
        g_req_s1_close = 0;
        a7r3_dsb();
        close_view(1);
        return;
    }

    while (g_view_open && budget > 0 && g_nav_tail != g_nav_head) {
        unsigned tail = g_nav_tail;
        unsigned code = g_nav_ring[tail];
        a7r3_dsb();
        g_nav_tail = (tail + 1u) & (NAV_RING_SZ - 1u);
        a7r3_dsb();
        handle_view_key(code);
        budget--;
    }

    if (g_view_open && g_rep_down && (int)(now - g_rep_next_ms) >= 0) {
        unsigned rk = g_rep_key;
        g_rep_next_ms = now + REP_INTERVAL_MS;
        a7r3_dsb();
        handle_view_key(rk);
    }

    if (g_view_open && g_view_dirty) {
        g_view_dirty = 0;
        render_and_present();
    }
}
