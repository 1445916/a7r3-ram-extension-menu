/* Stage 2: Pure-RAM 4-pipeline Custom LUT kernel module for Sony A7R3 v3.10. */
#include <stdint.h>
#include "a7r3_fl4_abi.h"
#include "a7r3_fl4_data.h"
#include "a7r3_bulb14_data.h"
#include "a7r3_aspect43_data.h"
#include "a7r3_staple_data.h"

/* Verified A7R3 v3.10 av-cam.bin (base 0x635c6000) hook addresses */
#define COORD_VA        0x63d7dd12u
#define GRID_VA         0x63d80826u
#define PGAMMA_VA       0x63da8dccu
#define GAMMA_SITE_VA   0x63db22d8u
#define GAMMA_CAVE_VA   0x63db7984u
#define VID_ENC_VA      0x639e1a4cu
#define VID_CFG_VA      0x639e2608u
#define VID_CCH_VA      0x639cc1bcu
#define VID_DM_PAL_VA   0x639284acu
#define VID_DM_NTSC_VA  0x63928580u
#define VID_DM_24P_VA   0x63d2b88au
#define VID_NRMOV_VA    0x63996930u
#define VID_NRSTL_VA    0x6398f754u
#define A7R3_LEXP_S2_OFF_VA     0x638d1b94u
#define A7R3_LEXP_S2_OFF_ORIG   0xb9bcu
#define A7R3_LEXP_S2_OFF_PATCH  0xe017u
#define A7R3_LEXP_S2_ON_VA      0x638d1c36u
#define A7R3_LEXP_S2_ON_ORIG    0xb328u
#define A7R3_LEXP_S2_ON_PATCH   0xe025u

#define NR_WRITE      4u
#define FD_SEL        A7R3_LUT_FD_SEL
#define FD_MASK       A7R3_LUT_FD_MASK
#define FD_STAT       A7R3_LUT_FD_STAT
#define FD_ADJ        A7R3_LUT_FD_ADJ
#define FD_TONE       A7R3_LUT_FD_TONE

static uint32_t bank_grids[2][405] __attribute__((aligned(16)));
static A7r3BankPacket bank_rx __attribute__((aligned(16)));

static volatile A7r3LiveSnapshot snapshots[2];
static volatile uint32_t generation;
static volatile uint32_t load_busy;
volatile uint32_t a7r3_last_sampled[A7R3_HOOK_COUNT];
volatile uint32_t a7r3_obs_preview_seg[9];
volatile uint32_t a7r3_obs_photo_seg[9];
volatile uint32_t a7r3_obs_preview_ok;
volatile uint32_t a7r3_obs_photo_ok;
volatile uint32_t a7r3_pp_active;
volatile uint32_t a7r3_gamma_applied[2];
volatile uint32_t a7r3_gamma_bypassed[2];
volatile uint32_t a7r3_obs_preview_native[96];
volatile uint32_t a7r3_obs_preview_nat_ok;
volatile int16_t  a7r3_obs_stock_mat[9];
volatile uint32_t a7r3_obs_stock_mat_ok;
volatile int16_t  a7r3_obs_stock_coef[8];
volatile uint32_t a7r3_obs_stock_coef_ok;
volatile uint32_t a7r3_obs_grid_en;
volatile uint32_t a7r3_obs_grid_ptr;
volatile uint32_t a7r3_gamma_rel_hits[2];
volatile uint32_t a7r3_gamma_profile;
volatile uint32_t a7r3_lut_active_now;
extern volatile uint32_t a7r3_mat_mul_hits;
extern volatile uint32_t a7r3_mat_restore_hits;

static unsigned long (*fn_copy_from_user)(void *, const void *, unsigned long);
static int (*fn_capable)(int);

extern unsigned long kallsyms_lookup_name(const char *name);
extern int printk(const char *fmt, ...);
extern int stop_machine(int (*fn)(void *), void *data, const void *cpus);
extern void on_each_cpu(void (*func)(void *), void *info, int wait);

extern void stub_entry(void);
extern void photo_gamma_entry(void);
extern void preview_gamma_entry(void);
extern void grid_adapter_entry(uint8_t *dest, const uint8_t *compact);
extern int a7r3_backup_read_entry(uint32_t id, void *out_buf);
extern int video_enc_param_entry(uint8_t *enc_obj, uint8_t *start_param);
extern int video_cfg_param_entry(uint8_t *enc_obj, const uint8_t *cfg_in);
extern int video_cch_entry(void *ch_ctx, uint8_t *param, uint32_t mode);
extern volatile uint32_t a7r3_hevc_active;
extern uint32_t video_dm_pal_entry(uint32_t is_apsc, uint32_t r1, uint32_t r2,
                                   uint32_t movie_size, uint32_t arg4);
extern uint32_t video_dm_ntsc_entry(uint32_t is_apsc, uint32_t r1, uint32_t r2,
                                    uint32_t movie_size, uint32_t arg4, uint32_t arg5);
extern uint32_t video_dm_24p_entry(uint32_t is_apsc, uint32_t r1, uint32_t r2,
                                   uint32_t movie_size, uint32_t arg4);
extern void video_nrmov_entry(uint8_t *out6, const uint8_t *param);
extern void video_nrstl_entry(uint8_t *out8, uint8_t *out4, const uint8_t *param);

extern volatile uint32_t a7r3_vid_enc_hits;
extern volatile uint32_t a7r3_vid_enc_applied;
extern volatile uint32_t a7r3_vid_last_stype;
extern volatile uint32_t a7r3_vid_last_w;
extern volatile uint32_t a7r3_vid_big_info[6];
extern volatile uint32_t a7r3_vid_cch_info[6];
extern volatile uint32_t a7r3_vid_last_h;
extern volatile uint32_t a7r3_vid_last_orig_nal;
extern volatile uint32_t a7r3_vid_last_new_nal;
extern volatile uint32_t a7r3_vid_last_orig_lvl;
extern volatile uint32_t a7r3_vid_last_new_lvl;
extern volatile uint32_t a7r3_vid_last_orig_gop;
extern volatile uint32_t a7r3_vid_last_new_gop;
extern volatile uint32_t a7r3_vid_last_prof;
extern volatile uint32_t a7r3_vid_dm_hits;
extern volatile uint32_t a7r3_vid_dm_applied;
extern volatile uint32_t a7r3_vid_last_dm_kind;
extern volatile uint32_t a7r3_vid_last_dm_msize;
extern volatile uint32_t a7r3_vid_last_dm_orig;
extern volatile uint32_t a7r3_vid_last_dm_new;
extern volatile uint32_t a7r3_vid_nrmov_hits;
extern volatile uint32_t a7r3_vid_nrmov_applied;
extern volatile uint32_t a7r3_vid_nrstl_hits;
extern volatile uint32_t a7r3_vid_nrstl_applied;
extern void a7r3_staple_feat_entry(void);
extern volatile uint32_t a7r3_staple_human_hits;
extern volatile uint32_t a7r3_staple_animal_hits;

static uint32_t *syscall_table;
static uint32_t orig_write;
static volatile int bulb14_state = -1;
volatile uint32_t a7r3_aspect43_enabled;
volatile uint32_t a7r3_aspect43_bk_hits;
static volatile int aspect43_state = -1;
static int aspect43_bk_hooked;
static int aspect43_bc_saved;
static uint32_t aspect43_bc_orig[3];
static unsigned char backup_read_patch[12];

