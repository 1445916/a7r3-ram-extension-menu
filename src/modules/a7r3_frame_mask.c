#include "a7r3_frame_mask.h"
#include "a7r3_sys.h"

/* Verified A7R3 v3.10 viewUnified2.so vtable / function offsets (Thumb) */
#define VU2_GRID_VT_DTOR1      0x0089ba30UL
#define VU2_GRID_VT_DTOR0      0x0089ba34UL
#define VU2_GRID_VT_UPDATE     0x0089bb70UL
#define VU2_GRID_DTOR1_REAL    0x0048c3d1UL
#define VU2_GRID_DTOR0_REAL    0x0048c41dUL
#define VU2_GRID_UPDATE_REAL   0x0052db39UL
#define VU2_GRID_UPDATE_IMPL   0x0052d8c1UL
#define VU2_GRID_HAS_DIRTY     0x0052dae1UL
#define VU2_PAS_GRID_SET_SIZE  0x00544c85UL
#define VU2_IS_MOVIE_REC_REAL  0x002e09ffUL /* Thumb: WrapperSettingUtil::isMovieRecording(self, view) */
#define VU2_PLT_PLIST_CTOR     0x001584e8UL /* ARM PLT: ParamList::ParamList(unsigned int) */
#define VU2_PLT_GET_MODEL_INFO 0x001592a8UL /* ARM PLT: CmnViewModelIfWrapper::getModelInfo */
#define VU2_PLT_PLIST_DTOR     0x00157df4UL /* ARM PLT: ParamList::~ParamList() */
#define VU2_PLIST_FIND         0x0015ca35UL /* Thumb: ParamList::find(ParamList *, unsigned int) */
#define VU2_PLT_MODEL_ID_INST  0x001545c0UL /* ARM PLT: CmnModelAndTreeId::getInstance() */
#define VU2_PLT_GET_MOVIE_MODEL 0x0015868cUL /* ARM PLT: CmnModelAndTreeId::getCurrentMovieModelId(void *) */

#define REC_POLL_INTERVAL_MS   80u
#define REC_BORDER_PX          8

/* Verified A7R3 v3.10 libObj.so function offsets (Thumb) */
#define OBJ_GET_EVENT_ID       0x00400989UL
#define OBJ_SET_DISP_STATE     0x00400c43UL
#define OBJ_LINES_DRAW         0x0040919dUL
#define OBJ_LINES_SET_NUM      0x00409325UL
#define OBJ_SPRITE_SET_COLOR   0x005e1b65UL

/* Object member offsets (verified from viewUnified2.so & libObj.so disassembly) */
#define ACT_GRID_OFF_PAS_GRID  0x1bcU
#define ACT_GRID_OFF_DISABLED  0x7d0U
#define PAS_GRID_OFF_DISPSTATE 0x15cU
#define PAS_GRID_OFF_GW        0x1c8U
#define PAS_GRID_OFF_GH        0x1ccU
#define PAS_GRID_OFF_LINES     0x1d4U
#define PAS_GRID_OFF_GX        0x5f4U
#define PAS_GRID_OFF_GY        0x5f8U
#define GEN_LINES_OFF_SPRITE   0x15cU
#define GEN_LINES_OFF_LINENUM  0x1ecU

#define F32_640                0x44200000u
#define F32_480                0x43f00000u
#define GRID_SLOTS             4

struct stella_ccolor {
    uint8_t r;
    uint8_t g;
    uint8_t b;
    uint8_t a;
};

struct mask_rect {
    int x;
    int y;
    int w;
    int h;
};

struct grid_slot {
    void *w;
    int applied_ratio;
    int applied_style;
    int applied_rec;
    uint8_t base_act_disp;
    uint8_t base_disp;
    uint8_t base_lines;
};

typedef int (*is_movie_rec_fn)(void *self, void *view);
typedef void (*plist_ctor_fn)(void *plist, unsigned int cap);
typedef void (*plist_dtor_fn)(void *plist);
typedef int (*get_model_info_fn)(const char *topic, int prop_id, void *out_plist,
                                 const void *in_plist);
typedef const void *(*plist_find_fn)(void *plist, unsigned int key);
typedef void *(*model_id_inst_fn)(void);
typedef const char *(*get_movie_model_fn)(void *inst);

