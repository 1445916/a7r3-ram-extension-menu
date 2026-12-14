/* Verified A7R3 v3.10 av-cam.bin (base 0x635c6000) 4-pipeline ARM hook stubs. */
#include <stdint.h>
#include "a7r3_fl4_abi.h"
#include "a7r3_fl4_data.h"
#include "a7r3_aspect43_data.h"
#include "a7r3_staple_data.h"

extern volatile uint32_t a7r3_last_sampled[A7R3_HOOK_COUNT];
extern volatile uint32_t a7r3_obs_preview_seg[9];
extern volatile uint32_t a7r3_obs_photo_seg[9];
extern volatile uint32_t a7r3_obs_preview_ok;
extern volatile uint32_t a7r3_obs_photo_ok;
extern volatile uint32_t a7r3_pp_active;
extern volatile uint32_t a7r3_gamma_applied[2];
extern volatile uint32_t a7r3_gamma_bypassed[2];
extern volatile uint32_t a7r3_obs_preview_native[96];
extern volatile uint32_t a7r3_obs_preview_nat_ok;
extern volatile int16_t  a7r3_obs_stock_mat[9];
extern volatile uint32_t a7r3_obs_stock_mat_ok;
extern volatile int16_t  a7r3_obs_stock_coef[8];
extern volatile uint32_t a7r3_obs_stock_coef_ok;
extern volatile uint32_t a7r3_obs_grid_en;
extern volatile uint32_t a7r3_obs_grid_ptr;
extern volatile uint32_t a7r3_gamma_rel_hits[2];
extern volatile uint32_t a7r3_gamma_profile;
extern volatile uint32_t a7r3_lut_active_now;
extern volatile uint32_t a7r3_aspect43_enabled;
extern volatile uint32_t a7r3_aspect43_bk_hits;
extern volatile A7r3VideoConfig a7r3_video_cfg;
extern void a7r3_read_snapshot(A7r3LiveSnapshot *snapshot);

volatile uint32_t a7r3_mat_mul_hits;
volatile uint32_t a7r3_mat_restore_hits;

volatile uint32_t a7r3_vid_enc_hits;
volatile uint32_t a7r3_vid_enc_applied;
volatile uint32_t a7r3_vid_last_stype;
volatile uint32_t a7r3_vid_last_w;
volatile uint32_t a7r3_vid_big_info[6]; /* stype,w,h,prof_before,prof_after,hits */
volatile uint32_t a7r3_vid_cch_info[6]; /* w<<16|h, bd<<24|orig_chroma<<16|codec<<8|dpb, ld<<8|cd, frm_sz, new_chroma, hits */
volatile uint32_t a7r3_vid_last_h;
volatile uint32_t a7r3_vid_last_orig_nal;
volatile uint32_t a7r3_vid_last_new_nal;
volatile uint32_t a7r3_vid_last_orig_lvl;
volatile uint32_t a7r3_vid_last_new_lvl;
volatile uint32_t a7r3_vid_last_orig_gop;
volatile uint32_t a7r3_vid_last_new_gop;
volatile uint32_t a7r3_vid_last_prof;
volatile uint32_t a7r3_vid_dm_hits;
volatile uint32_t a7r3_vid_dm_applied;
volatile uint32_t a7r3_vid_last_dm_kind;
volatile uint32_t a7r3_vid_last_dm_msize;
volatile uint32_t a7r3_vid_last_dm_orig;
volatile uint32_t a7r3_vid_last_dm_new;
volatile uint32_t a7r3_vid_nrmov_hits;
volatile uint32_t a7r3_vid_nrmov_applied;
volatile uint32_t a7r3_vid_nrstl_hits;
volatile uint32_t a7r3_vid_nrstl_applied;
volatile uint32_t a7r3_staple_human_hits;
volatile uint32_t a7r3_staple_animal_hits;

typedef struct {
    uint32_t b3;
    uint8_t  valid;
    uint8_t  coef_valid;
    int16_t  stock[9];
    int16_t  post[9];
    int16_t  coef_stock[8];
    int16_t  coef_post[8];
} MatCacheEntry;

static MatCacheEntry mat_cache[8];

static inline int16_t rd16(uint32_t a)
{
    return (int16_t)*(const volatile uint16_t *)(uintptr_t)a;
}

static inline void st16(uint32_t a, uint16_t v)
{
    *(volatile uint16_t *)(uintptr_t)a = v;
}

static void copy_out(uint32_t dst, const int16_t *src, int n)
{
    int i;
    for (i = 0; i < n; i++)
        st16(dst + (uint32_t)(2 * i), (uint16_t)src[i]);
}

static void write_mat_pair(uint32_t b3, uint32_t B, const int16_t mat[9])
{
    static const uint8_t tidx[9] = { 0, 3, 6, 1, 4, 7, 2, 5, 8 };
    uint32_t b0, t;
    int i;

    copy_out(b3 + 0x50u, mat, 9);
    b0 = *(volatile uint32_t *)(uintptr_t)B;
    t = b0 ? *(volatile uint32_t *)(uintptr_t)b0 : 0u;
    if (t != 0u) {
        for (i = 0; i < 9; i++)
            st16(t + 0xaeu + (uint32_t)(2 * i), (uint16_t)mat[tidx[i]]);
    }
}

static int mat_eq9(const int16_t a[9], const int16_t b[9])
{
    int i;
    for (i = 0; i < 9; i++) {
        if (a[i] != b[i])
            return 0;
    }
    return 1;
}

static int coef_eq8(const int16_t a[8], const int16_t b[8])
{
    int i;
    for (i = 0; i < 8; i++) {
        if (a[i] != b[i])
            return 0;
    }
    return 1;
}

static MatCacheEntry *find_mat_cache(uint32_t b3, int create)
{
    MatCacheEntry *empty = 0;
    MatCacheEntry *victim;
    unsigned i;
    for (i = 0u; i < 8u; i++) {
        if ((mat_cache[i].valid || mat_cache[i].coef_valid) && mat_cache[i].b3 == b3)
            return &mat_cache[i];
        if (!mat_cache[i].valid && !mat_cache[i].coef_valid && !empty)
            empty = &mat_cache[i];
    }
    if (!create)
        return 0;
    victim = empty ? empty : &mat_cache[(b3 >> 4) & 7u];
    if (victim->b3 != b3) {
        victim->valid = 0u;
        victim->coef_valid = 0u;
        victim->b3 = b3;
    }
    return victim;
}