volatile A7r3VideoConfig a7r3_video_cfg;
static volatile int video_hooks_state = -1;
static volatile int vid_nr_hooks_state = -1;
static unsigned char vid_enc_patch[12];
static unsigned char vid_cfg_patch[12];
static unsigned char vid_cch_patch[12];
static unsigned char vid_dm_pal_patch[12];
static unsigned char vid_dm_ntsc_patch[12];
static unsigned char vid_dm_24p_patch[12];
static unsigned char vid_nrmov_patch[12];
static unsigned char vid_nrstl_patch[12];
static unsigned char staple_feat_patch[A7R3_STAPLE_FEAT_LEN];
static volatile int staple_state = -1;
static int longexp_state = -1;

static const unsigned char vid_enc_orig[12] = {
    0x2d, 0xe9, 0xf0, 0x41, 0x05, 0x46, 0x90, 0xf8, 0x04, 0x38, 0x88, 0xb0
};
static const unsigned char vid_cfg_orig[12] = {
    0x2d, 0xe9, 0xf0, 0x43, 0x04, 0x46, 0x00, 0xf5, 0xdc, 0x60, 0x89, 0xb0
};
static const unsigned char vid_cch_orig[12] = {
    0x2d, 0xe9, 0xf0, 0x4f, 0x0d, 0x46, 0x8d, 0xb0, 0x92, 0x46, 0x48, 0x69
};
static const unsigned char vid_dm_pal_orig[12] = {
    0xf8, 0xb5, 0x0d, 0x46, 0x31, 0x4c, 0x16, 0x46, 0x06, 0x9f, 0x7c, 0x44
};
static const unsigned char vid_dm_ntsc_orig[12] = {
    0xf8, 0xb5, 0x16, 0x46, 0x47, 0x4c, 0x0d, 0x46, 0x06, 0x9f, 0x7c, 0x44
};
static const unsigned char vid_dm_24p_orig[12] = {
    0x38, 0xb5, 0x14, 0x46, 0x04, 0x9d, 0x18, 0xbb, 0x04, 0x2b, 0x27, 0xd1
};
static const unsigned char vid_nrmov_orig[12] = {
    0xca, 0x6d, 0xf8, 0xb5, 0x07, 0x2a, 0x58, 0x4b, 0x04, 0x46, 0x7b, 0x44
};
static const unsigned char vid_nrstl_orig[12] = {
    0x2d, 0xe9, 0xf0, 0x41, 0x0e, 0x46, 0x51, 0x6c, 0x14, 0x46, 0x79, 0x4b
};

static void invalidate_instructions(void *arg);
static int bytes_equal(const unsigned char *a, const unsigned char *b, unsigned int n);
static void flush_line(unsigned long addr);

static int bulb14_probe_live(void)
{
    const unsigned char *live = (const unsigned char *)(uintptr_t)A7R3_BULB14_VA;
    if (a7r3_bulb14_bytes_eq(live, A7R3_BULB14_ORIG, A7R3_BULB14_LEN))
        return 0;
    if (a7r3_bulb14_bytes_eq(live, A7R3_BULB14_PATCH, A7R3_BULB14_LEN))
        return 1;
    return -1;
}

static int do_bulb14_toggle(void *arg)
{
    int want_on = *(const int *)arg;
    const unsigned char *live = (const unsigned char *)(uintptr_t)A7R3_BULB14_VA;
    const unsigned char *target = want_on ? A7R3_BULB14_PATCH : A7R3_BULB14_ORIG;
    int cur = bulb14_probe_live();

    if (cur < 0)
        return -22;
    if (cur == want_on)
        return 0;

    a7r3_bulb14_write_halfwords(want_on);
    a7r3_bulb14_flush_caches();
    if (!a7r3_bulb14_bytes_eq(live, target, A7R3_BULB14_LEN)) {
        a7r3_bulb14_write_halfwords(cur);
        a7r3_bulb14_flush_caches();
        return -5;
    }
    return 0;
}

static long bulb14_control(unsigned long cmd)
{
    int want_on, ret;

    if (cmd == A7R3_BULB14_CMD_QUERY) {
        int s = bulb14_probe_live();
        bulb14_state = s;
        return (s >= 0) ? (long)s : -19L;
    }
    if (cmd != A7R3_BULB14_CMD_OFF && cmd != A7R3_BULB14_CMD_ON)
        return -22L;
    if (!fn_capable(21)) /* CAP_SYS_ADMIN */
        return -1L;
    want_on = (cmd == A7R3_BULB14_CMD_ON) ? 1 : 0;
    ret = stop_machine(do_bulb14_toggle, &want_on, 0);
    if (ret != 0)
        return (long)ret;
    on_each_cpu(invalidate_instructions, 0, 1);
    bulb14_state = want_on;
    printk("a7r3_fl4: bulb14=%d\n", bulb14_state);
    return (long)bulb14_state;
}

static void flush_aspect43_caches(void)
{
    flush_line(A7R3_SA_ASPECT_VA);
    flush_line(A7R3_SA_ASPECT_VA + A7R3_SA_ASPECT_LEN - 1u);
    flush_line(A7R3_BACKUP_READ_VA);
    flush_line(A7R3_BACKUP_READ_VA + 11u);
    flush_line(A7R3_BASECROP_43_VA);
    flush_line(A7R3_BASECROP_43_VA + A7R3_BASECROP_43_LEN - 1u);
    __asm__ volatile(".inst 0xf57ff04f" ::: "memory"); /* dsb */
    __asm__ volatile("mcr p15, 0, %0, c7, c1, 0" :: "r"(0) : "memory"); /* ICIALLUIS */
    __asm__ volatile(".inst 0xf57ff04f\n\t.inst 0xf57ff06f" ::: "memory"); /* dsb; isb */
}

static int aspect43_probe_live(void)
{
    const unsigned char *sa = (const unsigned char *)(uintptr_t)A7R3_SA_ASPECT_VA;
    const unsigned char *bk = (const unsigned char *)(uintptr_t)A7R3_BACKUP_READ_VA;
    const volatile uint32_t *bc = (const volatile uint32_t *)(uintptr_t)A7R3_BASECROP_43_VA;
    int sa_patched = 0;
    int bk_ok = 0;
    unsigned int i;

    if (bytes_equal(sa, A7R3_SA_ASPECT_ORIG, A7R3_SA_ASPECT_LEN))
        sa_patched = 0;
    else if (bytes_equal(sa, A7R3_SA_ASPECT_PATCH, A7R3_SA_ASPECT_LEN))
        sa_patched = 1;
    else
        return -1;

    for (i = 0u; i < 3u; i++) {
        if (bc[i * 2u] != A7R3_BASECROP_43_IDS[i])
            return -1;
    }

    if (bytes_equal(bk, A7R3_BACKUP_READ_ORIG, A7R3_BACKUP_READ_LEN)) {
        bk_ok = 1;
    } else if (bytes_equal(bk, backup_read_patch, 12u) &&
               bytes_equal(bk + 12u, A7R3_BACKUP_READ_ORIG + 12u, A7R3_BACKUP_READ_LEN - 12u)) {
        bk_ok = 1;
        aspect43_bk_hooked = 1;
    }
    if (!bk_ok)
        return -1;

    return (sa_patched && a7r3_aspect43_enabled) ? 1 : 0;
}