typedef void *(*grid_dtor_fn)(void *self);
typedef void (*grid_update_fn)(void *act_grid);
typedef int (*grid_has_dirty_fn)(void *act_grid);
typedef void (*pas_grid_set_size_fn)(void *pas_grid, uint32_t w_f32, uint32_t h_f32);
typedef unsigned (*get_event_id_fn)(const void *w);
typedef void (*set_disp_state_fn)(void *w, int visible);
typedef void (*lines_draw_fn)(void *lines, unsigned idx,
                              uint32_t x_f32, uint32_t y_f32,
                              uint32_t w_f32, uint32_t h_f32);
typedef void (*lines_set_num_fn)(void *lines, unsigned n);
typedef void (*sprite_set_color_fn)(void *sprite, unsigned idx,
                                    const struct stella_ccolor *c);

static int g_fm_installed;
static int g_rec_frame_ready;
static int g_m00b_ready;
static int g_last_m00b_st;
static volatile int g_mask_ratio;
static volatile int g_mask_style;
static volatile int g_rec_frame_en;
static volatile int g_rec_active;
static unsigned g_last_rec_poll_ms;
static struct grid_slot g_slots[GRID_SLOTS];
static uint32_t g_last_logged_sig;
static is_movie_rec_fn g_is_movie_rec;
static plist_ctor_fn g_plist_ctor;
static plist_dtor_fn g_plist_dtor;
static get_model_info_fn g_get_model_info;
static plist_find_fn g_plist_find;
static model_id_inst_fn g_model_id_inst;
static get_movie_model_fn g_get_movie_model;

static volatile unsigned long *g_vt_dtor1;
static volatile unsigned long *g_vt_dtor0;
static volatile unsigned long *g_vt_update;

static unsigned long g_orig_dtor1;
static unsigned long g_orig_dtor0;
static unsigned long g_orig_update;

static grid_dtor_fn g_real_dtor1;
static grid_dtor_fn g_real_dtor0;
static grid_update_fn g_real_grid_update;
static grid_update_fn g_grid_update_impl;
static grid_has_dirty_fn g_has_dirty_event;
static pas_grid_set_size_fn g_pas_grid_set_size;
static get_event_id_fn g_get_event_id;
static set_disp_state_fn g_set_disp_state;
static lines_draw_fn g_lines_draw;
static lines_set_num_fn g_lines_set_num;
static sprite_set_color_fn g_sprite_set_color;

static uint32_t i32_to_f32(int v)
{
    uint32_t uv, rem;
    unsigned e = 0u;

    if (v <= 0)
        return 0u;
    uv = (uint32_t)v;
    while ((uv >> (e + 1u)) != 0u)
        e++;
    rem = uv - (1u << e);
    if (e <= 23u)
        return ((127u + e) << 23) | (rem << (23u - e));
    return ((127u + e) << 23) | (rem >> (e - 23u));
}

static int f32_to_i32(uint32_t bits)
{
    int exp;
    uint32_t mant;

    if ((bits & 0x80000000u) != 0u)
        return 0;
    exp = (int)((bits >> 23) & 0xffu) - 127;
    if (exp < 0 || exp > 12)
        return 0;
    mant = (bits & 0x7fffffu) | 0x800000u;
    if (exp <= 23)
        return (int)(mant >> (23 - exp));
    return (int)(mant << (exp - 23));
}

static unsigned udiv32(unsigned num, unsigned den)
{
    unsigned q = 0u;
    unsigned r = 0u;
    int i;

    if (den == 0u)
        return 0u;
    for (i = 31; i >= 0; i--) {
        r = (r << 1) | ((num >> (unsigned)i) & 1u);
        if (r >= den) {
            r -= den;
            q |= (1u << (unsigned)i);
        }
    }
    return q;
}

static struct grid_slot *slot_find(void *w, int alloc)
{
    int i;
    int free_idx = -1;

    for (i = 0; i < GRID_SLOTS; i++) {
        if (g_slots[i].w == w)
            return &g_slots[i];
        if (free_idx < 0 && g_slots[i].w == NULL)
            free_idx = i;
    }
    if (alloc && free_idx >= 0) {
        g_slots[free_idx].w = w;
        g_slots[free_idx].applied_ratio = A7R3_FRAME_MASK_OFF;
        g_slots[free_idx].applied_style = A7R3_FRAME_MASK_STYLE_SEMI;
        g_slots[free_idx].applied_rec = 0;
        g_slots[free_idx].base_act_disp = 0u;
        g_slots[free_idx].base_disp = 0u;
        g_slots[free_idx].base_lines = 0u;
        return &g_slots[free_idx];
    }
    return NULL;
}