static inline int target_matches_profile(uint32_t target, uint32_t prof)
{
    if (target == A7R3_LUT_TARGET_SLOG2)
        return prof == A7R3_GAMMA_PROF_SLOG2;
    if (target == A7R3_LUT_TARGET_SLOG3)
        return prof == A7R3_GAMMA_PROF_SLOG3;
    if (target == A7R3_LUT_TARGET_HLG)
        return prof == A7R3_GAMMA_PROF_HLG;
    return 0;
}

static inline int lut_allowed_in_current_mode(const A7r3LiveSnapshot *live)
{
    uint32_t prof, target;
    if (!live->sel)
        return 0;
    prof = a7r3_gamma_profile;
    target = (live->flags & A7R3_LUT_TARGET_MASK) >> A7R3_LUT_TARGET_SHIFT;
    if (target != A7R3_LUT_TARGET_STD) {
        if (!(live->flags & A7R3_LUT_FLAG_LOG_MATCH))
            return 0;
        return target_matches_profile(target, prof);
    }
    if (prof == A7R3_GAMMA_PROF_CS_STD)
        return 1;
    if (prof == A7R3_GAMMA_PROF_REC709 || prof == A7R3_GAMMA_PROF_CINE)
        return (live->flags & A7R3_LUT_FLAG_PP_ALLOW) != 0u;
    return 0;
}

static inline int gamma_can_apply(const A7r3LiveSnapshot *live)
{
    uint32_t target;
    if (!lut_allowed_in_current_mode(live) || !(live->mask & 4u))
        return 0;
    target = (live->flags & A7R3_LUT_TARGET_MASK) >> A7R3_LUT_TARGET_SHIFT;
    if (target != A7R3_LUT_TARGET_STD)
        return (live->flags & A7R3_LUT_FLAG_GAMMA_REL) == 0u;
    if (a7r3_gamma_profile == A7R3_GAMMA_PROF_CS_STD)
        return 1;
    return (live->flags & (A7R3_LUT_FLAG_PP_ALLOW | A7R3_LUT_FLAG_GAMMA_REL)) ==
           (A7R3_LUT_FLAG_PP_ALLOW | A7R3_LUT_FLAG_GAMMA_REL);
}

static inline uint32_t eval_rel_gamma129(const uint16_t *t, uint32_t y)
{
    uint32_t idx, frac;
    if (y >= 1023u)
        return (uint32_t)t[128];
    idx = y >> 3;
    frac = y & 7u;
    return ((uint32_t)t[idx] * (8u - frac) + (uint32_t)t[idx + 1u] * frac + 4u) >> 3;
}

static inline uint32_t eval_rel_gamma177(const uint16_t *t, uint32_t y)
{
    uint32_t d, idx, frac;
    if (y >= 1023u)
        return (uint32_t)t[176];
    if (y < 128u) {
        idx = y >> 1;
        frac = y & 1u;
        return ((uint32_t)t[idx] * (2u - frac) + (uint32_t)t[idx + 1u] * frac + 1u) >> 1;
    }
    if (y < 256u) {
        d = y - 128u;
        idx = 64u + (d >> 2);
        frac = d & 3u;
        return ((uint32_t)t[idx] * (4u - frac) + (uint32_t)t[idx + 1u] * frac + 2u) >> 2;
    }
    if (y < 768u) {
        d = y - 256u;
        idx = 96u + (d >> 3);
        frac = d & 7u;
        return ((uint32_t)t[idx] * (8u - frac) + (uint32_t)t[idx + 1u] * frac + 4u) >> 3;
    }
    d = y - 768u;
    idx = 160u + (d >> 4);
    frac = d & 15u;
    return ((uint32_t)t[idx] * (16u - frac) + (uint32_t)t[idx + 1u] * frac + 8u) >> 4;
}

static void write_coef_pair(uint32_t b3, uint32_t B, const int16_t coef[8])
{
    uint32_t b2;
    copy_out(b3 + 0x36u, coef, 8);
    b2 = *(volatile uint32_t *)(uintptr_t)(B + 0x08u);
    if (b2 != 0u)
        copy_out(b2 + 0x6au, coef, 8);
}

/* ---- Hook 1: Matrix + Coef at COORD_VA (0x63d7dd12) ---- */
static void stub_coord_impl(uint32_t C, uint32_t B)
{
    A7r3LiveSnapshot live;
    uint32_t mask, b3;
    MatCacheEntry *mc;
    int16_t cur[9];
    int16_t cur_coef[8];
    int16_t final_mat[9];
    const int16_t *obs_mat;
    const int16_t *obs_coef;
    int allowed, i;

    (void)C;
    if (!B)
        return;
    a7r3_read_snapshot(&live);
    a7r3_last_sampled[A7R3_HOOK_COORD] = live.generation;
    mask = live.mask;
    b3 = *(volatile uint32_t *)(uintptr_t)(B + 0x0cu);
    if (b3 == 0u)
        return;

    for (i = 0; i < 9; i++)
        cur[i] = rd16(b3 + 0x50u + (uint32_t)(2 * i));
    for (i = 0; i < 8; i++)
        cur_coef[i] = rd16(b3 + 0x36u + (uint32_t)(2 * i));

    mc = find_mat_cache(b3, 0);
    obs_mat = (mc && mc->valid == 2u && mat_eq9(cur, mc->post)) ? mc->stock : cur;
    for (i = 0; i < 9; i++)
        a7r3_obs_stock_mat[i] = obs_mat[i];
    a7r3_obs_stock_mat_ok = 1u;

    obs_coef = (mc && mc->coef_valid == 2u && coef_eq8(cur_coef, mc->coef_post)) ? mc->coef_stock : cur_coef;
    for (i = 0; i < 8; i++)
        a7r3_obs_stock_coef[i] = obs_coef[i];
    a7r3_obs_stock_coef_ok = 1u;

    allowed = lut_allowed_in_current_mode(&live);
    if (!allowed || !(mask & 1u)) {
        if (mc && mc->valid == 2u) {
            if (mat_eq9(cur, mc->post)) {
                write_mat_pair(b3, B, mc->stock);
                a7r3_mat_restore_hits++;
            }
            mc->valid = 0u;
        }
        if (!allowed) {
            if (mc && mc->coef_valid == 2u) {
                if (coef_eq8(cur_coef, mc->coef_post))
                    write_coef_pair(b3, B, mc->coef_stock);
                mc->coef_valid = 0u;
            }
            return;
        }
    } else {
        if (live.flags & A7R3_LUT_FLAG_MATRIX_MUL) {
            const int16_t *stock;
            int r, c, k;
            mc = find_mat_cache(b3, 1);
            if (mc->valid == 2u && mc->b3 == b3 && mat_eq9(cur, mc->post)) {
                stock = mc->stock;
            } else {
                mc->b3 = b3;
                for (i = 0; i < 9; i++)
                    mc->stock[i] = cur[i];
                stock = mc->stock;
            }
            for (r = 0; r < 3; r++) {
                for (c = 0; c < 3; c++) {
                    int32_t sum = 0;
                    for (k = 0; k < 3; k++)
                        sum += (int32_t)live.matrix[r * 3 + k] * (int32_t)stock[k * 3 + c];
                    sum = (sum + 512) >> 10;
                    if (sum > 32767) sum = 32767;
                    else if (sum < -32768) sum = -32768;
                    final_mat[r * 3 + c] = (int16_t)sum;
                }
            }
            write_mat_pair(b3, B, final_mat);
            for (i = 0; i < 9; i++)
                mc->post[i] = final_mat[i];
            mc->valid = 2u;
            a7r3_mat_mul_hits++;
        } else {
            if (mc)
                mc->valid = 0u;
            write_mat_pair(b3, B, live.matrix);
        }
    }

    if (mask & 2u) {
        mc = find_mat_cache(b3, 1);
        if (!(mc->coef_valid == 2u && mc->b3 == b3 && coef_eq8(cur_coef, mc->coef_post))) {
            mc->b3 = b3;
            for (i = 0; i < 8; i++)
                mc->coef_stock[i] = cur_coef[i];
        }
        write_coef_pair(b3, B, live.coef);
        for (i = 0; i < 8; i++)
            mc->coef_post[i] = live.coef[i];
        mc->coef_valid = 2u;
    } else if (mc && mc->coef_valid == 2u) {
        if (coef_eq8(cur_coef, mc->coef_post))
            write_coef_pair(b3, B, mc->coef_stock);
        mc->coef_valid = 0u;
    }
}