static int do_aspect43_toggle(void *arg)
{
    int want_on = *(const int *)arg;
    volatile uint32_t *bc = (volatile uint32_t *)(uintptr_t)A7R3_BASECROP_43_VA;
    volatile unsigned char *bk_dst = (volatile unsigned char *)(uintptr_t)A7R3_BACKUP_READ_VA;
    int cur = aspect43_probe_live();
    unsigned int i;

    if (cur < 0)
        return -22;

    if (!aspect43_bc_saved) {
        for (i = 0u; i < 3u; i++)
            aspect43_bc_orig[i] = bc[i * 2u + 1u];
        aspect43_bc_saved = 1;
    }

    if (want_on) {
        if (!aspect43_bk_hooked) {
            for (i = 0u; i < 12u; i++)
                bk_dst[i] = backup_read_patch[i];
            if (!bytes_equal((const unsigned char *)(uintptr_t)A7R3_BACKUP_READ_VA,
                             backup_read_patch, 12u)) {
                for (i = 0u; i < 12u; i++)
                    bk_dst[i] = A7R3_BACKUP_READ_ORIG[i];
                flush_aspect43_caches();
                return -5;
            }
            aspect43_bk_hooked = 1;
        }
        *(volatile uint16_t *)(uintptr_t)A7R3_SA_ASPECT_HW_VA = A7R3_SA_ASPECT_HW_PATCH;
        for (i = 0u; i < 3u; i++)
            bc[i * 2u + 1u] = A7R3_BASECROP_43_DIMS[i];
        a7r3_aspect43_enabled = 1u;
    } else {
        a7r3_aspect43_enabled = 0u;
        *(volatile uint16_t *)(uintptr_t)A7R3_SA_ASPECT_HW_VA = A7R3_SA_ASPECT_HW_ORIG;
        for (i = 0u; i < 3u; i++)
            bc[i * 2u + 1u] = aspect43_bc_orig[i];
    }

    flush_aspect43_caches();
    return 0;
}

static long aspect43_control(unsigned long cmd)
{
    int want_on, ret;

    if (cmd == A7R3_ASPECT43_CMD_QUERY) {
        int s = aspect43_probe_live();
        aspect43_state = s;
        return (s >= 0) ? (long)s : -19L;
    }
    if (cmd != A7R3_ASPECT43_CMD_OFF && cmd != A7R3_ASPECT43_CMD_ON)
        return -22L;
    if (!fn_capable(21)) /* CAP_SYS_ADMIN */
        return -1L;
    want_on = (cmd == A7R3_ASPECT43_CMD_ON) ? 1 : 0;
    ret = stop_machine(do_aspect43_toggle, &want_on, 0);
    if (ret != 0)
        return (long)ret;
    on_each_cpu(invalidate_instructions, 0, 1);
    aspect43_state = want_on;
    printk("a7r3_fl4: aspect43=%d bk_hooked=%d\n", aspect43_state, aspect43_bk_hooked);
    return (long)aspect43_state;
}

static void k_copy(void *dst, const void *src, unsigned long n)
{
    volatile uint8_t *d = (volatile uint8_t *)dst;
    const volatile uint8_t *s = (const volatile uint8_t *)src;
    unsigned long i;
    for (i = 0; i < n; i++)
        d[i] = s[i];
}

void *memcpy(void *dst, const void *src, size_t n)
{
    k_copy(dst, src, (unsigned long)n);
    return dst;
}

static inline void data_barrier(void)
{
    __asm__ volatile(".inst 0xf57ff05b" ::: "memory"); /* dmb ish */
}

static int try_lock_writer(void)
{
    uint32_t old, failed;
    do {
        __asm__ volatile(
            ".arch armv7-a\n"
            "ldrex %0, [%2]\n"
            "cmp %0, #0\n"
            "bne 1f\n"
            "strex %1, %3, [%2]\n"
            "b 2f\n"
            "1: clrex\n"
            "2:\n"
            ".arch armv5te\n"
            : "=&r"(old), "=&r"(failed)
            : "r"(&load_busy), "r"(1u)
            : "cc", "memory");
        if (old)
            return 0;
    } while (failed);
    data_barrier();
    return 1;
}

void a7r3_read_snapshot(A7r3LiveSnapshot *snapshot)
{
    uint32_t observed;
    uint8_t *dest = (uint8_t *)snapshot;
    do {
        const volatile uint8_t *source;
        unsigned int i;
        observed = generation;
        data_barrier();
        source = (const volatile uint8_t *)&snapshots[observed & 1u];
        for (i = 0; i < sizeof(*snapshot); i++)
            dest[i] = source[i];
        data_barrier();
    } while (observed != generation);
}

static void publish_off(uint32_t mask)
{
    uint32_t next = generation + 1u;
    volatile A7r3LiveSnapshot *out = &snapshots[next & 1u];
    unsigned int i;

    out->generation = next;
    out->sel = 0u;
    out->mask = mask & 15u;
    out->flags = 0u;
    out->tone_low = 0;
    out->tone_high = 0;
    out->fade_floor = 0u;
    out->strength10 = 10u;
    out->restore_grid = snapshots[generation & 1u].restore_grid;
    for (i = 0u; i < 9u; i++)
        out->matrix[i] = ((i & 3u) == 0u) ? 1024 : 0;
    for (i = 0u; i < 8u; i++)
        out->coef[i] = (i < 4u) ? 0 : 128;
    for (i = 0u; i < 96u; i++)
        out->gamma[i] = A7R3_STOCK_GAMMA[i];
    out->grid = A7R3_ZERO_GRID_1620;
    data_barrier();
    generation = next;
    a7r3_lut_active_now = 0u;
}

static void publish_bank(const A7r3BankPacket *pkt)
{
    uint32_t next = generation + 1u;
    uint32_t slot = next & 1u;
    volatile A7r3LiveSnapshot *out = &snapshots[slot];
    unsigned int i;

    out->generation = next;
    out->sel = pkt->sel;
    out->mask = pkt->mask & 15u;
    out->flags = pkt->flags;
    out->tone_low = 0;
    out->tone_high = 0;
    out->fade_floor = 0u;
    out->strength10 = 10u;
    out->restore_grid = snapshots[generation & 1u].restore_grid;
    if (pkt->sel && (out->mask & 8u))
        out->restore_grid = next ? next : 1u;

    for (i = 0u; i < 9u; i++)
        out->matrix[i] = pkt->matrix[i];
    for (i = 0u; i < 8u; i++)
        out->coef[i] = pkt->coef[i];
    for (i = 0u; i < 96u; i++)
        out->gamma[i] = pkt->gamma96[i];

    if (pkt->grid_enabled) {
        for (i = 0u; i < 405u; i++)
            bank_grids[slot][i] = pkt->grid1620[i] & 0x007F7F7Fu;
        out->grid = bank_grids[slot];
    } else {
        out->grid = A7R3_ZERO_GRID_1620;
    }

    data_barrier();
    generation = next;
}