static void slot_clear(void *w)
{
    int i;

    for (i = 0; i < GRID_SLOTS; i++) {
        if (g_slots[i].w == w) {
            g_slots[i].w = NULL;
            g_slots[i].applied_ratio = A7R3_FRAME_MASK_OFF;
            g_slots[i].applied_style = A7R3_FRAME_MASK_STYLE_SEMI;
            g_slots[i].applied_rec = 0;
            g_slots[i].base_act_disp = 0u;
            g_slots[i].base_disp = 0u;
            g_slots[i].base_lines = 0u;
        }
    }
}

__attribute__((noinline))
static void *fm_grid_dtor1_hook(void *self)
{
    slot_clear(self);
    return g_real_dtor1(self);
}

__attribute__((noinline))
static void *fm_grid_dtor0_hook(void *self)
{
    slot_clear(self);
    return g_real_dtor0(self);
}

static int compute_mask_rects(int ratio, int gx, int gy, int gw, int gh,
                              struct mask_rect out[4])
{
    int bar = 0;

    if (ratio == A7R3_FRAME_MASK_4_3) {
        if (gw * 3 > gh * 4) {
            int tw = (int)udiv32((unsigned)gh * 4u, 3u);
            bar = (gw - tw) >> 1;
            if (bar < 2)
                return 0;
            out[0] = (struct mask_rect){ gx, gy, bar, gh };
            out[1] = (struct mask_rect){ gx + gw - bar, gy, bar, gh };
            out[2] = (struct mask_rect){ gx + bar, gy, 1, gh };
            out[3] = (struct mask_rect){ gx + gw - bar - 1, gy, 1, gh };
            return 1;
        }
        if (gw * 3 < gh * 4) {
            int th = (int)udiv32((unsigned)gw * 3u, 4u);
            bar = (gh - th) >> 1;
            if (bar < 2)
                return 0;
            out[0] = (struct mask_rect){ gx, gy, gw, bar };
            out[1] = (struct mask_rect){ gx, gy + gh - bar, gw, bar };
            out[2] = (struct mask_rect){ gx, gy + bar, gw, 1 };
            out[3] = (struct mask_rect){ gx, gy + gh - bar - 1, gw, 1 };
            return 1;
        }
        return 0;
    }

    if (ratio == A7R3_FRAME_MASK_1_1) {
        if (gw > gh) {
            bar = (gw - gh) >> 1;
            if (bar < 2)
                return 0;
            out[0] = (struct mask_rect){ gx, gy, bar, gh };
            out[1] = (struct mask_rect){ gx + gw - bar, gy, bar, gh };
            out[2] = (struct mask_rect){ gx + bar, gy, 1, gh };
            out[3] = (struct mask_rect){ gx + gw - bar - 1, gy, 1, gh };
            return 1;
        }
        if (gh > gw) {
            bar = (gh - gw) >> 1;
            if (bar < 2)
                return 0;
            out[0] = (struct mask_rect){ gx, gy, gw, bar };
            out[1] = (struct mask_rect){ gx, gy + gh - bar, gw, bar };
            out[2] = (struct mask_rect){ gx, gy + bar, gw, 1 };
            out[3] = (struct mask_rect){ gx, gy + gh - bar - 1, gw, 1 };
            return 1;
        }
        return 0;
    }

    if (ratio == A7R3_FRAME_MASK_235_1) {
        if (gh * 47 > gw * 20) {
            int th = (int)udiv32((unsigned)gw * 20u, 47u);
            bar = (gh - th) >> 1;
            if (bar < 2)
                return 0;
            out[0] = (struct mask_rect){ gx, gy, gw, bar };
            out[1] = (struct mask_rect){ gx, gy + gh - bar, gw, bar };
            out[2] = (struct mask_rect){ gx, gy + bar, gw, 1 };
            out[3] = (struct mask_rect){ gx, gy + gh - bar - 1, gw, 1 };
            return 1;
        }
        return 0;
    }

    return 0;
}

