/* Standalone unloadable Pure-RAM RTOS touch-tracking module for Sony A7R3 v3.10. */
#include <stdint.h>
#include "a7r3_ttrack_data.h"

extern int printk(const char *fmt, ...);
extern int stop_machine(int (*fn)(void *), void *data, const void *cpus);
extern void on_each_cpu(void (*func)(void *), void *info, int wait);

static uint32_t g_patched_mask;
static int g_restored_legacy_site1;

#define A7R3_CAM_CTX_VA         0x645f7ff0u
#define A7R3_LV_CTX_PTR_VA      0x645f7b88u
#define A7R3_LEGACY_SITE1_VA    0x63917ff4u
#define A7R3_CUR_STATE_VA       0x643375f4u
#define A7R3_SM_BUSY_VA         0x6465d483u
#define A7R3_REPLY_STATUS_VA    0x64337a84u
#define A7R3_FEATURE_TOUCH1_VA  0x643af9a0u
#define A7R3_STAPLE_RING_VA     0x645c3a60u
#define A7R3_STAPLE_RING_STRIDE 0x448u
#define A7R3_STAPLE_OBJ_OFF     0x390u
#define A7R3_STAPLE_OBJ_VA      0x64187ec8u
#define A7R3_STAPLE_STATE_VA    0x64187ed8u
#define A7R3_TI_OBJ_VA          0x643af054u
#define A7R3_TI_STATE_VA        0x643af064u
#define A7R3_TI_FEAT_VA         0x643af9c0u

static uint8_t rd_u8(uint32_t addr)
{
    return *(const volatile uint8_t *)(uintptr_t)addr;
}

static uint16_t rd_u16(uint32_t addr)
{
    return *(const volatile uint16_t *)(uintptr_t)addr;
}

static uint32_t rd_u32(uint32_t addr)
{
    return *(const volatile uint32_t *)(uintptr_t)addr;
}

static int is_valid_rtos_ptr(uint32_t ptr)
{
    return (ptr >= 0x60000000u && ptr <= 0x65000000u && (ptr & 3u) == 0u);
}