static long write_bank_packet(const void *buf, unsigned long count)
{
    unsigned int i;

    if (!buf && count == A7R3_LUT_BANK_CMD_PROBE)
        return 0; /* ABI v2 probe */
    if (!buf && count == A7R3_LUT_BANK_CMD_CAPS)
        return (long)(A7R3_LUT_CAP_GAMMA_REL | A7R3_LUT_CAP_PP_ALLOW |
                      A7R3_LUT_CAP_PROF_MATCH | A7R3_LUT_CAP_GAMMA_REL177);
    if (!buf && count == A7R3_LUT_BANK_CMD_STATUS) {
        uint32_t st = (a7r3_pp_active ? 1u : 0u) |
                      ((a7r3_obs_preview_ok ? 1u : 0u) << 1) |
                      ((a7r3_obs_photo_ok ? 1u : 0u) << 2) |
                      ((a7r3_gamma_profile & 7u) << 4) |
                      ((a7r3_lut_active_now ? 1u : 0u) << 7);
        return (long)st;
    }
    if (!fn_capable(21)) /* CAP_SYS_ADMIN */
        return -1;
    if (!buf && count == A7R3_LUT_BANK_CMD_OFF) {
        if (generation == UINT32_MAX)
            return -75;
        publish_off(snapshots[generation & 1u].mask);
        return 0;
    }
    if (!buf || count != sizeof(bank_rx))
        return -22;
    if (generation == UINT32_MAX)
        return -75;
    if ((uintptr_t)buf > UINTPTR_MAX - sizeof(bank_rx) ||
        fn_copy_from_user(&bank_rx, buf, sizeof(bank_rx)))
        return -14;

    if (bank_rx.sel > A7R3_LUT_MAX_LOOKS_V2 || bank_rx.mask > 15u ||
        bank_rx.grid_enabled > 1u || bank_rx.pad0 != 0u)
        return -22;
    for (i = 0u; i < 9u; i++)
        if (bank_rx.matrix[i] < -4096 || bank_rx.matrix[i] > 4096)
            return -22;
    for (i = 0u; i < 8u; i++)
        if (bank_rx.coef[i] < (i < 4u ? -256 : 0) || bank_rx.coef[i] > 255)
            return -22;
    if (bank_rx.flags & A7R3_LUT_FLAG_GAMMA_REL) {
        const uint16_t *t = (const uint16_t *)bank_rx.gamma96;
        unsigned int n_knots = (bank_rx.flags & A7R3_LUT_FLAG_GAMMA_REL177) ? 177u : 129u;
        for (i = 0u; i < n_knots; i++) {
            if (t[i] > 1023u || (i && t[i] < t[i - 1u]))
                return -22;
        }
    } else {
        for (i = 0u; i < 96u; i++)
            if (bank_rx.gamma96[i] > 1023u || (i && bank_rx.gamma96[i] < bank_rx.gamma96[i - 1u]))
                return -22;
    }

    if (!bank_rx.sel)
        publish_off(bank_rx.mask);
    else
        publish_bank(&bank_rx);
    return 0;
}

static void flush_video_caches(void)
{
    flush_line(VID_ENC_VA);
    flush_line(VID_ENC_VA + 11u);
    flush_line(VID_CFG_VA);
    flush_line(VID_CFG_VA + 11u);
    flush_line(VID_CCH_VA);
    flush_line(VID_CCH_VA + 11u);
    flush_line(VID_DM_PAL_VA);
    flush_line(VID_DM_PAL_VA + 11u);
    flush_line(VID_DM_NTSC_VA);
    flush_line(VID_DM_NTSC_VA + 11u);
    flush_line(VID_DM_24P_VA);
    flush_line(VID_DM_24P_VA + 11u);
    __asm__ volatile(".inst 0xf57ff04f" ::: "memory");
    __asm__ volatile("mcr p15, 0, %0, c7, c1, 0" :: "r"(0) : "memory");
    __asm__ volatile(".inst 0xf57ff04f\n\t.inst 0xf57ff06f" ::: "memory");
}

static int video_probe_live(void)
{
    static const uintptr_t addrs[6] = {
        VID_ENC_VA, VID_CFG_VA, VID_CCH_VA, VID_DM_PAL_VA, VID_DM_NTSC_VA, VID_DM_24P_VA
    };
    const unsigned char *const origs[6] = {
        vid_enc_orig, vid_cfg_orig, vid_cch_orig, vid_dm_pal_orig, vid_dm_ntsc_orig, vid_dm_24p_orig
    };
    const unsigned char *const patches[6] = {
        vid_enc_patch, vid_cfg_patch, vid_cch_patch, vid_dm_pal_patch, vid_dm_ntsc_patch, vid_dm_24p_patch
    };
    int seen_orig = 0, seen_patch = 0;
    unsigned int i;

    for (i = 0u; i < 6u; i++) {
        const unsigned char *live = (const unsigned char *)addrs[i];
        if (bytes_equal(live, origs[i], 12u))
            seen_orig++;
        else if (bytes_equal(live, patches[i], 12u))
            seen_patch++;
        else
            return -1;
    }
    if (seen_patch == 6)
        return 1;
    if (seen_orig == 6)
        return 0;
    return -1;
}

static int do_video_toggle(void *arg)
{
    int want_hook = *(const int *)arg;
    static const uintptr_t addrs[6] = {
        VID_ENC_VA, VID_CFG_VA, VID_CCH_VA, VID_DM_PAL_VA, VID_DM_NTSC_VA, VID_DM_24P_VA
    };
    const unsigned char *const origs[6] = {
        vid_enc_orig, vid_cfg_orig, vid_cch_orig, vid_dm_pal_orig, vid_dm_ntsc_orig, vid_dm_24p_orig
    };
    const unsigned char *const patches[6] = {
        vid_enc_patch, vid_cfg_patch, vid_cch_patch, vid_dm_pal_patch, vid_dm_ntsc_patch, vid_dm_24p_patch
    };
    int cur = video_probe_live();
    unsigned int i, j;

    if (cur < 0)
        return -22;
    if (cur == want_hook)
        return 0;

    for (i = 0u; i < 6u; i++) {
        volatile unsigned char *dst = (volatile unsigned char *)addrs[i];
        const unsigned char *src = want_hook ? patches[i] : origs[i];
        const unsigned char *rbk = want_hook ? origs[i] : patches[i];
        for (j = 0u; j < 12u; j++)
            dst[j] = src[j];
        if (!bytes_equal((const unsigned char *)addrs[i], src, 12u)) {
            do {
                volatile unsigned char *rdst = (volatile unsigned char *)addrs[i];
                const unsigned char *rsrc = want_hook ? origs[i] : patches[i];
                (void)rbk;
                for (j = 0u; j < 12u; j++)
                    rdst[j] = rsrc[j];
            } while (i-- != 0u);
            flush_video_caches();
            return -5;
        }
    }
    flush_video_caches();
    return 0;
}

static int video_set_hooked(int want_hook)
{
    int ret = stop_machine(do_video_toggle, &want_hook, 0);
    if (ret != 0)
        return ret;
    on_each_cpu(invalidate_instructions, 0, 1);
    video_hooks_state = want_hook;
    return 0;
}

static void flush_vid_nr_caches(void)
{
    flush_line(VID_NRMOV_VA);
    flush_line(VID_NRMOV_VA + 11u);
    flush_line(VID_NRSTL_VA);
    flush_line(VID_NRSTL_VA + 11u);
    __asm__ volatile(".inst 0xf57ff04f" ::: "memory");
    __asm__ volatile("mcr p15, 0, %0, c7, c1, 0" :: "r"(0) : "memory");
    __asm__ volatile(".inst 0xf57ff04f\n\t.inst 0xf57ff06f" ::: "memory");
}

static int vid_nr_probe_live(void)
{
    static const uintptr_t addrs[2] = { VID_NRMOV_VA, VID_NRSTL_VA };
    const unsigned char *const origs[2] = { vid_nrmov_orig, vid_nrstl_orig };
    const unsigned char *const patches[2] = { vid_nrmov_patch, vid_nrstl_patch };
    int seen_orig = 0, seen_patch = 0;
    unsigned int i;

    for (i = 0u; i < 2u; i++) {
        const unsigned char *live = (const unsigned char *)addrs[i];
        if (bytes_equal(live, origs[i], 12u))
            seen_orig++;
        else if (bytes_equal(live, patches[i], 12u))
            seen_patch++;
        else
            return -1;
    }
    if (seen_patch == 2)
        return 1;
    if (seen_orig == 2)
        return 0;
    return -1;
}