__attribute__((noinline))
static void fm_grid_update_hook(void *act_grid)
{
    unsigned ev = g_get_event_id(act_grid);
    int sony_will_run = (ev <= 5u) ||
                        (ev == 0x17004001u && g_has_dirty_event(act_grid) != 0);
    struct grid_slot *slot;
    int ratio, style, want_rec;
    int has_mask = 0;
    uint8_t *base;
    uint8_t *pas_grid;
    uint8_t *lines;
    uint8_t *spr;
    int gx = 0, gy = 0, gw = 0, gh = 0;
    struct mask_rect rects[4];
    uint8_t orig_act_disp;
    uint8_t orig_disp;
    uint8_t orig_lines;
    struct stella_ccolor bar_col;
    struct stella_ccolor line_col;
    struct stella_ccolor rec_col;
    unsigned i, mask_cnt, rec_cnt;
    uint32_t sig;

    slot = slot_find(act_grid, 1);
    ratio = g_mask_ratio;
    style = g_mask_style;
    want_rec = (g_rec_frame_en && g_rec_active) ? 1 : 0;

    base = (uint8_t *)act_grid;
    pas_grid = base + ACT_GRID_OFF_PAS_GRID;
    lines = pas_grid + PAS_GRID_OFF_LINES;
    spr = lines + GEN_LINES_OFF_SPRITE;

    if (!sony_will_run && slot &&
        slot->applied_ratio == ratio &&
        slot->applied_rec == want_rec &&
        (ratio == A7R3_FRAME_MASK_OFF || slot->applied_style == style) &&
        ((ratio == A7R3_FRAME_MASK_OFF && !want_rec) ||
         (*(const uint8_t *)(base + PAS_GRID_OFF_DISPSTATE) != 0u &&
          *(const uint8_t *)(pas_grid + PAS_GRID_OFF_DISPSTATE) != 0u))) {
        g_real_grid_update(act_grid);
        return;
    }

    /* Restore Sony's baseline line count / visibility before Sony updates. */
    if (slot && (slot->applied_ratio != A7R3_FRAME_MASK_OFF || slot->applied_rec != 0)) {
        if (slot->base_lines > 0u)
            g_lines_set_num(lines, (unsigned)slot->base_lines);
        g_set_disp_state(pas_grid, (int)slot->base_disp);
        if (!slot->base_act_disp)
            g_set_disp_state(act_grid, 0);
    }

    g_real_grid_update(act_grid);

    if (!sony_will_run)
        g_grid_update_impl(act_grid);

    if ((ratio == A7R3_FRAME_MASK_OFF && !want_rec) ||
        *(const uint32_t *)(base + ACT_GRID_OFF_DISABLED) == 1u) {
        if (slot) {
            slot->applied_ratio = A7R3_FRAME_MASK_OFF;
            slot->applied_style = style;
            slot->applied_rec = 0;
        }
        g_last_logged_sig = 0u;
        return;
    }

    gx = f32_to_i32(*(const uint32_t *)(pas_grid + PAS_GRID_OFF_GX));
    gy = f32_to_i32(*(const uint32_t *)(pas_grid + PAS_GRID_OFF_GY));
    gw = f32_to_i32(*(const uint32_t *)(pas_grid + PAS_GRID_OFF_GW));
    gh = f32_to_i32(*(const uint32_t *)(pas_grid + PAS_GRID_OFF_GH));

    if (ratio != A7R3_FRAME_MASK_OFF) {
        if (gw >= 160 && gh >= 120 && gw <= 640 && gh <= 480 &&
            gx >= 0 && gy >= 0 && gx + gw <= 640 && gy + gh <= 480 &&
            compute_mask_rects(ratio, gx, gy, gw, gh, rects)) {
            has_mask = 1;
        }
    }

    if (!has_mask && !want_rec) {
        if (slot) {
            slot->applied_ratio = A7R3_FRAME_MASK_OFF;
            slot->applied_rec = 0;
        }
        return;
    }

    orig_act_disp = *(const uint8_t *)(base + PAS_GRID_OFF_DISPSTATE);
    orig_disp = *(const uint8_t *)(pas_grid + PAS_GRID_OFF_DISPSTATE);
    orig_lines = orig_disp ? *(const uint8_t *)(lines + GEN_LINES_OFF_LINENUM) : 0u;
    if (orig_lines > 40u)
        orig_lines = 0u;

    if (slot) {
        slot->base_act_disp = orig_act_disp;
        slot->base_disp = orig_disp;
        slot->base_lines = orig_lines;
    }

    g_pas_grid_set_size(pas_grid, F32_640, F32_480);

    if (!has_mask)
        mask_cnt = 0u;
    else if (style == A7R3_FRAME_MASK_STYLE_SOLID || style == A7R3_FRAME_MASK_STYLE_LINE)
        mask_cnt = 2u;
    else
        mask_cnt = 4u;
    rec_cnt = want_rec ? 4u : 0u;

    g_lines_set_num(lines, (unsigned)orig_lines + mask_cnt + rec_cnt);

    if (has_mask) {
        if (style == A7R3_FRAME_MASK_STYLE_SOLID) {
            bar_col.r = 0u;
            bar_col.g = 0u;
            bar_col.b = 0u;
            bar_col.a = 255u;

            for (i = 0u; i < 2u; i++) {
                unsigned ridx = (unsigned)orig_lines + i;
                g_lines_draw(lines, ridx,
                             i32_to_f32(rects[i].x), i32_to_f32(rects[i].y),
                             i32_to_f32(rects[i].w), i32_to_f32(rects[i].h));
                g_sprite_set_color(spr, ridx, &bar_col);
            }
        } else if (style == A7R3_FRAME_MASK_STYLE_LINE) {
            line_col.r = 255u;
            line_col.g = 255u;
            line_col.b = 255u;
            line_col.a = 220u;

            for (i = 0u; i < 2u; i++) {
                unsigned ridx = (unsigned)orig_lines + i;
                const struct mask_rect *rc = &rects[2u + i];
                g_lines_draw(lines, ridx,
                             i32_to_f32(rc->x), i32_to_f32(rc->y),
                             i32_to_f32(rc->w), i32_to_f32(rc->h));
                g_sprite_set_color(spr, ridx, &line_col);
            }
        } else {
            bar_col.r = 0u;
            bar_col.g = 0u;
            bar_col.b = 0u;
            bar_col.a = 168u;

            line_col.r = 255u;
            line_col.g = 255u;
            line_col.b = 255u;
            line_col.a = 160u;

            for (i = 0u; i < 4u; i++) {
                unsigned ridx = (unsigned)orig_lines + i;
                g_lines_draw(lines, ridx,
                             i32_to_f32(rects[i].x), i32_to_f32(rects[i].y),
                             i32_to_f32(rects[i].w), i32_to_f32(rects[i].h));
                g_sprite_set_color(spr, ridx, (i < 2u) ? &bar_col : &line_col);
            }
        }
    }

    if (want_rec) {
        static const struct mask_rect rec_rects[4] = {
            { 0,                    0,                     640,           REC_BORDER_PX },
            { 0,                    480 - REC_BORDER_PX,   640,           REC_BORDER_PX },
            { 0,                    REC_BORDER_PX,         REC_BORDER_PX, 480 - REC_BORDER_PX * 2 },
            { 640 - REC_BORDER_PX,  REC_BORDER_PX,         REC_BORDER_PX, 480 - REC_BORDER_PX * 2 },
        };
        rec_col.r = 255u;
        rec_col.g = 24u;
        rec_col.b = 24u;
        rec_col.a = 176u;

        for (i = 0u; i < 4u; i++) {
            unsigned ridx = (unsigned)orig_lines + mask_cnt + i;
            g_lines_draw(lines, ridx,
                         i32_to_f32(rec_rects[i].x), i32_to_f32(rec_rects[i].y),
                         i32_to_f32(rec_rects[i].w), i32_to_f32(rec_rects[i].h));
            g_sprite_set_color(spr, ridx, &rec_col);
        }
    }

    if (!orig_disp)
        g_set_disp_state(pas_grid, 1);
    if (!orig_act_disp)
        g_set_disp_state(act_grid, 1);

    if (slot) {
        slot->applied_ratio = has_mask ? ratio : A7R3_FRAME_MASK_OFF;
        slot->applied_style = style;
        slot->applied_rec = want_rec;
    }

    sig = (((uint32_t)(has_mask ? ratio : A7R3_FRAME_MASK_OFF) & 0xfu) << 28) |
          (((uint32_t)(style & 0x7) | ((uint32_t)want_rec << 3)) << 24) |
          (((uint32_t)gw & 0xfffu) << 12) |
          ((uint32_t)gh & 0xfffu);
    if (sig != g_last_logged_sig) {
        g_last_logged_sig = sig;
        a7r3_log_hex("SDK_MASK_DRAW=", (unsigned long)sig);
    }
}