void stub_coord_c(uint32_t C, uint32_t B)
{
    stub_coord_impl(C, B);
}

__attribute__((naked, noinline)) void stub_entry(void)
{
    __asm__ volatile(
        "push {r0-r3,r12,lr}\n"
        "ldr  r12, =0x63ac87b9\n"   /* 0x5027b8 | 1: matrix/coef tail callee */
        "blx  r12\n"
        "ldr  r0, [sp, #0]\n"
        "ldr  r1, [sp, #4]\n"
        "bl   stub_coord_c\n"
        "pop  {r0-r3,r12,lr}\n"
        "mov  r0, r5\n"
        "mov  r1, r4\n"
        "ldmia sp!, {r4,r5,r6,lr}\n"
        "ldr  r12, =0x63d7df39\n"   /* 0x7b7f38 | 1: tail publish block */
        "bx   r12\n"
        ".ltorg\n"
    );
}

static void record_seg(volatile uint32_t dst[9], volatile uint32_t *flag, const uint32_t *seg)
{
    unsigned i;
    if (!seg)
        return;
    for (i = 0u; i < 9u; i++)
        dst[i] = seg[i];
    *flag = 1u;
}

static void record_native_gamma(const uint32_t *native)
{
    unsigned i;
    if (!native)
        return;
    for (i = 0u; i < 96u; i++)
        a7r3_obs_preview_native[i] = native[i];
    a7r3_obs_preview_nat_ok = 1u;
}

static int seg_eq9(const uint32_t *segment, const uint32_t ref[9])
{
    unsigned i;
    for (i = 0u; i < 9u; i++) {
        if (segment[i] != ref[i])
            return 0;
    }
    return 1;
}

static int known_segments(const uint32_t *segment)
{
    unsigned r;
    unsigned n_segs = (unsigned)(sizeof(A7R3_KNOWN_SEGS) / sizeof(A7R3_KNOWN_SEGS[0]));
    if (!segment)
        return 0;
    for (r = 0u; r < n_segs; r++) {
        if (seg_eq9(segment, A7R3_KNOWN_SEGS[r]))
            return 1;
    }
    return 0;
}

static uint32_t classify_gamma_profile(const uint32_t *segment, const uint32_t *native)
{
    static const uint32_t seg_rec709[9] = { 2u, 2u, 4u, 3u, 4u, 3u, 4u, 4u, 3u };
    static const uint32_t seg_cine_log[9] = { 3u, 3u, 4u, 4u, 3u, 3u, 4u, 3u, 3u };
    static const uint32_t seg_hlg[9] = { 3u, 4u, 4u, 3u, 3u, 3u, 4u, 3u, 3u };

    if (!segment)
        return A7R3_GAMMA_PROF_UNKNOWN;
    if (known_segments(segment))
        return A7R3_GAMMA_PROF_CS_STD;
    if (seg_eq9(segment, seg_rec709))
        return A7R3_GAMMA_PROF_REC709;
    if (seg_eq9(segment, seg_hlg))
        return A7R3_GAMMA_PROF_HLG;
    if (seg_eq9(segment, seg_cine_log)) {
        if (!native)
            return A7R3_GAMMA_PROF_UNKNOWN;
        if (native[0] >= 58u && native[15] >= 300u && native[95] <= 845u)
            return A7R3_GAMMA_PROF_SLOG3;
        if (native[15] >= 225u && native[47] >= 420u)
            return A7R3_GAMMA_PROF_SLOG2;
        return A7R3_GAMMA_PROF_CINE;
    }
    return A7R3_GAMMA_PROF_UNKNOWN;
}

/* ---- Hook 2: Photo (CAP) Gamma at GAMMA_SITE_VA (0x63db22d8 -> cave 0x63db7984) ---- */
void photo_gamma_submit(const uint32_t *ordinates, const uint32_t *segment,
                        void *context, uint32_t arg)
{
    A7r3LiveSnapshot live;
    record_seg(a7r3_obs_photo_seg, &a7r3_obs_photo_ok, segment);
    if (segment) {
        uint32_t prof = classify_gamma_profile(segment, ordinates);
        a7r3_gamma_profile = prof;
        a7r3_pp_active = (prof != A7R3_GAMMA_PROF_CS_STD) ? 1u : 0u;
    }
    a7r3_read_snapshot(&live);
    a7r3_last_sampled[A7R3_HOOK_PHOTO_GAMMA] = live.generation;
    a7r3_lut_active_now = lut_allowed_in_current_mode(&live) ? 1u : 0u;
    if (gamma_can_apply(&live)) {
        a7r3_gamma_applied[1]++;
        if ((live.flags & A7R3_LUT_FLAG_GAMMA_REL) && ordinates) {
            uint16_t rel_t[177];
            const uint16_t *src_rel = (const uint16_t *)live.gamma;
            unsigned n_knots = (live.flags & A7R3_LUT_FLAG_GAMMA_REL177) ? 177u : 129u;
            unsigned i;
            a7r3_gamma_rel_hits[1]++;
            for (i = 0u; i < n_knots; i++)
                rel_t[i] = src_rel[i];
            for (i = 0u; i < 96u; i++) {
                live.gamma[i] = (live.flags & A7R3_LUT_FLAG_GAMMA_REL177)
                    ? eval_rel_gamma177(rel_t, ordinates[i])
                    : eval_rel_gamma129(rel_t, ordinates[i]);
            }
        }
        ordinates = live.gamma;
    } else if (live.sel && (live.mask & 4u)) {
        a7r3_gamma_bypassed[1]++;
    }
    ((void (*)(const uint32_t *, const uint32_t *, void *, uint32_t))(uintptr_t)0x63bcf6cdu)(
        ordinates, segment, context, arg);
}