static void dump_ttrack_telemetry(const char *tag)
{
    uint32_t s;
    uint32_t cur_mask = 0u;
    uint32_t fc_f4;
    uint32_t lv_ptr;
    int probe_ret = a7r3_ttrack_probe_mask(&cur_mask);

    printk("a7r3_ttrack: %s probe=%d mask=%x s1=%08x ec=%u st7b0=%u box=(%u,%u) touch=(%u,%u) faf=%u dis=%u seen=%u reply=%u\n",
           tag,
           probe_ret,
           cur_mask,
           rd_u32(A7R3_LEGACY_SITE1_VA),
           rd_u32(A7R3_CAM_CTX_VA + 0xecu),
           rd_u32(A7R3_CAM_CTX_VA + 0x7b0u),
           (unsigned int)rd_u16(A7R3_CAM_CTX_VA + 0x7b4u),
           (unsigned int)rd_u16(A7R3_CAM_CTX_VA + 0x7b6u),
           (unsigned int)rd_u16(A7R3_CAM_CTX_VA + 0x852u),
           (unsigned int)rd_u16(A7R3_CAM_CTX_VA + 0x854u),
           rd_u32(A7R3_CAM_CTX_VA + 0x858u),
           (unsigned int)rd_u8(A7R3_CAM_CTX_VA + 0x85cu),
           (unsigned int)rd_u8(A7R3_CAM_CTX_VA + 0x86cu),
           (unsigned int)rd_u8(A7R3_REPLY_STATUS_VA));

    printk("a7r3_ttrack: %s cam af134=%u af138=%u af8b4=%u st7c8=%u m85d=%u af664=%u area584=%u\n",
           tag,
           rd_u32(A7R3_CAM_CTX_VA + 0x134u),
           rd_u32(A7R3_CAM_CTX_VA + 0x138u),
           rd_u32(A7R3_CAM_CTX_VA + 0x8b4u),
           (unsigned int)rd_u8(A7R3_CAM_CTX_VA + 0x7c8u),
           (unsigned int)rd_u8(A7R3_CAM_CTX_VA + 0x85du),
           rd_u32(A7R3_CAM_CTX_VA + 0x664u),
           rd_u32(A7R3_CAM_CTX_VA + 0x584u));

    printk("a7r3_ttrack: %s sm st=%x busy=%u ft2=%u,%u l831=%u l834=%u l83f=%u\n",
           tag,
           rd_u32(A7R3_CUR_STATE_VA),
           (unsigned int)rd_u8(A7R3_SM_BUSY_VA),
           (unsigned int)rd_u8(A7R3_CAM_CTX_VA + 0x85fu),
           rd_u32(A7R3_CAM_CTX_VA + 0x868u),
           (unsigned int)rd_u8(A7R3_CAM_CTX_VA + 0x831u),
           (unsigned int)rd_u8(A7R3_CAM_CTX_VA + 0x834u),
           (unsigned int)rd_u8(A7R3_CAM_CTX_VA + 0x83fu));

    lv_ptr = rd_u32(A7R3_LV_CTX_PTR_VA);
    if (is_valid_rtos_ptr(lv_ptr)) {
        uint32_t lv4c = rd_u32(lv_ptr + 0x4cu);
        if (is_valid_rtos_ptr(lv4c)) {
            printk("a7r3_ttrack: %s lv=%08x lv4c=%08x (%u,%u,%u,%u)\n",
                   tag,
                   lv_ptr,
                   lv4c,
                   (unsigned int)rd_u8(lv4c + 2u),
                   (unsigned int)rd_u8(lv4c + 3u),
                   (unsigned int)rd_u8(lv4c + 4u),
                   (unsigned int)rd_u8(lv4c + 0xeu));
        } else {
            printk("a7r3_ttrack: %s lv=%08x lv4c=%08x\n", tag, lv_ptr, lv4c);
        }
    } else {
        printk("a7r3_ttrack: %s lv=%08x\n", tag, lv_ptr);
    }

    printk("a7r3_ttrack: %s ft1 d4=%u d6=%u xy=(%u,%u) skip=%u\n",
           tag,
           (unsigned int)rd_u16(A7R3_FEATURE_TOUCH1_VA + 4u),
           (unsigned int)rd_u16(A7R3_FEATURE_TOUCH1_VA + 6u),
           (unsigned int)rd_u16(A7R3_FEATURE_TOUCH1_VA + 0xau),
           (unsigned int)rd_u16(A7R3_FEATURE_TOUCH1_VA + 0xcu),
           (unsigned int)rd_u8(A7R3_FEATURE_TOUCH1_VA + 0x1cu));

    fc_f4 = rd_u32(A7R3_STAPLE_OBJ_VA + 0x194u);
    printk("a7r3_ttrack: %s stp vt=%08x st1200=%u ev6=%u(%u,%u) ev7=(%u,%u) v=%u,%u,%u feat=%08x err=%u anim=%u fc=%08x\n",
           tag,
           rd_u32(A7R3_STAPLE_OBJ_VA),
           rd_u32(A7R3_STAPLE_STATE_VA + 0x1200u),
           (unsigned int)rd_u8(A7R3_STAPLE_OBJ_VA + 0x1a0u),
           rd_u32(A7R3_STAPLE_OBJ_VA + 0x1a4u),
           rd_u32(A7R3_STAPLE_OBJ_VA + 0x1a8u),
           (unsigned int)rd_u8(A7R3_STAPLE_OBJ_VA + 0x1b0u),
           (unsigned int)rd_u8(A7R3_STAPLE_OBJ_VA + 0x1b1u),
           (unsigned int)rd_u8(A7R3_STAPLE_STATE_VA + 0x1fdu),
           (unsigned int)rd_u8(A7R3_STAPLE_STATE_VA + 0x1feu),
           (unsigned int)rd_u8(A7R3_STAPLE_STATE_VA + 0x1ffu),
           rd_u32(A7R3_STAPLE_OBJ_VA + 0x14cu),
           rd_u32(A7R3_STAPLE_OBJ_VA + 0x186cu),
           (unsigned int)rd_u8(A7R3_STAPLE_OBJ_VA + 0x18cu),
           fc_f4);

    printk("a7r3_ttrack: %s stp2 fsm=%u init_cnt=%u v122c=%u v1268=%u b14b4=%u busy=%u bar=%08x ev7r=(%u,%u,%u,%u)\n",
           tag,
           rd_u32(A7R3_STAPLE_OBJ_VA + 4u),
           (unsigned int)rd_u8(A7R3_STAPLE_STATE_VA + 0x1fcu),
           (unsigned int)rd_u8(A7R3_STAPLE_STATE_VA + 0x122cu),
           (unsigned int)rd_u8(A7R3_STAPLE_STATE_VA + 0x1268u),
           (unsigned int)rd_u8(A7R3_STAPLE_OBJ_VA + 0x14b4u),
           (unsigned int)rd_u8(A7R3_STAPLE_OBJ_VA + 0x14e8u),
           rd_u32(A7R3_STAPLE_OBJ_VA + 0x1870u),
           (unsigned int)rd_u16(A7R3_STAPLE_OBJ_VA + 0x1d0u),
           (unsigned int)rd_u16(A7R3_STAPLE_OBJ_VA + 0x1d2u),
           (unsigned int)rd_u16(A7R3_STAPLE_OBJ_VA + 0x1d4u),
           (unsigned int)rd_u16(A7R3_STAPLE_OBJ_VA + 0x1d6u));

    if (fc_f4 >= 0x60000000u && fc_f4 <= 0x65000000u) {
        uint32_t fc_base = fc_f4 - 0xf4u;
        printk("a7r3_ttrack: %s fcf4 f4=%u f5=%u f6=%u f7=%u f9=%u fa=%u fc=%u fd=%u fe=%u 101=%u 102=%u\n",
               tag,
               (unsigned int)rd_u8(fc_f4 + 0u),
               (unsigned int)rd_u8(fc_f4 + 1u),
               (unsigned int)rd_u8(fc_f4 + 2u),
               (unsigned int)rd_u8(fc_f4 + 3u),
               (unsigned int)rd_u8(fc_f4 + 5u),
               (unsigned int)rd_u8(fc_f4 + 6u),
               (unsigned int)rd_u8(fc_f4 + 8u),
               (unsigned int)rd_u8(fc_f4 + 9u),
               (unsigned int)rd_u8(fc_f4 + 0xau),
               (unsigned int)rd_u8(fc_f4 + 0xdu),
               (unsigned int)rd_u8(fc_f4 + 0xeu));
        printk("a7r3_ttrack: %s fcb h=(%u,%u,%u) pend431=%u scan434=%u\n",
               tag,
               (unsigned int)rd_u16(fc_base + 0xe8u),
               (unsigned int)rd_u16(fc_base + 0xeau),
               (unsigned int)rd_u16(fc_base + 0xecu),
               (unsigned int)rd_u8(fc_base + 0x431u),
               rd_u32(fc_base + 0x434u));
    }

    printk("a7r3_ttrack: %s ti vt=%08x busy=%u tf_vt=%08x tf_d4=%u tf_d6=%u d4=%u e8=%u roi=(%u,%u,%u,%u)\n",
           tag,
           rd_u32(A7R3_TI_OBJ_VA),
           (unsigned int)rd_u8(A7R3_TI_OBJ_VA + 0xeu),
           rd_u32(A7R3_TI_FEAT_VA),
           (unsigned int)rd_u16(A7R3_TI_FEAT_VA + 4u),
           (unsigned int)rd_u16(A7R3_TI_FEAT_VA + 6u),
           (unsigned int)rd_u8(A7R3_TI_STATE_VA + 0xd4u),
           (unsigned int)rd_u8(A7R3_TI_STATE_VA + 0xe8u),
           (unsigned int)rd_u16(A7R3_TI_STATE_VA + 0xacu),
           (unsigned int)rd_u16(A7R3_TI_STATE_VA + 0xaeu),
           (unsigned int)rd_u16(A7R3_TI_STATE_VA + 0xb0u),
           (unsigned int)rd_u16(A7R3_TI_STATE_VA + 0xb2u));

    for (s = 0u; s < 3u; s++) {
        uint32_t obj = A7R3_STAPLE_RING_VA + (s * A7R3_STAPLE_RING_STRIDE) + A7R3_STAPLE_OBJ_OFF;
        printk("a7r3_ttrack: %s ring[%u] act=%u val=%u has=%u box=(%u,%u,%u,%u)\n",
               tag,
               s,
               (unsigned int)rd_u8(obj + 0x18u),
               (unsigned int)rd_u8(obj + 0x19u),
               (unsigned int)rd_u8(obj + 0x1au),
               (unsigned int)rd_u16(obj + 0x1cu),
               (unsigned int)rd_u16(obj + 0x1eu),
               (unsigned int)rd_u16(obj + 0x20u),
               (unsigned int)rd_u16(obj + 0x22u));
    }
}

