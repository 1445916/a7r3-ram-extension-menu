/* Shared A7R3 v3.10 RTOS touch-tracking pure-RAM patch definitions (av-cam.bin base 0x635c6000). */
#ifndef A7R3_TTRACK_DATA_H
#define A7R3_TTRACK_DATA_H

#include <stdint.h>

#define A7R3_TTRACK_SITE_COUNT 5u

typedef struct {
    uint32_t addr;
    uint8_t  len;
    uint8_t  orig[4];
    uint8_t  patch[4];
} A7r3TtrackSite;

static const A7r3TtrackSite A7R3_TTRACK_SITES[A7R3_TTRACK_SITE_COUNT] = {
    /* 1. FCTop_Start: b #0x63b048d2 -> b #0x63b048a4 (do not skip StartMonObject when o==t==b==0) */
    { 0x63b0489au, 2u, { 0x1au, 0xe0u, 0x00u, 0x00u }, { 0x03u, 0xe0u, 0x00u, 0x00u } },
    /* 2. FCTop_Start: cbz r3, #0x63b048d2 -> nop (continue to [r4+0xf7] when sa_smod active & o==t==b==0) */
    { 0x63b048bcu, 2u, { 0x4bu, 0xb1u, 0x00u, 0x00u }, { 0x00u, 0xbfu, 0x00u, 0x00u } },
    /* 3. FCTop_Start: cbnz r3, #0x63b04900 -> b #0x63b04900 (always invoke StartMonObject_STAPLE, sa_smod==0) */
    { 0x63b048c4u, 2u, { 0xe3u, 0xb9u, 0x00u, 0x00u }, { 0x1cu, 0xe0u, 0x00u, 0x00u } },
    /* 4. FCTop_Start: cbnz r3, #0x63b04900 -> b #0x63b04900 (always invoke StartMonObject_STAPLE, sa_smod!=0) */
    { 0x63b048d0u, 2u, { 0xb3u, 0xb9u, 0x00u, 0x00u }, { 0x16u, 0xe0u, 0x00u, 0x00u } },
    /* 5. FeatureTouch1::run: cbnz r3, #0x63d99e44 -> nop (do not skip STAPLE init when Face AF is ON) */
    { 0x63d99e2cu, 2u, { 0x53u, 0xb9u, 0x00u, 0x00u }, { 0x00u, 0xbfu, 0x00u, 0x00u } },
};

static inline int a7r3_ttrack_bytes_eq(const unsigned char *a,
                                       const unsigned char *b,
                                       unsigned int n)
{
    unsigned int i;
    for (i = 0u; i < n; i++) {
        if (a[i] != b[i])
            return 0;
    }
    return 1;
}

static inline void a7r3_ttrack_write_bytes(uint32_t addr, const unsigned char *src, unsigned int n)
{
    volatile unsigned char *dst = (volatile unsigned char *)(uintptr_t)addr;
    unsigned int i;
    for (i = 0u; i < n; i++)
        dst[i] = src[i];
}

static inline void a7r3_ttrack_flush_caches(void)
{
    unsigned int i;
    unsigned long a0, a1;

    for (i = 0u; i < A7R3_TTRACK_SITE_COUNT; i++) {
        a0 = (unsigned long)A7R3_TTRACK_SITES[i].addr & ~31ul;
        a1 = (unsigned long)(A7R3_TTRACK_SITES[i].addr + A7R3_TTRACK_SITES[i].len - 1u) & ~31ul;
        __asm__ volatile("mcr p15, 0, %0, c7, c10, 1" :: "r"(a0) : "memory");
        if (a1 != a0)
            __asm__ volatile("mcr p15, 0, %0, c7, c10, 1" :: "r"(a1) : "memory");
    }

    __asm__ volatile(".inst 0xf57ff04f" ::: "memory"); /* dsb */
    __asm__ volatile("mcr p15, 0, %0, c7, c1, 0" :: "r"(0) : "memory"); /* ICIALLUIS */
    __asm__ volatile(".inst 0xf57ff04f\n\t.inst 0xf57ff06f" ::: "memory"); /* dsb; isb */
}

static inline int a7r3_ttrack_probe_mask(uint32_t *out_mask)
{
    unsigned int i;
    uint32_t mask = 0u;

    for (i = 0u; i < A7R3_TTRACK_SITE_COUNT; i++) {
        const unsigned char *live = (const unsigned char *)(uintptr_t)A7R3_TTRACK_SITES[i].addr;
        int is_orig = a7r3_ttrack_bytes_eq(live, A7R3_TTRACK_SITES[i].orig, A7R3_TTRACK_SITES[i].len);
        int is_patch = a7r3_ttrack_bytes_eq(live, A7R3_TTRACK_SITES[i].patch, A7R3_TTRACK_SITES[i].len);
        if (!is_orig && !is_patch)
            return -22;
        if (is_patch)
            mask |= (1u << i);
    }

    if (out_mask)
        *out_mask = mask;
    return 0;
}

static inline int a7r3_ttrack_probe_live(void)
{
    uint32_t mask = 0u;
    uint32_t all_mask = (1u << A7R3_TTRACK_SITE_COUNT) - 1u;

    if (a7r3_ttrack_probe_mask(&mask) != 0)
        return -22;
    if (mask == 0u)
        return 0;
    if (mask == all_mask)
        return 1;
    return -22;
}

static inline void a7r3_ttrack_write_mask_raw(uint32_t mask, int enable)
{
    unsigned int i;
    for (i = 0u; i < A7R3_TTRACK_SITE_COUNT; i++) {
        if ((mask & (1u << i)) != 0u) {
            const unsigned char *src = enable ? A7R3_TTRACK_SITES[i].patch : A7R3_TTRACK_SITES[i].orig;
            a7r3_ttrack_write_bytes(A7R3_TTRACK_SITES[i].addr, src, A7R3_TTRACK_SITES[i].len);
        }
    }
}

static inline void a7r3_ttrack_write_all_raw(int enable)
{
    uint32_t all_mask = (1u << A7R3_TTRACK_SITE_COUNT) - 1u;
    a7r3_ttrack_write_mask_raw(all_mask, enable);
}

static inline int a7r3_ttrack_apply_mask(uint32_t mask, int enable)
{
    uint32_t cur_mask = 0u;
    uint32_t after_mask = 0u;
    uint32_t want_bits = enable ? mask : 0u;

    if (mask == 0u)
        return 0;
    if (a7r3_ttrack_probe_mask(&cur_mask) != 0)
        return -22;
    if ((cur_mask & mask) == want_bits)
        return 0;

    a7r3_ttrack_write_mask_raw(mask, enable ? 1 : 0);
    a7r3_ttrack_flush_caches();
    if (a7r3_ttrack_probe_mask(&after_mask) != 0 || (after_mask & mask) != want_bits) {
        a7r3_ttrack_write_mask_raw(mask & cur_mask, 1);
        a7r3_ttrack_write_mask_raw(mask & ~cur_mask, 0);
        a7r3_ttrack_flush_caches();
        return -5;
    }
    return 0;
}

static inline int a7r3_ttrack_apply_all(int enable)
{
    int cur = a7r3_ttrack_probe_live();
    int want = enable ? 1 : 0;

    if (cur < 0)
        return cur;
    if (cur == want)
        return 0;

    a7r3_ttrack_write_all_raw(want);
    a7r3_ttrack_flush_caches();
    if (a7r3_ttrack_probe_live() != want) {
        a7r3_ttrack_write_all_raw(cur);
        a7r3_ttrack_flush_caches();
        return -5;
    }
    return 0;
}

#endif /* A7R3_TTRACK_DATA_H */