__attribute__((naked, noinline)) void photo_gamma_entry(void)
{
    __asm__ volatile(
        "push {r0, r1, r2, r3, r4, lr}\n"
        "bl photo_gamma_submit\n"
        "pop {r0, r1, r2, r3, r4, lr}\n"
        "bx lr\n"
    );
}

/* ---- Hook 3: 5x9x9 3D Color Grid adapter at GRID_VA (0x63d80826) ---- */
void grid_adapter_entry(uint8_t *dest, const uint8_t *compact)
{
    A7r3LiveSnapshot live;
    uint32_t native_ptr, pointer;
    uint8_t enabled;
    unsigned i;

    if (!dest || !compact)
        return;
    for (i = 0u; i < 18u; i++)
        dest[i] = compact[0x99u + i];

    a7r3_read_snapshot(&live);
    a7r3_last_sampled[A7R3_HOOK_GRID] = live.generation;
    native_ptr = (uint32_t)compact[0xacu] |
                 ((uint32_t)compact[0xadu] << 8) |
                 ((uint32_t)compact[0xaeu] << 16) |
                 ((uint32_t)compact[0xafu] << 24);
    pointer = native_ptr;
    enabled = compact[0xb0u];
    a7r3_obs_grid_en = enabled;
    a7r3_obs_grid_ptr = native_ptr;
    if (lut_allowed_in_current_mode(&live) && (live.mask & 8u)) {
        pointer = (uint32_t)(uintptr_t)live.grid;
        enabled = 1u;
    } else if (live.restore_grid) {
        pointer = native_ptr ? native_ptr : (uint32_t)(uintptr_t)A7R3_ZERO_GRID_1620;
        enabled = 1u;
    }
    *(volatile uint32_t *)(dest + 0x14u) = pointer;
    dest[0x18u] = enabled;
}

/* ---- Hook 4: Preview Gamma at PGAMMA_VA (0x63da8dcc) ---- */
void preview_gamma_copy(uint32_t *dest, const uint32_t *native)
{
    A7r3LiveSnapshot live;
    const uint32_t *seg = native ? (native + 96) : 0;
    unsigned i;

    record_seg(a7r3_obs_preview_seg, &a7r3_obs_preview_ok, seg);
    if (seg) {
        uint32_t prof = classify_gamma_profile(seg, native);
        a7r3_gamma_profile = prof;
        a7r3_pp_active = (prof != A7R3_GAMMA_PROF_CS_STD) ? 1u : 0u;
    }
    if (native)
        record_native_gamma(native);
    a7r3_read_snapshot(&live);
    a7r3_last_sampled[A7R3_HOOK_PREVIEW_GAMMA] = live.generation;
    a7r3_lut_active_now = lut_allowed_in_current_mode(&live) ? 1u : 0u;
    if (gamma_can_apply(&live)) {
        a7r3_gamma_applied[0]++;
        if ((live.flags & A7R3_LUT_FLAG_GAMMA_REL) && native) {
            const uint16_t *rel = (const uint16_t *)live.gamma;
            a7r3_gamma_rel_hits[0]++;
            for (i = 0u; i < 96u; i++) {
                dest[i] = (live.flags & A7R3_LUT_FLAG_GAMMA_REL177)
                    ? eval_rel_gamma177(rel, native[i])
                    : eval_rel_gamma129(rel, native[i]);
            }
            return;
        }
        for (i = 0u; i < 96u; i++)
            dest[i] = live.gamma[i];
        return;
    }
    if (live.sel && (live.mask & 4u))
        a7r3_gamma_bypassed[0]++;
    if (native) {
        for (i = 0u; i < 96u; i++)
            dest[i] = native[i];
    }
}

__attribute__((naked, noinline)) void preview_gamma_entry(void)
{
    __asm__ volatile(
        "str r0, [r7, #0x420]\n"
        "push {r0, r1, r2, r3, r12, lr}\n"
        "add r0, r7, #0x278\n"
        "mov r1, r4\n"
        "bl preview_gamma_copy\n"
        "pop {r0, r1, r2, r3, r12, lr}\n"
        "ldr r12, =0x63da8ddf\n"    /* 0x7e2dde | 1 */
        "bx r12\n"
        ".ltorg\n"
    );
}

/* ---- Hook 5: RTOS BackupRead (0x635e470c) Pure-RAM 4:3 Virtualization ---- */
int a7r3_backup_read_entry(uint32_t id, void *out_buf)
{
    uint32_t p0, p1, fn;
    unsigned int len = 0u;

    if (a7r3_aspect43_enabled && out_buf &&
        a7r3_aspect43_lookup(id, out_buf, &len)) {
        a7r3_aspect43_bk_hits++;
        return (int)len;
    }

    p0 = *(volatile uint32_t *)(uintptr_t)A7R3_BACKUP_READ_GOT_PTR;
    p1 = p0 ? *(volatile uint32_t *)(uintptr_t)(p0 + 0x14u) : 0u;
    fn = p1 ? *(volatile uint32_t *)(uintptr_t)(p1 + 0x298u) : 0u;
    if (!fn)
        return -1;
    return ((int (*)(uint32_t, void *))(uintptr_t)fn)(id, out_buf);
}

/* ---- Hook 6: Imola AVC Encode Start Param (0x639e1a4c) ---- */
__attribute__((naked, noinline))
static int video_enc_orig_trampoline(void *enc_obj, void *start_param)
{
    __asm__ volatile(
        "push {r4, r5, r6, r7, r8, lr}\n"
        "mov  r5, r0\n"
        "ldrb r3, [r0, #0x804]\n"
        "sub  sp, sp, #0x20\n"
        "ldr  r12, =0x639e1a59\n" /* 0x41ba58 | 1 */
        "bx   r12\n"
    );
}