static int do_vid_nr_toggle(void *arg)
{
    int want_hook = *(const int *)arg;
    static const uintptr_t addrs[2] = { VID_NRMOV_VA, VID_NRSTL_VA };
    const unsigned char *const origs[2] = { vid_nrmov_orig, vid_nrstl_orig };
    const unsigned char *const patches[2] = { vid_nrmov_patch, vid_nrstl_patch };
    int cur = vid_nr_probe_live();
    unsigned int i, j;

    if (cur < 0)
        return -22;
    if (cur == want_hook)
        return 0;

    for (i = 0u; i < 2u; i++) {
        volatile unsigned char *dst = (volatile unsigned char *)addrs[i];
        const unsigned char *src = want_hook ? patches[i] : origs[i];
        for (j = 0u; j < 12u; j++)
            dst[j] = src[j];
        if (!bytes_equal((const unsigned char *)addrs[i], src, 12u)) {
            do {
                volatile unsigned char *rdst = (volatile unsigned char *)addrs[i];
                const unsigned char *rsrc = want_hook ? origs[i] : patches[i];
                for (j = 0u; j < 12u; j++)
                    rdst[j] = rsrc[j];
            } while (i-- != 0u);
            flush_vid_nr_caches();
            return -5;
        }
    }
    flush_vid_nr_caches();
    return 0;
}

static int vid_nr_set_hooked(int want_hook)
{
    int ret = stop_machine(do_vid_nr_toggle, &want_hook, 0);
    if (ret != 0)
        return ret;
    on_each_cpu(invalidate_instructions, 0, 1);
    vid_nr_hooks_state = want_hook;
    return 0;
}

static long video_control(const void *buf, unsigned long count)
{
    A7r3VideoConfig rx;

    if (!buf && count == A7R3_VID_CMD_QUERY) {
        int s = video_probe_live();
        video_hooks_state = s;
        return (s >= 0) ? (long)s : -22L;
    }
    if (!buf && count == A7R3_VID_CMD_NR_QUERY) {
        int s = vid_nr_probe_live();
        vid_nr_hooks_state = s;
        return (s >= 0) ? (long)s : -22L;
    }
    if (!buf && count == A7R3_VID_CMD_HEVC_STATE)
        return (long)a7r3_hevc_active;
    if (!fn_capable(21)) /* CAP_SYS_ADMIN */
        return -1L;
    if (!buf && count == A7R3_VID_CMD_UNHOOK) {
        int ret = 0, ret_nr = 0;
        a7r3_hevc_active = 0u;
        a7r3_video_cfg.flags = 0u;
        a7r3_video_cfg.bitrate_mbps = 0u;
        a7r3_video_cfg.oversample = 0u;
        a7r3_video_cfg.gop_mode = 0u;
        data_barrier();
        if (video_probe_live() == 1)
            ret = video_set_hooked(0);
        if (vid_nr_probe_live() == 1)
            ret_nr = vid_nr_set_hooked(0);
        printk("a7r3_fl4: video_unhook=%d nr_unhook=%d\n", ret, ret_nr);
        return (ret != 0) ? (long)ret : (long)ret_nr;
    }
    if (!buf || count != sizeof(rx))
        return -22L;
    if ((uintptr_t)buf > UINTPTR_MAX - sizeof(rx) ||
        fn_copy_from_user(&rx, buf, sizeof(rx)))
        return -14L;
    if (rx.magic != A7R3_VID_MAGIC)
        return -22L;

    if ((rx.flags & A7R3_VID_FLAG_ENABLED) && video_probe_live() == 0) {
        int ret = video_set_hooked(1);
        if (ret != 0) {
            printk("a7r3_fl4: video_hook_err=%d\n", ret);
            return (long)ret;
        }
        printk("a7r3_fl4: video_hooked=1\n");
    }
    if ((rx.flags & A7R3_VID_FLAG_NR_MASK) != 0u && vid_nr_probe_live() == 0) {
        int ret_nr = vid_nr_set_hooked(1);
        if (ret_nr != 0) {
            printk("a7r3_fl4: vid_nr_hook_err=%d\n", ret_nr);
            return (long)ret_nr;
        }
        printk("a7r3_fl4: vid_nr_hooked=1\n");
    }

    a7r3_video_cfg.magic = rx.magic;
    a7r3_video_cfg.bitrate_mbps = rx.bitrate_mbps;
    a7r3_video_cfg.oversample = rx.oversample;
    a7r3_video_cfg.gop_mode = rx.gop_mode;
    a7r3_video_cfg.reserved = rx.reserved;
    data_barrier();
    a7r3_video_cfg.flags = rx.flags;
    data_barrier();

    if (!(rx.flags & A7R3_VID_FLAG_ENABLED) && video_probe_live() == 1) {
        int ret = video_set_hooked(0);
        if (ret != 0)
            return (long)ret;
        printk("a7r3_fl4: video_hooked=0\n");
    }
    if ((rx.flags & A7R3_VID_FLAG_NR_MASK) == 0u && vid_nr_probe_live() == 1) {
        int ret_nr = vid_nr_set_hooked(0);
        if (ret_nr != 0)
            return (long)ret_nr;
        printk("a7r3_fl4: vid_nr_hooked=0\n");
    }
    return 0L;
}

static int do_staple_toggle(void *arg)
{
    int want_on = *(const int *)arg;
    return a7r3_staple_apply_all(staple_feat_patch, want_on);
}

static long staple_control(unsigned long cmd)
{
    int want_on, ret;

    if (cmd == A7R3_STAPLE_CMD_QUERY) {
        int s = a7r3_staple_probe_live(staple_feat_patch);
        staple_state = s;
        return (s >= 0) ? (long)s : -19L;
    }
    if (cmd == A7R3_STAPLE_CMD_HITS) {
        uint32_t h = a7r3_staple_human_hits & 0xffffu;
        uint32_t a = a7r3_staple_animal_hits & 0x7fffu;
        return (long)(h | (a << 16));
    }
    if (cmd != A7R3_STAPLE_CMD_OFF && cmd != A7R3_STAPLE_CMD_ON)
        return -22L;
    if (!fn_capable(21)) /* CAP_SYS_ADMIN */
        return -1L;
    want_on = (cmd == A7R3_STAPLE_CMD_ON) ? 1 : 0;
    ret = stop_machine(do_staple_toggle, &want_on, 0);
    if (ret != 0)
        return (long)ret;
    on_each_cpu(invalidate_instructions, 0, 1);
    staple_state = want_on;
    printk("a7r3_fl4: staple=%d h=%u a=%u\n", staple_state,
           a7r3_staple_human_hits, a7r3_staple_animal_hits);
    return (long)staple_state;
}

static int longexp_probe_live(void)
{
    uint16_t off_val = *(const volatile uint16_t *)(uintptr_t)A7R3_LEXP_S2_OFF_VA;
    uint16_t on_val  = *(const volatile uint16_t *)(uintptr_t)A7R3_LEXP_S2_ON_VA;

    if (off_val == A7R3_LEXP_S2_OFF_ORIG && on_val == A7R3_LEXP_S2_ON_ORIG)
        return 0;
    if (off_val == A7R3_LEXP_S2_OFF_PATCH && on_val == A7R3_LEXP_S2_ON_ORIG)
        return 1;
    if (off_val == A7R3_LEXP_S2_OFF_ORIG && on_val == A7R3_LEXP_S2_ON_PATCH)
        return 2;
    return -1;
}

static void flush_longexp_caches(void)
{
    flush_line(A7R3_LEXP_S2_OFF_VA);
    flush_line(A7R3_LEXP_S2_ON_VA);
    __asm__ volatile(".inst 0xf57ff04f" ::: "memory"); /* dsb */
    __asm__ volatile("mcr p15, 0, %0, c7, c1, 0" :: "r"(0) : "memory"); /* ICIALLUIS */
    __asm__ volatile(".inst 0xf57ff04f\n\t.inst 0xf57ff06f" ::: "memory"); /* dsb; isb */
}