int a7r3_frame_mask_install(void)
{
    unsigned long vu2_base, obj_base;
    volatile unsigned long *vt_dtor1, *vt_dtor0, *vt_update;
    unsigned long orig_d1, orig_d0, orig_upd;
    int i;

    if (g_fm_installed)
        return 0;

    vu2_base = a7r3_mod_base("/viewUnified2.so");
    obj_base = a7r3_mod_base("/libObj.so");
    if (!vu2_base || !obj_base) {
        a7r3_log_str("SDK_MASK_NO_MOD\n");
        return -1;
    }

    vt_dtor1 = (volatile unsigned long *)(vu2_base + VU2_GRID_VT_DTOR1);
    vt_dtor0 = (volatile unsigned long *)(vu2_base + VU2_GRID_VT_DTOR0);
    vt_update = (volatile unsigned long *)(vu2_base + VU2_GRID_VT_UPDATE);

    if (!a7r3_pm_writable((const void *)vt_dtor1, 4u) ||
        !a7r3_pm_writable((const void *)vt_dtor0, 4u) ||
        !a7r3_pm_writable((const void *)vt_update, 4u)) {
        a7r3_log_str("SDK_MASK_BAD_SLOT\n");
        return -2;
    }

    orig_d1 = *vt_dtor1;
    orig_d0 = *vt_dtor0;
    orig_upd = *vt_update;

    if (orig_d1 != vu2_base + VU2_GRID_DTOR1_REAL ||
        orig_d0 != vu2_base + VU2_GRID_DTOR0_REAL ||
        orig_upd != vu2_base + VU2_GRID_UPDATE_REAL) {
        a7r3_log_hex("SDK_MASK_MISMATCH=", orig_upd - vu2_base);
        return -3;
    }

    for (i = 0; i < GRID_SLOTS; i++) {
        g_slots[i].w = NULL;
        g_slots[i].applied_ratio = A7R3_FRAME_MASK_OFF;
        g_slots[i].applied_style = A7R3_FRAME_MASK_STYLE_SEMI;
        g_slots[i].applied_rec = 0;
        g_slots[i].base_act_disp = 0u;
        g_slots[i].base_disp = 0u;
        g_slots[i].base_lines = 0u;
    }
    g_mask_ratio = A7R3_FRAME_MASK_OFF;
    g_mask_style = A7R3_FRAME_MASK_STYLE_SEMI;
    g_rec_frame_en = 0;
    g_rec_active = 0;
    g_rec_frame_ready = 0;
    g_m00b_ready = 0;
    g_last_m00b_st = -1;
    g_last_rec_poll_ms = 0u;
    g_last_logged_sig = 0u;
    g_is_movie_rec = NULL;
    g_plist_ctor = NULL;
    g_plist_dtor = NULL;
    g_get_model_info = NULL;
    g_plist_find = NULL;
    g_model_id_inst = NULL;
    g_get_movie_model = NULL;

    {
        const uint16_t *p_rec = (const uint16_t *)(vu2_base + (VU2_IS_MOVIE_REC_REAL & ~1UL));
        if (a7r3_pm_readable(p_rec, 8u) &&
            p_rec[0] == 0xb580u && p_rec[1] == 0x2216u && p_rec[3] == 0x2303u) {
            g_is_movie_rec = (is_movie_rec_fn)(vu2_base + VU2_IS_MOVIE_REC_REAL);
            g_rec_frame_ready = 1;
        }
    }

    {
        const uint32_t *p_ctor = (const uint32_t *)(vu2_base + VU2_PLT_PLIST_CTOR);
        const uint32_t *p_info = (const uint32_t *)(vu2_base + VU2_PLT_GET_MODEL_INFO);
        const uint32_t *p_dtor = (const uint32_t *)(vu2_base + VU2_PLT_PLIST_DTOR);
        const uint16_t *p_find = (const uint16_t *)(vu2_base + (VU2_PLIST_FIND & ~1UL));
        const uint32_t *p_inst = (const uint32_t *)(vu2_base + VU2_PLT_MODEL_ID_INST);
        const uint32_t *p_mod = (const uint32_t *)(vu2_base + VU2_PLT_GET_MOVIE_MODEL);

        if (a7r3_pm_readable(p_ctor, 4u) && *p_ctor == 0xe28fc607u &&
            a7r3_pm_readable(p_info, 4u) && *p_info == 0xe28fc607u &&
            a7r3_pm_readable(p_dtor, 4u) && *p_dtor == 0xe28fc607u &&
            a7r3_pm_readable(p_inst, 4u) && *p_inst == 0xe28fc607u &&
            a7r3_pm_readable(p_mod, 4u) && *p_mod == 0xe28fc607u &&
            a7r3_pm_readable(p_find, 6u) &&
            p_find[0] == 0xb580u && p_find[1] == 0x2201u && p_find[2] == 0xaf00u) {
            g_plist_ctor = (plist_ctor_fn)(vu2_base + VU2_PLT_PLIST_CTOR);
            g_get_model_info = (get_model_info_fn)(vu2_base + VU2_PLT_GET_MODEL_INFO);
            g_plist_dtor = (plist_dtor_fn)(vu2_base + VU2_PLT_PLIST_DTOR);
            g_plist_find = (plist_find_fn)(vu2_base + VU2_PLIST_FIND);
            g_model_id_inst = (model_id_inst_fn)(vu2_base + VU2_PLT_MODEL_ID_INST);
            g_get_movie_model = (get_movie_model_fn)(vu2_base + VU2_PLT_GET_MOVIE_MODEL);
            g_m00b_ready = 1;
        }
    }

    g_orig_dtor1 = orig_d1;
    g_orig_dtor0 = orig_d0;
    g_orig_update = orig_upd;

    g_real_dtor1 = (grid_dtor_fn)orig_d1;
    g_real_dtor0 = (grid_dtor_fn)orig_d0;
    g_real_grid_update = (grid_update_fn)orig_upd;
    g_grid_update_impl = (grid_update_fn)(vu2_base + VU2_GRID_UPDATE_IMPL);
    g_has_dirty_event = (grid_has_dirty_fn)(vu2_base + VU2_GRID_HAS_DIRTY);
    g_pas_grid_set_size = (pas_grid_set_size_fn)(vu2_base + VU2_PAS_GRID_SET_SIZE);

    g_get_event_id = (get_event_id_fn)(obj_base + OBJ_GET_EVENT_ID);
    g_set_disp_state = (set_disp_state_fn)(obj_base + OBJ_SET_DISP_STATE);
    g_lines_draw = (lines_draw_fn)(obj_base + OBJ_LINES_DRAW);
    g_lines_set_num = (lines_set_num_fn)(obj_base + OBJ_LINES_SET_NUM);
    g_sprite_set_color = (sprite_set_color_fn)(obj_base + OBJ_SPRITE_SET_COLOR);

    a7r3_dsb();
    *vt_dtor1 = (unsigned long)(uintptr_t)&fm_grid_dtor1_hook;
    *vt_dtor0 = (unsigned long)(uintptr_t)&fm_grid_dtor0_hook;
    *vt_update = (unsigned long)(uintptr_t)&fm_grid_update_hook;
    a7r3_dsb();

    g_vt_dtor1 = vt_dtor1;
    g_vt_dtor0 = vt_dtor0;
    g_vt_update = vt_update;
    g_fm_installed = 1;

    a7r3_log_hex("SDK_MASK_INSTALLED=", 1UL);
    a7r3_log_hex("SDK_MASK_RATIO=", 0UL);
    a7r3_log_hex("SDK_MASK_STYLE=", 0UL);
    a7r3_log_hex("SDK_REC_FRAME_READY=", (unsigned long)g_rec_frame_ready);
    return 0;
}