int video_enc_param_entry(uint8_t *enc_obj, uint8_t *start_param)
{
    int ret = video_enc_orig_trampoline(enc_obj, start_param);
    uint32_t flags, mbps, gop_mode, stype;
    uint32_t off_gop_n, off_gop_m, off_prof, off_lvl, off_chroma, off_bd, off_ld, off_cd;
    uint8_t orig_prof, new_prof, new_chroma, new_bd, ebc_ld, ebc_cd;
    int is_hevc;

    if (!ret || !enc_obj || !start_param)
        return ret;

    stype = *(const volatile uint32_t *)(uintptr_t)(enc_obj + 0x6f8u);
    is_hevc = (stype == 0x0eu);
    off_gop_n  = is_hevc ? 0x96u : 0x98u;
    off_gop_m  = is_hevc ? 0x98u : 0x9au;
    off_prof   = is_hevc ? 0x9bu : 0x9fu;
    off_lvl    = is_hevc ? 0x9cu : 0xa0u;
    off_chroma = is_hevc ? 0x9eu : 0xa1u;
    off_bd     = is_hevc ? 0x9fu : 0xa2u;
    off_ld     = is_hevc ? 0xa0u : 0xa3u;
    off_cd     = is_hevc ? 0xa1u : 0xa4u;

    orig_prof  = *(const volatile uint8_t *)(uintptr_t)(start_param + off_prof);
    new_prof   = orig_prof;
    new_chroma = *(const volatile uint8_t *)(uintptr_t)(start_param + off_chroma);
    new_bd     = *(const volatile uint8_t *)(uintptr_t)(start_param + off_bd);
    ebc_ld     = *(const volatile uint8_t *)(uintptr_t)(start_param + off_ld);
    ebc_cd     = *(const volatile uint8_t *)(uintptr_t)(start_param + off_cd);
    a7r3_vid_enc_hits++;
    a7r3_vid_last_stype    = stype;
    a7r3_vid_last_w        = *(const volatile uint16_t *)(uintptr_t)(enc_obj + 0x6ecu);
    a7r3_vid_last_h        = *(const volatile uint16_t *)(uintptr_t)(enc_obj + 0x6eeu);
    a7r3_vid_last_orig_nal = *(const volatile uint32_t *)(uintptr_t)(start_param + 0xb0u);
    a7r3_vid_last_orig_lvl = *(const volatile uint8_t *)(uintptr_t)(start_param + off_lvl);
    a7r3_vid_last_orig_gop = *(const volatile uint16_t *)(uintptr_t)(start_param + off_gop_n);
    a7r3_vid_last_new_nal  = a7r3_vid_last_orig_nal;
    a7r3_vid_last_new_lvl  = a7r3_vid_last_orig_lvl;
    a7r3_vid_last_new_gop  = a7r3_vid_last_orig_gop;
    a7r3_vid_last_prof     = ((uint32_t)(ebc_ld & 0xfu) << 28) |
                             ((uint32_t)(ebc_cd & 0xfu) << 24) |
                             ((uint32_t)orig_prof << 16) |
                             ((uint32_t)new_prof << 8) |
                             ((uint32_t)(new_chroma & 0xfu) << 4) |
                             (uint32_t)(new_bd & 0xfu);

    flags = a7r3_video_cfg.flags;
    mbps = a7r3_video_cfg.bitrate_mbps;
    gop_mode = a7r3_video_cfg.gop_mode;

    if ((flags & A7R3_VID_FLAG_ENABLED) && (stype == 4u || is_hevc)) {
        int modified = 0;

        if (mbps > 0u) {
            uint32_t tar_bps, nal_bps, cpb_bits;
            uint32_t tar_v1, nal_v1, cpb_v1;
            uint32_t nal_sh = is_hevc ? 12u : 13u;
            uint32_t nal_sc = is_hevc ? 6u  : 7u;
            uint32_t cpb_sh = is_hevc ? 8u  : 9u;
            uint32_t cpb_sc = is_hevc ? 4u  : 5u;
            uint8_t cur_lvl, new_lvl;

            if (mbps < 60u)
                mbps = 60u;
            else if (mbps > 260u)
                mbps = 260u;

            /* Pure shift/mul math (no division on ARMv5TE kernel build). */
            tar_bps = (mbps - 3u) * 1000000u;
            tar_v1 = (tar_bps >> 6) - 1u;

            nal_bps = mbps * 1000000u;
            nal_v1 = (nal_bps >> nal_sh) - 1u;

            cpb_bits = (mbps + 4u) * 1000000u;
            if (cpb_bits > 192000000u)
                cpb_bits = 192000000u;
            cpb_v1 = (cpb_bits >> cpb_sh) - 1u;

            *(volatile uint32_t *)(uintptr_t)(start_param + 0xacu) = (tar_v1 << 8) | 0u;
            *(volatile uint32_t *)(uintptr_t)(start_param + 0xb0u) = (nal_v1 << 8) | nal_sc;
            *(volatile uint32_t *)(uintptr_t)(start_param + 0xb4u) = (cpb_v1 << 8) | cpb_sc;

            cur_lvl = *(const volatile uint8_t *)(uintptr_t)(start_param + off_lvl);
            new_lvl = cur_lvl;
            if (!is_hevc) {
                if (mbps > 240u && new_lvl < 52u)
                    new_lvl = 52u;
                else if (mbps > 62u && new_lvl < 51u)
                    new_lvl = 51u;
                *(volatile uint8_t *)(uintptr_t)(start_param + off_lvl) = new_lvl;
            }

            a7r3_vid_last_new_nal = *(const volatile uint32_t *)(uintptr_t)(start_param + 0xb0u);
            a7r3_vid_last_new_lvl = new_lvl;
            modified = 1;
        }

        if (gop_mode == A7R3_VID_GOP_SHORT || gop_mode == A7R3_VID_GOP_ULTRA) {
            uint16_t orig_n = *(const volatile uint16_t *)(uintptr_t)(start_param + off_gop_n);
            uint16_t orig_m = *(const volatile uint16_t *)(uintptr_t)(start_param + off_gop_m);
            if (orig_n >= 8u) {
                uint16_t new_n = (gop_mode == A7R3_VID_GOP_ULTRA) ? 6u : (uint16_t)(orig_n >> 1);
                if (new_n < 6u)
                    new_n = 6u;
                *(volatile uint16_t *)(uintptr_t)(start_param + off_gop_n) = new_n;
                if (orig_m >= orig_n) {
                    *(volatile uint16_t *)(uintptr_t)(start_param + off_gop_m) =
                        (orig_m == orig_n) ? new_n : (uint16_t)(new_n * 2u);
                }
                a7r3_vid_last_new_gop = new_n;
                modified = 1;
            }
        }

        if (flags & A7R3_VID_FLAG_CHROMA422) {
            new_prof = is_hevc ? 4u : 0x7au; /* 4=HEVC RExt, 0x7a=H.264 High 4:2:2 */
            new_chroma = 2u;                 /* chroma_format_idc = 2 (4:2:2) */
            new_bd = (flags & A7R3_VID_FLAG_BIT10) ? 1u : 0u; /* 0=8-bit, 1=10-bit */
            *(volatile uint8_t *)(uintptr_t)(start_param + off_prof)   = new_prof;
            *(volatile uint8_t *)(uintptr_t)(start_param + off_chroma) = new_chroma;
            *(volatile uint8_t *)(uintptr_t)(start_param + off_bd)     = new_bd;
            if (new_bd != 0u) {
                ebc_ld = 4u; /* 10-bit 4:2:2 EbcModeLD */
                ebc_cd = (a7r3_vid_last_w > 1920u) ? 6u : 4u; /* 4K test (4,6); 1080p (4,4) */
                *(volatile uint8_t *)(uintptr_t)(start_param + off_ld) = ebc_ld;
                *(volatile uint8_t *)(uintptr_t)(start_param + off_cd) = ebc_cd;
            }
            a7r3_vid_last_prof = ((uint32_t)(ebc_ld & 0xfu) << 28) |
                                 ((uint32_t)(ebc_cd & 0xfu) << 24) |
                                 ((uint32_t)orig_prof << 16) |
                                 ((uint32_t)new_prof << 8) |
                                 ((uint32_t)(new_chroma & 0xfu) << 4) |
                                 (uint32_t)(new_bd & 0xfu);
            modified = 1;
        }

        if (modified)
            a7r3_vid_enc_applied++;
        if (a7r3_vid_last_w > 1920u) {
            a7r3_vid_big_info[0] = stype; a7r3_vid_big_info[1] = a7r3_vid_last_w;
            a7r3_vid_big_info[2] = a7r3_vid_last_h; a7r3_vid_big_info[3] = orig_prof;
            a7r3_vid_big_info[4] = a7r3_vid_last_prof; a7r3_vid_big_info[5]++;
        }
    }

    return ret;
}