static void invalidate_instructions(void *arg)
{
    (void)arg;
    __asm__ volatile("mcr p15, 0, %0, c7, c5, 0" :: "r"(0) : "memory");
    __asm__ volatile(".inst 0xf57ff04f\n\t.inst 0xf57ff06f" ::: "memory");
}

static void restore_legacy_site1_if_needed(void)
{
    static const unsigned char legacy_patch[4] = { 0x00u, 0x20u, 0x00u, 0xbfu };
    static const unsigned char legacy_orig[4]  = { 0x02u, 0xf0u, 0x52u, 0xf9u };
    const unsigned char *live = (const unsigned char *)(uintptr_t)A7R3_LEGACY_SITE1_VA;

    if (a7r3_ttrack_bytes_eq(live, legacy_patch, 4u)) {
        unsigned long line = (unsigned long)A7R3_LEGACY_SITE1_VA & ~31ul;
        a7r3_ttrack_write_bytes(A7R3_LEGACY_SITE1_VA, legacy_orig, 4u);
        __asm__ volatile("mcr p15, 0, %0, c7, c10, 1" :: "r"(line) : "memory");
        __asm__ volatile(".inst 0xf57ff04f" ::: "memory"); /* dsb */
        __asm__ volatile("mcr p15, 0, %0, c7, c1, 0" :: "r"(0) : "memory"); /* ICIALLUIS */
        __asm__ volatile(".inst 0xf57ff04f\n\t.inst 0xf57ff06f" ::: "memory"); /* dsb; isb */
        g_restored_legacy_site1 = 1;
    }
}