void a7r3_frame_mask_remove(void)
{
    int i;

    if (!g_fm_installed)
        return;

    g_mask_ratio = A7R3_FRAME_MASK_OFF;
    g_mask_style = A7R3_FRAME_MASK_STYLE_SEMI;
    g_rec_frame_en = 0;
    g_rec_active = 0;
    g_rec_frame_ready = 0;
    g_m00b_ready = 0;
    g_last_m00b_st = -1;
    g_is_movie_rec = NULL;
    g_plist_ctor = NULL;
    g_plist_dtor = NULL;
    g_get_model_info = NULL;
    g_plist_find = NULL;
    g_model_id_inst = NULL;
    g_get_movie_model = NULL;
    a7r3_dsb();

    if (g_vt_dtor1 && g_orig_dtor1)
        *g_vt_dtor1 = g_orig_dtor1;
    if (g_vt_dtor0 && g_orig_dtor0)
        *g_vt_dtor0 = g_orig_dtor0;
    if (g_vt_update && g_orig_update)
        *g_vt_update = g_orig_update;
    a7r3_dsb();
    a7r3_nanosleep_ms(50u);

    for (i = 0; i < GRID_SLOTS; i++) {
        g_slots[i].w = NULL;
        g_slots[i].applied_ratio = A7R3_FRAME_MASK_OFF;
        g_slots[i].applied_style = A7R3_FRAME_MASK_STYLE_SEMI;
        g_slots[i].applied_rec = 0;
        g_slots[i].base_act_disp = 0u;
        g_slots[i].base_disp = 0u;
        g_slots[i].base_lines = 0u;
    }

    g_vt_dtor1 = NULL;
    g_vt_dtor0 = NULL;
    g_vt_update = NULL;
    g_fm_installed = 0;
    a7r3_log_hex("SDK_MASK_RESTORED=", 1UL);
}