/* ---- Hook 6c: ImolaCreateCh (0x639cc1bc): 4K 8-bit 4:2:2 channel setup ---- */
__attribute__((naked, noinline))
static int video_cch_orig_trampoline(void *ch_ctx, uint8_t *param, uint32_t mode)
{
    __asm__ volatile(
        "push {r4, r5, r6, r7, r8, r9, r10, r11, lr}\n"
        "mov  r5, r1\n"
        "sub  sp, sp, #0x34\n"
        "mov  r10, r2\n"
        "ldr  r0, [r1, #0x14]\n"
        "ldr  r12, =0x639cc1c9\n" /* 0x639cc1c8 | 1 */
        "bx   r12\n"
    );
}

int video_cch_entry(void *ch_ctx, uint8_t *param, uint32_t mode)
{
    int ret;
    uint16_t w = 0u, h = 0u;
    uint8_t bd = 0u, chroma = 0u, codec = 0u, ld = 0u, cd = 0u, dpb = 0u, new_chroma = 0u;
    uint32_t frm_sz = 0u;

    if (param) {
        uint32_t flags = a7r3_video_cfg.flags;
        w      = *(const volatile uint16_t *)(uintptr_t)(param + 2u);
        h      = *(const volatile uint16_t *)(uintptr_t)(param + 4u);
        bd     = *(const volatile uint8_t *)(uintptr_t)(param + 6u);
        chroma = *(const volatile uint8_t *)(uintptr_t)(param + 7u);
        codec  = *(const volatile uint8_t *)(uintptr_t)(param + 8u);
        ld     = *(const volatile uint8_t *)(uintptr_t)(param + 0xau);
        cd     = *(const volatile uint8_t *)(uintptr_t)(param + 0xbu);
        dpb    = *(const volatile uint8_t *)(uintptr_t)(param + 0xcu);
        frm_sz = *(const volatile uint32_t *)(uintptr_t)(param + 0x18u);
        new_chroma = chroma;

        if ((flags & (A7R3_VID_FLAG_ENABLED | A7R3_VID_FLAG_CHROMA422)) ==
                (A7R3_VID_FLAG_ENABLED | A7R3_VID_FLAG_CHROMA422) &&
            w >= 1920u && chroma == 1u) {
            *(volatile uint8_t *)(uintptr_t)(param + 7u) = 2u;
            new_chroma = 2u;
            if (flags & A7R3_VID_FLAG_BIT10) {
                *(volatile uint8_t *)(uintptr_t)(param + 6u) = 1u;   /* BitDepth = 10-bit */
                *(volatile uint8_t *)(uintptr_t)(param + 0xau) = 4u; /* EbcModeLD = 4 */
                *(volatile uint8_t *)(uintptr_t)(param + 0xbu) = (w > 1920u) ? 6u : 4u; /* 4K: 6 (fits 100M FrmBuf), 1080p: 4 */
                new_chroma = 0x12u;
            }
        }
    }

    ret = video_cch_orig_trampoline(ch_ctx, param, mode);

    if (param && (w >= 1920u || a7r3_vid_cch_info[5] == 0u)) {
        a7r3_vid_cch_info[0] = ((uint32_t)w << 16) | (uint32_t)h;
        a7r3_vid_cch_info[1] = ((uint32_t)bd << 24) |
                               ((uint32_t)chroma << 16) |
                               ((uint32_t)codec << 8) |
                               (uint32_t)dpb;
        a7r3_vid_cch_info[2] = ((uint32_t)ld << 8) | (uint32_t)cd;
        a7r3_vid_cch_info[3] = frm_sz;
        a7r3_vid_cch_info[4] = (uint32_t)new_chroma | (((uint32_t)ret & 0xffu) << 8);
        a7r3_vid_cch_info[5]++;
    }
    return ret;
}

/* ---- Hook 6b: Imola set_config_param (0x639e2608): 4K XAVC S AVC -> HEVC ---- */
volatile uint32_t a7r3_hevc_active;