static int do_enable_ttrack(void *arg)
{
    uint32_t cur_mask = 0u;
    uint32_t all_mask = (1u << A7R3_TTRACK_SITE_COUNT) - 1u;
    uint32_t want_mask;
    int ret;
    (void)arg;

    g_restored_legacy_site1 = 0;
    restore_legacy_site1_if_needed();

    if (a7r3_ttrack_probe_mask(&cur_mask) != 0)
        return -22;

    want_mask = all_mask & ~cur_mask;
    if (want_mask == 0u) {
        g_patched_mask = 0u;
        return 0;
    }

    ret = a7r3_ttrack_apply_mask(want_mask, 1);
    if (ret != 0)
        return ret;
    g_patched_mask = want_mask;
    return 0;
}

static int do_restore_ttrack(void *arg)
{
    (void)arg;
    return a7r3_ttrack_apply_mask(g_patched_mask, 0);
}

int init_module(void)
{
    int ret;

    dump_ttrack_telemetry("pre");
    ret = stop_machine(do_enable_ttrack, 0, 0);
    if (ret != 0) {
        if (g_restored_legacy_site1)
            on_each_cpu(invalidate_instructions, 0, 1);
        printk("a7r3_ttrack: signature mismatch or patch error (%d)\n", ret);
        return ret;
    }
    if (g_restored_legacy_site1) {
        on_each_cpu(invalidate_instructions, 0, 1);
        printk("a7r3_ttrack: restored legacy site1 at %08x -> %08x\n",
               A7R3_LEGACY_SITE1_VA, rd_u32(A7R3_LEGACY_SITE1_VA));
    }
    if (g_patched_mask != 0u) {
        if (!g_restored_legacy_site1)
            on_each_cpu(invalidate_instructions, 0, 1);
        printk("a7r3_ttrack: enabled RTOS touch tracking mask=%x (5 sites)\n", g_patched_mask);
    } else {
        printk("a7r3_ttrack: RTOS touch tracking already active (5 sites, no-op)\n");
    }
    return 0;
}

void cleanup_module(void)
{
    int ret;

    dump_ttrack_telemetry("exit");
    if (g_patched_mask == 0u) {
        printk("a7r3_ttrack: unloaded (no restore needed)\n");
        return;
    }
    ret = stop_machine(do_restore_ttrack, 0, 0);
    if (ret == 0) {
        on_each_cpu(invalidate_instructions, 0, 1);
        printk("a7r3_ttrack: restored RTOS touch routing mask=%x\n", g_patched_mask);
    } else {
        printk("a7r3_ttrack: restore mismatch mask=%x (err=%d)\n", g_patched_mask, ret);
    }
}