static int do_longexp_toggle(void *arg)
{
    int want_mode = *(const int *)arg;
    int cur = longexp_probe_live();
    uint16_t want_off = (want_mode == 1) ? A7R3_LEXP_S2_OFF_PATCH : A7R3_LEXP_S2_OFF_ORIG;
    uint16_t want_on  = (want_mode == 2) ? A7R3_LEXP_S2_ON_PATCH : A7R3_LEXP_S2_ON_ORIG;

    if (cur < 0)
        return -22;
    if (cur == want_mode)
        return 0;

    *(volatile uint16_t *)(uintptr_t)A7R3_LEXP_S2_OFF_VA = want_off;
    *(volatile uint16_t *)(uintptr_t)A7R3_LEXP_S2_ON_VA  = want_on;
    flush_longexp_caches();

    if (longexp_probe_live() != want_mode) {
        *(volatile uint16_t *)(uintptr_t)A7R3_LEXP_S2_OFF_VA = (cur == 1) ? A7R3_LEXP_S2_OFF_PATCH : A7R3_LEXP_S2_OFF_ORIG;
        *(volatile uint16_t *)(uintptr_t)A7R3_LEXP_S2_ON_VA  = (cur == 2) ? A7R3_LEXP_S2_ON_PATCH : A7R3_LEXP_S2_ON_ORIG;
        flush_longexp_caches();
        return -5;
    }
    return 0;
}

static long longexp_control(unsigned long cmd)
{
    int want_mode, ret;

    if (cmd == A7R3_LEXP_KCMD_QUERY) {
        int s = longexp_probe_live();
        longexp_state = s;
        return (s >= 0) ? (long)s : -19L;
    }
    if (cmd > A7R3_LEXP_KCMD_BLOCK_ON)
        return -22L;
    if (!fn_capable(21)) /* CAP_SYS_ADMIN */
        return -1L;
    want_mode = (int)cmd;
    ret = stop_machine(do_longexp_toggle, &want_mode, 0);
    if (ret != 0)
        return (long)ret;
    on_each_cpu(invalidate_instructions, 0, 1);
    longexp_state = want_mode;
    printk("a7r3_fl4: lexp=%d\n", longexp_state);
    return (long)longexp_state;
}

static long control(unsigned int fd, const void *buf, unsigned long count)
{
    if (fd == A7R3_LUT_FD_BULB14)
        return bulb14_control(count);
    if (fd == A7R3_LUT_FD_ASPECT43)
        return aspect43_control(count);
    if (fd == A7R3_LUT_FD_BANK)
        return write_bank_packet(buf, count);
    if (fd == A7R3_LUT_FD_VIDEO)
        return video_control(buf, count);
    if (fd == A7R3_LUT_FD_STAPLE)
        return staple_control(count);
    if (fd == A7R3_LUT_FD_LONGEXP)
        return longexp_control(count);

    switch (fd) {
    case FD_SEL:
        if (!fn_capable(21))
            return -1;
        if (count != 0UL || generation == UINT32_MAX)
            return -22;
        publish_off(snapshots[generation & 1u].mask);
        return 0;
    case FD_MASK:
        if (count > 15u)
            return -22;
        snapshots[generation & 1u].mask = (uint32_t)count;
        return 0;
    case FD_STAT: {
        uint32_t cur = generation & 1u;
        uint32_t fmt_asp = *(const volatile uint32_t *)(uintptr_t)A7R3_STILL_FMT_ASPECT_VA;
        uint32_t fmt_dim = *(const volatile uint32_t *)(uintptr_t)A7R3_STILL_FMT_DIM_VA;
        printk("a7r3_fl4: abi=2 gen=%u sel=%u mask=%x fl=%x hooks=%u,%u,%u,%u pp=%u prof=%u act=%u gappl=%u,%u grel=%u,%u gbyp=%u,%u mm=%u,%u bulb14=%d a43=%d a43_bk=%u fmt_asp=%u fmt_dim=%ux%u vid=%d nr=%d fl=%x mbps=%u os=%u gop=%u enc=%u/%u dm=%u/%u nrmov=%u/%u nrstl=%u/%u st=%d st_h=%u st_a=%u\n",
               generation, snapshots[cur].sel, snapshots[cur].mask, snapshots[cur].flags,
               a7r3_last_sampled[A7R3_HOOK_COORD],
               a7r3_last_sampled[A7R3_HOOK_PHOTO_GAMMA],
               a7r3_last_sampled[A7R3_HOOK_PREVIEW_GAMMA],
               a7r3_last_sampled[A7R3_HOOK_GRID],
               a7r3_pp_active,
               a7r3_gamma_profile, a7r3_lut_active_now,
               a7r3_gamma_applied[0], a7r3_gamma_applied[1],
               a7r3_gamma_rel_hits[0], a7r3_gamma_rel_hits[1],
               a7r3_gamma_bypassed[0], a7r3_gamma_bypassed[1],
               a7r3_mat_mul_hits, a7r3_mat_restore_hits,
               bulb14_state, aspect43_state, a7r3_aspect43_bk_hits,
               fmt_asp, fmt_dim & 0xffffu, (fmt_dim >> 16) & 0xffffu,
               video_hooks_state, vid_nr_hooks_state, a7r3_video_cfg.flags, a7r3_video_cfg.bitrate_mbps,
               a7r3_video_cfg.oversample, a7r3_video_cfg.gop_mode,
               a7r3_vid_enc_applied, a7r3_vid_enc_hits,
               a7r3_vid_dm_applied, a7r3_vid_dm_hits,
               a7r3_vid_nrmov_applied, a7r3_vid_nrmov_hits,
               a7r3_vid_nrstl_applied, a7r3_vid_nrstl_hits,
               staple_state, a7r3_staple_human_hits, a7r3_staple_animal_hits);
        if (a7r3_vid_enc_hits || a7r3_vid_dm_hits) {
            printk("a7r3_fl4: vid_obs stype=%u %ux%u nal=%08x->%08x lvl=%u->%u gop=%u->%u prof=%06x dm_k=%u ms=%u dm=%02x->%02x\n",
                   a7r3_vid_last_stype, a7r3_vid_last_w, a7r3_vid_last_h,
                   a7r3_vid_last_orig_nal, a7r3_vid_last_new_nal,
                   a7r3_vid_last_orig_lvl, a7r3_vid_last_new_lvl,
                   a7r3_vid_last_orig_gop, a7r3_vid_last_new_gop,
                   a7r3_vid_last_prof,
                   a7r3_vid_last_dm_kind, a7r3_vid_last_dm_msize,
                   a7r3_vid_last_dm_orig, a7r3_vid_last_dm_new);
        }
        if (a7r3_vid_big_info[5]) {
            printk("a7r3_fl4: vid_big stype=%u %ux%u origprof=%u prof=%08x n=%u\n",
                   a7r3_vid_big_info[0], a7r3_vid_big_info[1], a7r3_vid_big_info[2],
                   a7r3_vid_big_info[3], a7r3_vid_big_info[4], a7r3_vid_big_info[5]);
        }
        if (a7r3_vid_cch_info[5]) {
            printk("a7r3_fl4: vid_cch %ux%u meta=%08x ebc=%04x frm=%08x nc=%02x ret=%02x n=%u\n",
                   a7r3_vid_cch_info[0] >> 16, a7r3_vid_cch_info[0] & 0xffffu,
                   a7r3_vid_cch_info[1], a7r3_vid_cch_info[2],
                   a7r3_vid_cch_info[3], a7r3_vid_cch_info[4] & 0xffu,
                   (a7r3_vid_cch_info[4] >> 8) & 0xffu, a7r3_vid_cch_info[5]);
        }
        if (a7r3_obs_preview_ok) {
            printk("a7r3_fl4: pseg=%u,%u,%u,%u,%u,%u,%u,%u,%u\n",
                   a7r3_obs_preview_seg[0], a7r3_obs_preview_seg[1], a7r3_obs_preview_seg[2],
                   a7r3_obs_preview_seg[3], a7r3_obs_preview_seg[4], a7r3_obs_preview_seg[5],
                   a7r3_obs_preview_seg[6], a7r3_obs_preview_seg[7], a7r3_obs_preview_seg[8]);
        }
        if (a7r3_obs_photo_ok) {
            printk("a7r3_fl4: cseg=%u,%u,%u,%u,%u,%u,%u,%u,%u\n",
                   a7r3_obs_photo_seg[0], a7r3_obs_photo_seg[1], a7r3_obs_photo_seg[2],
                   a7r3_obs_photo_seg[3], a7r3_obs_photo_seg[4], a7r3_obs_photo_seg[5],
                   a7r3_obs_photo_seg[6], a7r3_obs_photo_seg[7], a7r3_obs_photo_seg[8]);
        }
        if (a7r3_obs_preview_nat_ok) {
            printk("a7r3_fl4: pnat=0:%u,15:%u,31:%u,47:%u,63:%u,71:%u,79:%u,87:%u,95:%u\n",
                   a7r3_obs_preview_native[0], a7r3_obs_preview_native[15],
                   a7r3_obs_preview_native[31], a7r3_obs_preview_native[47],
                   a7r3_obs_preview_native[63], a7r3_obs_preview_native[71],
                   a7r3_obs_preview_native[79], a7r3_obs_preview_native[87],
                   a7r3_obs_preview_native[95]);
        }
        if (a7r3_obs_stock_mat_ok) {
            printk("a7r3_fl4: smat=%d,%d,%d,%d,%d,%d,%d,%d,%d ngrid=en:%u ptr:%08x\n",
                   a7r3_obs_stock_mat[0], a7r3_obs_stock_mat[1], a7r3_obs_stock_mat[2],
                   a7r3_obs_stock_mat[3], a7r3_obs_stock_mat[4], a7r3_obs_stock_mat[5],
                   a7r3_obs_stock_mat[6], a7r3_obs_stock_mat[7], a7r3_obs_stock_mat[8],
                   a7r3_obs_grid_en, a7r3_obs_grid_ptr);
        }
        if (a7r3_obs_stock_coef_ok) {
            printk("a7r3_fl4: scoef=%d,%d,%d,%d,%d,%d,%d,%d\n",
                   a7r3_obs_stock_coef[0], a7r3_obs_stock_coef[1],
                   a7r3_obs_stock_coef[2], a7r3_obs_stock_coef[3],
                   a7r3_obs_stock_coef[4], a7r3_obs_stock_coef[5],
                   a7r3_obs_stock_coef[6], a7r3_obs_stock_coef[7]);
        }
        if (count == 1u && a7r3_obs_preview_nat_ok) {
            unsigned int b;
            for (b = 0u; b < 96u; b += 24u) {
                printk("a7r3_fl4: pnat96[%u..%u]=%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n",
                       b, b + 23u,
                       a7r3_obs_preview_native[b + 0u],  a7r3_obs_preview_native[b + 1u],
                       a7r3_obs_preview_native[b + 2u],  a7r3_obs_preview_native[b + 3u],
                       a7r3_obs_preview_native[b + 4u],  a7r3_obs_preview_native[b + 5u],
                       a7r3_obs_preview_native[b + 6u],  a7r3_obs_preview_native[b + 7u],
                       a7r3_obs_preview_native[b + 8u],  a7r3_obs_preview_native[b + 9u],
                       a7r3_obs_preview_native[b + 10u], a7r3_obs_preview_native[b + 11u],
                       a7r3_obs_preview_native[b + 12u], a7r3_obs_preview_native[b + 13u],
                       a7r3_obs_preview_native[b + 14u], a7r3_obs_preview_native[b + 15u],
                       a7r3_obs_preview_native[b + 16u], a7r3_obs_preview_native[b + 17u],
                       a7r3_obs_preview_native[b + 18u], a7r3_obs_preview_native[b + 19u],
                       a7r3_obs_preview_native[b + 20u], a7r3_obs_preview_native[b + 21u],
                       a7r3_obs_preview_native[b + 22u], a7r3_obs_preview_native[b + 23u]);
            }
        }
        return 0;
    }
    default:
        return -22;
    }
}