__attribute__((naked, noinline))
static int video_cfg_orig_trampoline(void *enc_obj, const void *cfg_in)
{
    __asm__ volatile(
        "push {r4, r5, r6, r7, r8, r9, lr}\n"
        "mov  r4, r0\n"
        "add  r0, r0, #0x6e0\n"
        "sub  sp, sp, #0x24\n"
        "ldr  r12, =0x639e2615\n" /* 0x41c614 | 1 */
        "bx   r12\n"
    );
}

int video_cfg_param_entry(uint8_t *enc_obj, const uint8_t *cfg_in)
{
    uint8_t local_cfg[0x88] __attribute__((aligned(4)));
    uint32_t stype, fps_idx, br_idx, new_br, flags;
    uint16_t w, h;
    unsigned int i;
    int ret;

    flags = a7r3_video_cfg.flags;
    if (!enc_obj || !cfg_in ||
        (flags & (A7R3_VID_FLAG_ENABLED | A7R3_VID_FLAG_HEVC)) !=
            (A7R3_VID_FLAG_ENABLED | A7R3_VID_FLAG_HEVC)) {
        a7r3_hevc_active = 0u;
        return video_cfg_orig_trampoline(enc_obj, cfg_in);
    }

    stype   = *(const volatile uint32_t *)(uintptr_t)(cfg_in + 0x14u);
    w       = *(const volatile uint16_t *)(uintptr_t)(cfg_in + 0x08u);
    h       = *(const volatile uint16_t *)(uintptr_t)(cfg_in + 0x0au);
    fps_idx = *(const volatile uint32_t *)(uintptr_t)(cfg_in + 0x20u);
    br_idx  = *(const volatile uint32_t *)(uintptr_t)(cfg_in + 0x34u);

    if (stype != 4u) {
        a7r3_hevc_active = 0u;
        return video_cfg_orig_trampoline(enc_obj, cfg_in);
    }
    if (w == 3840u && h == 2160u && (fps_idx == 2u || fps_idx == 3u) &&
        (br_idx == 0x0bu || br_idx == 0x0cu)) {
        new_br = 0x0cu; /* 4K 30p/25p HEVC_MP4 60M row */
    } else if (w == 1920u && h == 1080u && (fps_idx == 0u || fps_idx == 1u)) {
        new_br = 0x0du; /* 1080p 60p/50p HEVC_MP4 50M row */
    } else {
        a7r3_hevc_active = 0u;
        return video_cfg_orig_trampoline(enc_obj, cfg_in);
    }

    for (i = 0u; i < 0x88u; i++)
        local_cfg[i] = cfg_in[i];
    *(volatile uint32_t *)(uintptr_t)(local_cfg + 0x14u) = 0x0eu; /* HEVC_MP4 */
    *(volatile uint32_t *)(uintptr_t)(local_cfg + 0x34u) = new_br;

    ret = video_cfg_orig_trampoline(enc_obj, local_cfg);
    if (*(const volatile uint32_t *)(uintptr_t)(enc_obj + 0x7e4u) == 0u) {
        /* No HEVC config row: fall back to the stock AVC configuration. */
        a7r3_hevc_active = 0u;
        return video_cfg_orig_trampoline(enc_obj, cfg_in);
    }
    a7r3_hevc_active = 1u;
    return ret;
}

/* ---- Hook 7-9: 1080p Sensor Oversampling (FF 4K / S35 5K) ---- */
__attribute__((naked, noinline))
static uint32_t video_dm_pal_orig_trampoline(uint32_t is_apsc, uint32_t r1, uint32_t r2,
                                             uint32_t movie_size, uint32_t arg4)
{
    __asm__ volatile(
        "push {r3, r4, r5, r6, r7, lr}\n"
        "mov  r5, r1\n"
        "ldr  r4, =0x647274f8\n"
        "mov  r6, r2\n"
        "ldr  r7, [sp, #0x18]\n"
        "ldr  r12, =0x639284b9\n" /* 0x3624b8 | 1 */
        "bx   r12\n"
    );
}

__attribute__((naked, noinline))
static uint32_t video_dm_ntsc_orig_trampoline(uint32_t is_apsc, uint32_t r1, uint32_t r2,
                                              uint32_t movie_size, uint32_t arg4, uint32_t arg5)
{
    __asm__ volatile(
        "push {r3, r4, r5, r6, r7, lr}\n"
        "mov  r6, r2\n"
        "ldr  r4, =0x647274f8\n"
        "mov  r5, r1\n"
        "ldr  r7, [sp, #0x18]\n"
        "ldr  r12, =0x6392858d\n" /* 0x36258c | 1 */
        "bx   r12\n"
    );
}

__attribute__((naked, noinline))
static uint32_t video_dm_24p_orig_trampoline(uint32_t is_apsc, uint32_t r1, uint32_t r2,
                                             uint32_t movie_size, uint32_t arg4)
{
    __asm__ volatile(
        "push {r3, r4, r5, lr}\n"
        "mov  r4, r2\n"
        "ldr  r5, [sp, #0x10]\n"
        "cmp  r0, #0\n"
        "ldrne r12, =0x63d2b8db\n" /* 0x7658da | 1 */
        "bxne r12\n"
        "cmp  r3, #4\n"
        "ldrne r12, =0x63d2b8e7\n" /* 0x7658e6 | 1 */
        "bxne r12\n"
        "ldr  r12, =0x63d2b897\n"  /* 0x765896 | 1 */
        "bx   r12\n"
    );
}

static uint32_t pick_oversample_apsc(uint32_t orig_is_apsc, uint32_t os_mode)
{
    if (os_mode == A7R3_VID_OS_FF4K)
        return 0u;
    if (os_mode == A7R3_VID_OS_S35_5K)
        return 1u;
    return orig_is_apsc ? 1u : 0u;
}

uint32_t video_dm_pal_entry(uint32_t is_apsc, uint32_t r1, uint32_t r2,
                            uint32_t movie_size, uint32_t arg4)
{
    uint32_t orig_dm = video_dm_pal_orig_trampoline(is_apsc, r1, r2, movie_size, arg4);
    uint32_t flags = a7r3_video_cfg.flags;
    uint32_t os = a7r3_video_cfg.oversample;
    uint32_t new_dm = orig_dm;

    a7r3_vid_dm_hits++;
    a7r3_vid_last_dm_kind = 1u;
    a7r3_vid_last_dm_msize = movie_size;
    a7r3_vid_last_dm_orig = orig_dm;

    if ((flags & A7R3_VID_FLAG_ENABLED) && os != A7R3_VID_OS_OFF && movie_size != 4u) {
        uint32_t eff_apsc = pick_oversample_apsc(is_apsc, os);
        new_dm = video_dm_pal_orig_trampoline(eff_apsc, r1, r2, 4u, arg4);
        a7r3_vid_dm_applied++;
    }
    a7r3_vid_last_dm_new = new_dm;
    return new_dm;
}