void a7r3_frame_mask_set_ratio(int ratio)
{
    if (ratio < A7R3_FRAME_MASK_OFF)
        ratio = A7R3_FRAME_MASK_OFF;
    if (ratio > A7R3_FRAME_MASK_235_1)
        ratio = A7R3_FRAME_MASK_235_1;
    if (ratio == g_mask_ratio)
        return;
    g_mask_ratio = ratio;
    a7r3_dsb();
    a7r3_log_hex("SDK_MASK_RATIO=", (unsigned long)ratio);
}

int a7r3_frame_mask_get_ratio(void)
{
    return g_mask_ratio;
}

void a7r3_frame_mask_set_style(int style)
{
    if (style < A7R3_FRAME_MASK_STYLE_SEMI)
        style = A7R3_FRAME_MASK_STYLE_SEMI;
    if (style > A7R3_FRAME_MASK_STYLE_LINE)
        style = A7R3_FRAME_MASK_STYLE_LINE;
    if (style == g_mask_style)
        return;
    g_mask_style = style;
    a7r3_dsb();
    a7r3_log_hex("SDK_MASK_STYLE=", (unsigned long)style);
}

int a7r3_frame_mask_get_style(void)
{
    return g_mask_style;
}

int a7r3_frame_mask_rec_frame_is_ready(void)
{
    return g_rec_frame_ready;
}