long a7r3_write_hook(unsigned int fd, const void *buf, unsigned long count)
{
    long result;

    if (fd < FD_SEL || fd > A7R3_LUT_FD_LONGEXP)
        return ((long (*)(unsigned int, const void *, unsigned long))(uintptr_t)orig_write)(fd, buf, count);
    if (!try_lock_writer())
        return -16;
    result = control(fd, buf, count);
    data_barrier();
    load_busy = 0u;
    return result;
}

/* Exact verified A7R3 v3.10 av-cam.bin original instruction bytes */
static const unsigned char coord_orig[12] = {
    0x4a, 0xf5, 0x51, 0xfd, 0x28, 0x46, 0x21, 0x46, 0xbd, 0xe8, 0x70, 0x40
};
static const unsigned char grid_orig[12] = {
    0x38, 0xb5, 0x0c, 0x46, 0x05, 0x46, 0x50, 0xb1, 0x01, 0xf1, 0x99, 0x01
};
static const unsigned char cave_orig[12] = {
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
static const unsigned char pgamma_orig[14] = {
    0x21, 0x46, 0x4f, 0xf4, 0xc0, 0x72, 0xc7, 0xf8, 0x20, 0x04, 0x07, 0xf5, 0x1e, 0x70
};
static const uint32_t gamma_site_orig  = 0xb9f8f61du; /* 1d f6 f8 b9 = b.w 0x6096cc */
static const uint32_t gamma_site_patch = 0xbb54f005u; /* 05 f0 54 bb = b.w 0x63db7984 */

static unsigned char coord_patch[12];
static unsigned char grid_patch[12];
static unsigned char cave_patch[12];
static unsigned char pgamma_patch[14];

static int bytes_equal(const unsigned char *a, const unsigned char *b, unsigned int n)
{
    unsigned int i;
    for (i = 0; i < n; i++)
        if (a[i] != b[i])
            return 0;
    return 1;
}

static void build_movwt_jump(unsigned char out[12], uint32_t target, int use_blx)
{
    uint16_t lo = (uint16_t)target;
    uint16_t hi = (uint16_t)(target >> 16);
    unsigned imm4, i, imm3, imm8;
    uint16_t mw1, mw2, mt1, mt2, jmp, nop;

    imm4 = (lo >> 12) & 0xfu; i = (lo >> 11) & 1u; imm3 = (lo >> 8) & 7u; imm8 = lo & 0xffu;
    mw1 = (uint16_t)(0xf240u | (i << 10) | imm4);
    mw2 = (uint16_t)((imm3 << 12) | (12u << 8) | imm8);
    imm4 = (hi >> 12) & 0xfu; i = (hi >> 11) & 1u; imm3 = (hi >> 8) & 7u; imm8 = hi & 0xffu;
    mt1 = (uint16_t)(0xf2c0u | (i << 10) | imm4);
    mt2 = (uint16_t)((imm3 << 12) | (12u << 8) | imm8);
    jmp = use_blx ? 0x47e0u : 0x4760u;
    nop = 0xbf00u;

    out[0]  = (unsigned char)mw1; out[1]  = (unsigned char)(mw1 >> 8);
    out[2]  = (unsigned char)mw2; out[3]  = (unsigned char)(mw2 >> 8);
    out[4]  = (unsigned char)mt1; out[5]  = (unsigned char)(mt1 >> 8);
    out[6]  = (unsigned char)mt2; out[7]  = (unsigned char)(mt2 >> 8);
    out[8]  = (unsigned char)jmp; out[9]  = (unsigned char)(jmp >> 8);
    out[10] = (unsigned char)nop; out[11] = (unsigned char)(nop >> 8);
}

static void build_all_patches(void)
{
    uint32_t pe = (uint32_t)(uintptr_t)&photo_gamma_entry;
    build_movwt_jump(coord_patch,  (uint32_t)(uintptr_t)&stub_entry, 1);
    build_movwt_jump(grid_patch,   (uint32_t)(uintptr_t)&grid_adapter_entry, 0);
    build_movwt_jump(pgamma_patch, (uint32_t)(uintptr_t)&preview_gamma_entry, 0);
    build_movwt_jump(backup_read_patch, (uint32_t)(uintptr_t)&a7r3_backup_read_entry, 0);
    build_movwt_jump(vid_enc_patch, (uint32_t)(uintptr_t)&video_enc_param_entry, 0);
    build_movwt_jump(vid_cfg_patch, (uint32_t)(uintptr_t)&video_cfg_param_entry, 0);
    build_movwt_jump(vid_cch_patch, (uint32_t)(uintptr_t)&video_cch_entry, 0);
    build_movwt_jump(vid_dm_pal_patch, (uint32_t)(uintptr_t)&video_dm_pal_entry, 0);
    build_movwt_jump(vid_dm_ntsc_patch, (uint32_t)(uintptr_t)&video_dm_ntsc_entry, 0);
    build_movwt_jump(vid_dm_24p_patch, (uint32_t)(uintptr_t)&video_dm_24p_entry, 0);
    build_movwt_jump(vid_nrmov_patch, (uint32_t)(uintptr_t)&video_nrmov_entry, 0);
    build_movwt_jump(vid_nrstl_patch, (uint32_t)(uintptr_t)&video_nrstl_entry, 0);
    a7r3_staple_build_feat_patch(staple_feat_patch, (uint32_t)(uintptr_t)&a7r3_staple_feat_entry);
    pgamma_patch[12] = 0x00;
    pgamma_patch[13] = 0xbf;
    /* cave at GAMMA_CAVE_VA: ldr.w r12, [pc, #4]; bx r12; nop; .word photo_gamma_entry */
    cave_patch[0]  = 0xdf; cave_patch[1]  = 0xf8; cave_patch[2]  = 0x04; cave_patch[3]  = 0xc0;
    cave_patch[4]  = 0x60; cave_patch[5]  = 0x47; cave_patch[6]  = 0x00; cave_patch[7]  = 0xbf;
    cave_patch[8]  = (unsigned char)(pe);
    cave_patch[9]  = (unsigned char)(pe >> 8);
    cave_patch[10] = (unsigned char)(pe >> 16);
    cave_patch[11] = (unsigned char)(pe >> 24);
}

typedef struct {
    uintptr_t address;
    const unsigned char *original;
    const unsigned char *patch;
    unsigned int length;
} PatchSite;

static void flush_line(unsigned long addr)
{
    __asm__ volatile("mcr p15, 0, %0, c7, c10, 1" :: "r"(addr) : "memory");
}

static void flush_patch_data(void)
{
    flush_line(COORD_VA);
    flush_line(COORD_VA + 11u);
    flush_line(GRID_VA);
    flush_line(GRID_VA + 11u);
    flush_line(GAMMA_CAVE_VA);
    flush_line(GAMMA_CAVE_VA + 11u);
    flush_line(GAMMA_SITE_VA);
    flush_line(PGAMMA_VA);
    flush_line(PGAMMA_VA + 13u);
    __asm__ volatile(".inst 0xf57ff04f" ::: "memory");
    __asm__ volatile("mcr p15, 0, %0, c7, c1, 0" :: "r"(0) : "memory");
    __asm__ volatile(".inst 0xf57ff04f\n\t.inst 0xf57ff06f" ::: "memory");
}

static void write_site(const PatchSite *site, const unsigned char *data)
{
    volatile unsigned char *dest = (volatile unsigned char *)site->address;
    unsigned int i;
    if (site->address == GAMMA_SITE_VA) {
        *(volatile uint32_t *)dest = *(const uint32_t *)data;
        return;
    }
    for (i = 0; i < site->length; i++)
        dest[i] = data[i];
}

static int do_patch_all(void *arg)
{
    static const PatchSite sites[5] = {
        { GAMMA_CAVE_VA, cave_orig, cave_patch, (unsigned int)sizeof(cave_orig) },
        { COORD_VA,      coord_orig, coord_patch, (unsigned int)sizeof(coord_orig) },
        { GRID_VA,       grid_orig, grid_patch, (unsigned int)sizeof(grid_orig) },
        { PGAMMA_VA,     pgamma_orig, pgamma_patch, (unsigned int)sizeof(pgamma_orig) },
        { GAMMA_SITE_VA, (const unsigned char *)&gamma_site_orig,
          (const unsigned char *)&gamma_site_patch, (unsigned int)sizeof(gamma_site_orig) },
    };
    const unsigned int count = 5u;
    unsigned int i, j;

    (void)arg;
    for (i = 0; i < count; i++) {
        if (!bytes_equal((const unsigned char *)sites[i].address, sites[i].original, sites[i].length))
            return -22;
    }

    for (i = 0; i < count; i++) {
        write_site(&sites[i], sites[i].patch);
        if (bytes_equal((const unsigned char *)sites[i].address, sites[i].patch, sites[i].length))
            continue;
        do {
            write_site(&sites[i], sites[i].original);
        } while (i-- != 0u);
        flush_patch_data();
        for (j = 0; j < count; j++) {
            if (!bytes_equal((const unsigned char *)sites[j].address, sites[j].original, sites[j].length))
                return 1;
        }
        return -5;
    }
    flush_patch_data();
    return 0;
}

static void invalidate_instructions(void *arg)
{
    (void)arg;
    __asm__ volatile("mcr p15, 0, %0, c7, c5, 0" :: "r"(0) : "memory");
    __asm__ volatile(".inst 0xf57ff04f\n\t.inst 0xf57ff06f" ::: "memory");
}

int init_module(void)
{
    int ret;

    fn_copy_from_user = (void *)kallsyms_lookup_name("arm_copy_from_user");
    if (!fn_copy_from_user)
        fn_copy_from_user = (void *)kallsyms_lookup_name("__copy_from_user");
    fn_capable    = (void *)kallsyms_lookup_name("capable");
    syscall_table = (uint32_t *)kallsyms_lookup_name("sys_call_table");
    if (!fn_capable || !fn_copy_from_user || !syscall_table || !syscall_table[NR_WRITE])
        return -38;

    orig_write = syscall_table[NR_WRITE];
    publish_off(15u);
    build_all_patches();
    ret = stop_machine(do_patch_all, 0, 0);
    on_each_cpu(invalidate_instructions, 0, 1);
    if (ret) {
        printk("a7r3_fl4: patch or rollback failed: %d\n", ret);
        return (ret < 0) ? ret : 0;
    }

    data_barrier();
    syscall_table[NR_WRITE] = (uint32_t)(uintptr_t)&a7r3_write_hook;
    flush_line((unsigned long)(uintptr_t)&syscall_table[NR_WRITE]);
    data_barrier();
    bulb14_state = bulb14_probe_live();
    aspect43_state = aspect43_probe_live();
    video_hooks_state = video_probe_live();
    vid_nr_hooks_state = vid_nr_probe_live();
    staple_state = a7r3_staple_probe_live(staple_feat_patch);
    longexp_state = longexp_probe_live();
    printk("a7r3_fl4: installed 4-pipeline hooks (orig_write=%08x, bulb14=%d, a43=%d, vid=%d, nr=%d, st=%d, lexp=%d)\n",
           orig_write, bulb14_state, aspect43_state, video_hooks_state, vid_nr_hooks_state, staple_state, longexp_state);
    return 0;
}