uint32_t video_dm_ntsc_entry(uint32_t is_apsc, uint32_t r1, uint32_t r2,
                             uint32_t movie_size, uint32_t arg4, uint32_t arg5)
{
    uint32_t orig_dm = video_dm_ntsc_orig_trampoline(is_apsc, r1, r2, movie_size, arg4, arg5);
    uint32_t flags = a7r3_video_cfg.flags;
    uint32_t os = a7r3_video_cfg.oversample;
    uint32_t new_dm = orig_dm;

    a7r3_vid_dm_hits++;
    a7r3_vid_last_dm_kind = 2u;
    a7r3_vid_last_dm_msize = movie_size;
    a7r3_vid_last_dm_orig = orig_dm;

    if ((flags & A7R3_VID_FLAG_ENABLED) && os != A7R3_VID_OS_OFF && movie_size != 4u) {
        uint32_t eff_apsc = pick_oversample_apsc(is_apsc, os);
        new_dm = video_dm_ntsc_orig_trampoline(eff_apsc, r1, r2, 4u, arg4, arg5);
        a7r3_vid_dm_applied++;
    }
    a7r3_vid_last_dm_new = new_dm;
    return new_dm;
}

uint32_t video_dm_24p_entry(uint32_t is_apsc, uint32_t r1, uint32_t r2,
                            uint32_t movie_size, uint32_t arg4)
{
    uint32_t orig_dm = video_dm_24p_orig_trampoline(is_apsc, r1, r2, movie_size, arg4);
    uint32_t flags = a7r3_video_cfg.flags;
    uint32_t os = a7r3_video_cfg.oversample;
    uint32_t new_dm = orig_dm;

    a7r3_vid_dm_hits++;
    a7r3_vid_last_dm_kind = 3u;
    a7r3_vid_last_dm_msize = movie_size;
    a7r3_vid_last_dm_orig = orig_dm;

    if ((flags & A7R3_VID_FLAG_ENABLED) && os != A7R3_VID_OS_OFF && movie_size != 4u) {
        uint32_t eff_apsc = pick_oversample_apsc(is_apsc, os);
        if (eff_apsc == 0u)
            new_dm = video_dm_24p_orig_trampoline(0u, r1, r2, 4u, arg4);
        else
            new_dm = video_dm_ntsc_orig_trampoline(1u, r1, r2, 4u, arg4, 0u);
        a7r3_vid_dm_applied++;
    }
    a7r3_vid_last_dm_new = new_dm;
    return new_dm;
}

/* ---- Hook 12: Movie NR Block 1 NR::CalcOnOff (0x63996930) ---- */
__attribute__((naked, noinline))
static void video_nrmov_orig_trampoline(uint8_t *out6, const uint8_t *param)
{
    __asm__ volatile(
        "ldr  r2, [r1, #0x5c]\n"
        "push {r3, r4, r5, r6, r7, lr}\n"
        "ldr  r3, =0x647274f8\n"
        "mov  r4, r0\n"
        "cmp  r2, #7\n"
        "ldr  r12, =0x6399693d\n" /* 0x6399693c | 1: bhi.w 0x63996a7e */
        "bx   r12\n"
        ".ltorg\n"
    );
}

void video_nrmov_entry(uint8_t *out6, const uint8_t *param)
{
    video_nrmov_orig_trampoline(out6, param);
    a7r3_vid_nrmov_hits++;

    if ((a7r3_video_cfg.flags & A7R3_VID_FLAG_NR_MOV) && out6 && param) {
        uint32_t api_idx = *(const volatile uint32_t *)(uintptr_t)(param + 0x5cu);
        if (api_idx <= 7u && (((1u << api_idx) & 0x94u) != 0u)) {
            unsigned int i;
            for (i = 0u; i < 6u; i++)
                out6[i] = 0u;
            a7r3_vid_nrmov_applied++;
        }
    }
}

/* ---- Hook 13: Movie NR Block 2 CAMNRSTL::CalcOnOff (0x6398f754) ---- */
__attribute__((naked, noinline))
static void video_nrstl_orig_trampoline(uint8_t *out8, uint8_t *out4, const uint8_t *param)
{
    __asm__ volatile(
        "push {r4, r5, r6, r7, r8, lr}\n"
        "mov  r6, r1\n"
        "ldr  r1, [r2, #0x44]\n"
        "mov  r4, r2\n"
        "ldr  r3, =0x647274f8\n"
        "mov  r5, r0\n"
        "sub  r2, r1, #1\n"
        "ldr  r12, =0x6398f767\n" /* 0x6398f766 | 1: cmp r2, #6; bhi.w; tbb */
        "bx   r12\n"
        ".ltorg\n"
    );
}

void video_nrstl_entry(uint8_t *out8, uint8_t *out4, const uint8_t *param)
{
    video_nrstl_orig_trampoline(out8, out4, param);
    a7r3_vid_nrstl_hits++;

    if ((a7r3_video_cfg.flags & A7R3_VID_FLAG_NR_STL) && out8 && out4 && param) {
        uint32_t api_idx = *(const volatile uint32_t *)(uintptr_t)(param + 0x44u);
        /* Strictly only Movie ApiIdx == 2; leave Still Photo ApiIdx == 1 untouched. */
        if (api_idx == 2u) {
            unsigned int i;
            for (i = 0u; i < 8u; i++)
                out8[i] = 0u;
            for (i = 0u; i < 4u; i++)
                out4[i] = 0u;
            a7r3_vid_nrstl_applied++;
        }
    }
}

/* ---- Hook 11: STAPLE Feature Binding (Human Face vs Animal) at 0x63b03bd0 ---- */
void a7r3_staple_feat_c(uint32_t fc_top, uint32_t msg)
{
    a7r3_staple_bind_feature_c(fc_top, msg, &a7r3_staple_human_hits, &a7r3_staple_animal_hits);
}

__attribute__((naked, noinline)) void a7r3_staple_feat_entry(void)
{
    __asm__ volatile(
        "push {r0-r3, r12, lr}\n"
        "mov  r0, r5\n"
        "mov  r1, r4\n"
        "bl   a7r3_staple_feat_c\n"
        "pop  {r0-r3, r12, lr}\n"
        "mov  r0, sp\n"
        "ldr  r12, =0x63b03be1\n"   /* StartMonObject_STAPLE next instr: 0x63b03be0 | 1 */
        "bx   r12\n"
        ".ltorg\n"
    );
}