void a7r3_frame_mask_set_rec_frame(int enable)
{
    int on = (enable && g_rec_frame_ready) ? 1 : 0;
    if (on == g_rec_frame_en)
        return;
    g_rec_frame_en = on;
    if (!on)
        g_rec_active = 0;
    a7r3_dsb();
    a7r3_log_hex("SDK_REC_FRAME_EN=", (unsigned long)on);
}

int a7r3_frame_mask_get_rec_frame(void)
{
    return g_rec_frame_en;
}

static int query_m00b_rec_state(void)
{
    uint32_t plist[8];
    void *inst;
    const char *model_id;
    int st = -1;
    int i;

    inst = g_model_id_inst();
    if (!inst)
        return -1;
    model_id = g_get_movie_model(inst);
    if (!model_id)
        return -1;

    for (i = 0; i < 8; i++)
        plist[i] = 0u;
    g_plist_ctor(plist, 0u);
    if (g_get_model_info(model_id, 0x01, plist, NULL)) {
        const void *item = g_plist_find(plist, 0x101u);
        if (item)
            st = *(const int *)((const uint8_t *)item + 0x10);
    }
    g_plist_dtor(plist);
    return st;
}

void a7r3_frame_mask_tick(void)
{
    unsigned now;
    int inh, rec;

    if (!g_fm_installed || !g_rec_frame_ready || !g_is_movie_rec)
        return;
    if (!g_rec_frame_en) {
        g_last_m00b_st = -1;
        if (g_rec_active) {
            g_rec_active = 0;
            a7r3_dsb();
        }
        return;
    }

    now = a7r3_now_ms();
    if ((unsigned)(now - g_last_rec_poll_ms) < REC_POLL_INTERVAL_MS)
        return;
    g_last_rec_poll_ms = now;

    inh = g_is_movie_rec(NULL, NULL) ? 1 : 0;
    if (!inh) {
        rec = 0;
        g_last_m00b_st = -1;
    } else if (g_m00b_ready) {
        int st = query_m00b_rec_state();
        if (st != g_last_m00b_st) {
            g_last_m00b_st = st;
            a7r3_log_hex("SDK_REC_M00B=", (unsigned long)(st & 0xff));
        }
        rec = (st == 1 || st == 2) ? 1 : 0;
    } else {
        rec = 1;
    }

    if (rec != g_rec_active) {
        g_rec_active = rec;
        a7r3_dsb();
        a7r3_log_hex("SDK_REC_ACTIVE=", (unsigned long)rec);
    }
}
