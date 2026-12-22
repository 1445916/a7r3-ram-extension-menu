#include "../core/a7r3_sys.h"
#include "../kmod/a7r3_fl4_abi.h"
#include "a7r3_staple_track.h"
#include "a7r3_touch_track.h"

/*
 * Verified A7R3 v3.10 photo-mode & movie touch-to-track offsets (pure-RAM GOT patch).
 *
 * 1) viewUnified2.so (Still Photo ViewStlRec + CmnViewModelWrp* implementations):
 *    PT_LOAD #2 (0x0083a528..0x00ab78dc) is RW (no PT_GNU_RELRO), .plt[0] = 0x00152c38
 *    - VU2_GOT_TOUCH_FLEX_SPOT_ON  = 0x008cd39c
 *    - VU2_GOT_TOUCH_FLEX_SPOT_OFF = 0x008cb21c
 *    - VU2_GOT_SET_AF_FLEX         = 0x008cb794
 *    - VU2_GOT_SET_AF_EXP_FLEX     = 0x008cbd40
 *    - VU2_GOT_RESET_FLEX          = 0x008ccb30
 *    - VU2_GOT_RESET_EXP_FLEX      = 0x008cd310
 *
 * 2) viewUnified4.so (Movie / S&Q live view):
 *    PT_LOAD #2 (0x002801f4..0x002ab6cc) is RW (no PT_GNU_RELRO), .plt[0] = 0x0005deec
 *    - VU4_GOT_TOUCH_FLEX_SPOT_ON  = 0x0029f7c4
 *    - VU4_GOT_TOUCH_FLEX_SPOT_OFF = 0x0029ecc8
 *    - VU4_GOT_SET_AF_FLEX         = 0x0029e804
 *    - VU4_GOT_SET_AF_EXP_FLEX     = 0x0029f054
 *    - VU4_GOT_RESET_FLEX          = 0x0029f7a8
 *    - VU4_GOT_RESET_EXP_FLEX      = 0x0029ee68
 *
 * 3) viewUnified2.so Thumb entry points (bit 0 = 1):
 *    - VU2_TOUCH_FLEX_SPOT_ON_REAL  = 0x002ce97d
 *    - VU2_TOUCH_FLEX_SPOT_OFF_REAL = 0x002ceaa9
 *    - VU2_SET_AF_FLEX_REAL         = 0x003df325
 *    - VU2_SET_AF_EXP_FLEX_REAL     = 0x003de6e5
 *    - VU2_RESET_FLEX_REAL          = 0x003dfa49
 *    - VU2_RESET_EXP_FLEX_REAL      = 0x003de879
 *    - VU2_TRACKING_ON_REAL         = 0x00389fb5 (CmnViewModelWrpCamTracking::doTrackingOn(int,int))
 *    - VU2_OBJ_TRACK_STATUS_REAL    = 0x00389e71 (CmnViewModelWrpCamTracking::getObjectTrackingStatus())
 *    - VU2_SET_TOUCH_MODE_OFF_REAL  = 0x002c4271 (CmnViewModelWrpCameraTouchMode::setTouchModeoff())
 */
#define VU2_PLT0                     0x00152c38UL
#define VU2_TEXT_END                 0x00833000UL
#define VU2_GOT_TOUCH_FLEX_SPOT_ON   0x008cd39cUL
#define VU2_GOT_TOUCH_FLEX_SPOT_OFF  0x008cb21cUL
#define VU2_GOT_SET_AF_FLEX          0x008cb794UL
#define VU2_GOT_SET_AF_EXP_FLEX      0x008cbd40UL
#define VU2_GOT_RESET_FLEX           0x008ccb30UL
#define VU2_GOT_RESET_EXP_FLEX       0x008cd310UL

#define VU4_PLT0                     0x0005deecUL
#define VU4_TEXT_END                 0x00279000UL
#define VU4_GOT_TOUCH_FLEX_SPOT_ON   0x0029f7c4UL
#define VU4_GOT_TOUCH_FLEX_SPOT_OFF  0x0029ecc8UL
#define VU4_GOT_SET_AF_FLEX          0x0029e804UL
#define VU4_GOT_SET_AF_EXP_FLEX      0x0029f054UL
#define VU4_GOT_RESET_FLEX           0x0029f7a8UL
#define VU4_GOT_RESET_EXP_FLEX       0x0029ee68UL

#define VU4_RET_FLEX_TOUCH1          0x000c5b64UL
#define VU4_RET_FLEX_TOUCH2          0x000c648aUL
#define VU4_RET_EFLEX_TOUCH1         0x000c59eaUL
#define VU4_RET_EFLEX_TOUCH2         0x000c62ceUL

#define VU2_TOUCH_FLEX_SPOT_ON_REAL  0x002ce97dUL
#define VU2_TOUCH_FLEX_SPOT_OFF_REAL 0x002ceaa9UL
#define VU2_SET_AF_FLEX_REAL         0x003df325UL
#define VU2_SET_AF_EXP_FLEX_REAL     0x003de6e5UL
#define VU2_RESET_FLEX_REAL          0x003dfa49UL
#define VU2_RESET_EXP_FLEX_REAL      0x003de879UL
#define VU2_TRACKING_ON_REAL         0x00389fb5UL
#define VU2_OBJ_TRACK_STATUS_REAL    0x00389e71UL
#define VU2_SET_TOUCH_MODE_OFF_REAL  0x002c4271UL

typedef void (*touch_flex_on_fn)(int x, int y);
typedef void (*touch_flex_off_fn)(void);
typedef int  (*set_af_flex_fn)(void *self, int x, int y, int flag);
typedef void (*reset_flex_fn)(void *self);
typedef void (*tracking_on_fn)(int x, int y);
typedef int  (*obj_track_status_fn)(void);
typedef void (*touch_mode_off_fn)(void);

enum {
    SLOT_FLEX_SPOT_ON = 0,
    SLOT_FLEX_SPOT_OFF,
    SLOT_SET_AF_FLEX,
    SLOT_SET_AF_EXP_FLEX,
    SLOT_RESET_FLEX,
    SLOT_RESET_EXP_FLEX,
    SLOT_COUNT
};

struct mod_got_slot {
    unsigned long got_off;
    unsigned long vu2_real_off;
    unsigned long hook_addr;
    volatile unsigned long *slot;
    unsigned long orig_val;
};

static unsigned long g_vu2_base = 0UL;
static unsigned long g_vu4_base = 0UL;

static touch_flex_on_fn    g_real_flex_on = NULL;
static touch_flex_off_fn   g_real_flex_off = NULL;
static set_af_flex_fn      g_real_set_af_flex = NULL;
static set_af_flex_fn      g_real_set_af_exp_flex = NULL;
static reset_flex_fn       g_real_reset_flex = NULL;
static reset_flex_fn       g_real_reset_exp_flex = NULL;
static tracking_on_fn      g_real_track_on = NULL;
static obj_track_status_fn g_real_obj_status = NULL;
static touch_mode_off_fn   g_real_touch_mode_off = NULL;

static volatile int g_ready = 0;
static volatile int g_vu2_hooked = 0;
static volatile int g_vu4_hooked = 0;
static volatile int g_enabled = 0;
static int g_kmod_ready = 0;
static int g_kmod_boot_state = 0;
static volatile unsigned long g_hits = 0UL;
static volatile unsigned long g_flex_lr_logs = 0UL;
static volatile unsigned long g_eflex_lr_logs = 0UL;

static long ttrack_kmod_cmd(unsigned cmd)
{
    return a7r3_sys3(A7R3_SYS_WRITE, (long)A7R3_LUT_FD_TTRACK, 0L, (long)cmd);
}

static unsigned long pack_xy(int x, int y)
{
    return (((unsigned long)x & 0xffffUL) << 16) | ((unsigned long)y & 0xffffUL);
}

static unsigned long encode_unknown_lr(unsigned long lr)
{
    if (g_vu2_base && lr >= g_vu2_base && lr < (g_vu2_base + VU2_TEXT_END))
        return lr - g_vu2_base;
    if (g_vu4_base && lr >= g_vu4_base && lr < (g_vu4_base + VU4_TEXT_END))
        return 0x40000000UL | (lr - g_vu4_base);
    return lr;
}

static void invoke_tracking_on(unsigned long h, int x, int y)
{
    unsigned long obj0 = 0xffUL;
    unsigned long obj1 = 0xffUL;
    if (h <= 16u && g_real_obj_status)
        obj0 = (unsigned long)g_real_obj_status() & 0xffffUL;
    g_real_track_on(x, y);
    if (h <= 16u) {
        if (g_real_obj_status)
            obj1 = (unsigned long)g_real_obj_status() & 0xffffUL;
        a7r3_log_hex("SDK_TTRACK_OBJ=", obj0 | (obj1 << 16));
    }
}

static void cancel_active_tracking_if_needed(void)
{
    if (g_enabled && g_real_obj_status && g_real_touch_mode_off) {
        int st = g_real_obj_status();
        if (st != 0 && st != 3)
            g_real_touch_mode_off();
    }
}

static int is_flex_touch_lr(unsigned long lr)
{
    if (g_vu2_base && lr >= g_vu2_base && lr < (g_vu2_base + VU2_TEXT_END)) {
        unsigned long off = lr - g_vu2_base;
        switch (off) {
        case 0x001c3894UL:
        case 0x001c57d0UL:
        case 0x001c5cbeUL:
        case 0x001c5fd6UL:
        case 0x001c655cUL:
        case 0x001c72f2UL:
        case 0x001c98f0UL:
        case 0x001c9d52UL:
        case 0x005e6570UL:
        case 0x005e6694UL:
        case 0x005e6d26UL:
        case 0x005e7350UL:
            return 1;
        default:
            return 0;
        }
    }
    if (g_vu4_base && lr >= g_vu4_base && lr < (g_vu4_base + VU4_TEXT_END)) {
        unsigned long off = lr - g_vu4_base;
        return (off == VU4_RET_FLEX_TOUCH1 || off == VU4_RET_FLEX_TOUCH2);
    }
    return 0;
}

static int is_eflex_touch_lr(unsigned long lr)
{
    if (g_vu2_base && lr >= g_vu2_base && lr < (g_vu2_base + VU2_TEXT_END)) {
        unsigned long off = lr - g_vu2_base;
        switch (off) {
        case 0x001c5848UL:
        case 0x001c5e8aUL:
        case 0x001c5f58UL:
        case 0x001c65b8UL:
        case 0x001c7344UL:
        case 0x001c9952UL:
        case 0x001c9dc0UL:
        case 0x005e6474UL:
        case 0x005e662aUL:
        case 0x005e6cbcUL:
        case 0x005e737aUL:
            return 1;
        default:
            return 0;
        }
    }
    if (g_vu4_base && lr >= g_vu4_base && lr < (g_vu4_base + VU4_TEXT_END)) {
        unsigned long off = lr - g_vu4_base;
        return (off == VU4_RET_EFLEX_TOUCH1 || off == VU4_RET_EFLEX_TOUCH2);
    }
    return 0;
}

__attribute__((noinline))
static void hook_touch_flex_spot_on(int x, int y)
{
    if (g_enabled && g_real_track_on) {
        unsigned long h = ++g_hits;
        if (h <= 32u)
            a7r3_log_hex("SDK_TTRACK_ON=", pack_xy(x, y));
        invoke_tracking_on(h, x, y);
        return;
    }
    if (g_real_flex_on)
        g_real_flex_on(x, y);
}

__attribute__((noinline))
static void hook_touch_flex_spot_off(void)
{
    cancel_active_tracking_if_needed();
    if (g_real_flex_off)
        g_real_flex_off();
}

__attribute__((noinline))
static int hook_set_af_flex(void *self, int x, int y, int flag)
{
    if (g_enabled && g_real_track_on) {
        unsigned long lr = (unsigned long)(uintptr_t)__builtin_return_address(0) & ~1UL;
        if (is_flex_touch_lr(lr)) {
            unsigned long h = ++g_hits;
            if (h <= 32u)
                a7r3_log_hex("SDK_TTRACK_FLEX=", pack_xy(x, y));
            invoke_tracking_on(h, x, y);
            return 0;
        }
        if (g_flex_lr_logs < 8u) {
            g_flex_lr_logs++;
            a7r3_log_hex("SDK_TTRACK_FLEX_LR=", encode_unknown_lr(lr));
        }
    }
    return g_real_set_af_flex ? g_real_set_af_flex(self, x, y, flag) : 0;
}

__attribute__((noinline))
static int hook_set_af_exp_flex(void *self, int x, int y, int flag)
{
    if (g_enabled && g_real_track_on) {
        unsigned long lr = (unsigned long)(uintptr_t)__builtin_return_address(0) & ~1UL;
        if (is_eflex_touch_lr(lr)) {
            unsigned long h = ++g_hits;
            if (h <= 32u)
                a7r3_log_hex("SDK_TTRACK_EFLEX=", pack_xy(x, y));
            invoke_tracking_on(h, x, y);
            return 0;
        }
        if (g_eflex_lr_logs < 8u) {
            g_eflex_lr_logs++;
            a7r3_log_hex("SDK_TTRACK_EFLEX_LR=", encode_unknown_lr(lr));
        }
    }
    return g_real_set_af_exp_flex ? g_real_set_af_exp_flex(self, x, y, flag) : 0;
}

__attribute__((noinline))
static void hook_reset_flex(void *self)
{
    cancel_active_tracking_if_needed();
    if (g_real_reset_flex)
        g_real_reset_flex(self);
}

__attribute__((noinline))
static void hook_reset_exp_flex(void *self)
{
    cancel_active_tracking_if_needed();
    if (g_real_reset_exp_flex)
        g_real_reset_exp_flex(self);
}

static struct mod_got_slot g_vu2_slots[SLOT_COUNT] = {
    [SLOT_FLEX_SPOT_ON]    = { VU2_GOT_TOUCH_FLEX_SPOT_ON,  VU2_TOUCH_FLEX_SPOT_ON_REAL,  0UL, NULL, 0UL },
    [SLOT_FLEX_SPOT_OFF]   = { VU2_GOT_TOUCH_FLEX_SPOT_OFF, VU2_TOUCH_FLEX_SPOT_OFF_REAL, 0UL, NULL, 0UL },
    [SLOT_SET_AF_FLEX]     = { VU2_GOT_SET_AF_FLEX,         VU2_SET_AF_FLEX_REAL,         0UL, NULL, 0UL },
    [SLOT_SET_AF_EXP_FLEX] = { VU2_GOT_SET_AF_EXP_FLEX,     VU2_SET_AF_EXP_FLEX_REAL,     0UL, NULL, 0UL },
    [SLOT_RESET_FLEX]      = { VU2_GOT_RESET_FLEX,          VU2_RESET_FLEX_REAL,          0UL, NULL, 0UL },
    [SLOT_RESET_EXP_FLEX]  = { VU2_GOT_RESET_EXP_FLEX,      VU2_RESET_EXP_FLEX_REAL,      0UL, NULL, 0UL },
};

static struct mod_got_slot g_vu4_slots[SLOT_COUNT] = {
    [SLOT_FLEX_SPOT_ON]    = { VU4_GOT_TOUCH_FLEX_SPOT_ON,  VU2_TOUCH_FLEX_SPOT_ON_REAL,  0UL, NULL, 0UL },
    [SLOT_FLEX_SPOT_OFF]   = { VU4_GOT_TOUCH_FLEX_SPOT_OFF, VU2_TOUCH_FLEX_SPOT_OFF_REAL, 0UL, NULL, 0UL },
    [SLOT_SET_AF_FLEX]     = { VU4_GOT_SET_AF_FLEX,         VU2_SET_AF_FLEX_REAL,         0UL, NULL, 0UL },
    [SLOT_SET_AF_EXP_FLEX] = { VU4_GOT_SET_AF_EXP_FLEX,     VU2_SET_AF_EXP_FLEX_REAL,     0UL, NULL, 0UL },
    [SLOT_RESET_FLEX]      = { VU4_GOT_RESET_FLEX,          VU2_RESET_FLEX_REAL,          0UL, NULL, 0UL },
    [SLOT_RESET_EXP_FLEX]  = { VU4_GOT_RESET_EXP_FLEX,      VU2_RESET_EXP_FLEX_REAL,      0UL, NULL, 0UL },
};

static void populate_hook_addrs(struct mod_got_slot *tbl)
{
    tbl[SLOT_FLEX_SPOT_ON].hook_addr    = (unsigned long)(uintptr_t)&hook_touch_flex_spot_on;
    tbl[SLOT_FLEX_SPOT_OFF].hook_addr   = (unsigned long)(uintptr_t)&hook_touch_flex_spot_off;
    tbl[SLOT_SET_AF_FLEX].hook_addr     = (unsigned long)(uintptr_t)&hook_set_af_flex;
    tbl[SLOT_SET_AF_EXP_FLEX].hook_addr = (unsigned long)(uintptr_t)&hook_set_af_exp_flex;
    tbl[SLOT_RESET_FLEX].hook_addr      = (unsigned long)(uintptr_t)&hook_reset_flex;
    tbl[SLOT_RESET_EXP_FLEX].hook_addr  = (unsigned long)(uintptr_t)&hook_reset_exp_flex;
}

static int hook_got_table(unsigned long mod_base, unsigned long plt0_off,
                          struct mod_got_slot *tbl, const char *mismatch_tag)
{
    volatile unsigned long *cand_slots[SLOT_COUNT];
    unsigned long cur_vals[SLOT_COUNT];
    unsigned i;

    if (!mod_base || !g_vu2_base)
        return -1;

    populate_hook_addrs(tbl);

    /* Validate all 6 GOT slots before patching any of them (all-or-nothing). */
    for (i = 0u; i < SLOT_COUNT; i++) {
        unsigned long expected_real = g_vu2_base + tbl[i].vu2_real_off;
        unsigned long lazy_plt0 = mod_base + plt0_off;
        cand_slots[i] = (volatile unsigned long *)(mod_base + tbl[i].got_off);
        if (!a7r3_pm_writable((const void *)cand_slots[i], 4u)) {
            a7r3_log_hex(mismatch_tag, i);
            return -2;
        }
        cur_vals[i] = *cand_slots[i];
        if (cur_vals[i] != expected_real && cur_vals[i] != lazy_plt0) {
            a7r3_log_hex(mismatch_tag, cur_vals[i]);
            return -2;
        }
    }

    for (i = 0u; i < SLOT_COUNT; i++) {
        tbl[i].slot = cand_slots[i];
        tbl[i].orig_val = cur_vals[i];
    }

    a7r3_dsb();
    for (i = 0u; i < SLOT_COUNT; i++)
        *tbl[i].slot = tbl[i].hook_addr;
    a7r3_dsb();
    return 0;
}

static void unhook_got_table(const char *mod_needle, unsigned long hooked_base,
                             struct mod_got_slot *tbl)
{
    unsigned i;
    unsigned long cur_base = a7r3_mod_base(mod_needle);
    if (cur_base && cur_base == hooked_base) {
        for (i = 0u; i < SLOT_COUNT; i++) {
            if (tbl[i].slot &&
                a7r3_pm_writable((const void *)tbl[i].slot, 4u) &&
                *tbl[i].slot == tbl[i].hook_addr) {
                *tbl[i].slot = tbl[i].orig_val;
            }
        }
        a7r3_dsb();
    }
    for (i = 0u; i < SLOT_COUNT; i++) {
        tbl[i].slot = NULL;
        tbl[i].orig_val = 0UL;
    }
}

static int try_hook_vu4(void)
{
    unsigned long vu4;

    if (g_vu4_hooked)
        return 0;
    if (!g_vu2_base)
        return -1;

    vu4 = a7r3_mod_base("/viewUnified4.so");
    if (!vu4) {
        a7r3_maps_reload();
        vu4 = a7r3_mod_base("/viewUnified4.so");
    }
    if (!vu4)
        return -1;

    if (hook_got_table(vu4, VU4_PLT0, g_vu4_slots, "SDK_TTRACK_VU4_MISMATCH=") != 0)
        return -2;

    g_vu4_base = vu4;
    g_vu4_hooked = 1;
    a7r3_log_hex("SDK_TTRACK_VU4_HOOK=", 1UL);
    return 0;
}

int a7r3_touch_track_install(void)
{
    unsigned long vu2;
    unsigned i;

    g_vu2_base = 0UL;
    g_vu4_base = 0UL;
    for (i = 0u; i < SLOT_COUNT; i++) {
        g_vu2_slots[i].slot = NULL;
        g_vu2_slots[i].orig_val = 0UL;
        g_vu4_slots[i].slot = NULL;
        g_vu4_slots[i].orig_val = 0UL;
    }
    g_real_flex_on = NULL;
    g_real_flex_off = NULL;
    g_real_set_af_flex = NULL;
    g_real_set_af_exp_flex = NULL;
    g_real_reset_flex = NULL;
    g_real_reset_exp_flex = NULL;
    g_real_track_on = NULL;
    g_real_obj_status = NULL;
    g_real_touch_mode_off = NULL;
    g_ready = 0;
    g_vu2_hooked = 0;
    g_vu4_hooked = 0;
    g_enabled = 0;
    g_kmod_ready = 0;
    g_kmod_boot_state = 0;
    g_hits = 0UL;
    g_flex_lr_logs = 0UL;
    g_eflex_lr_logs = 0UL;

    vu2 = a7r3_mod_base("/viewUnified2.so");
    if (!vu2) {
        a7r3_maps_reload();
        vu2 = a7r3_mod_base("/viewUnified2.so");
    }
    if (!vu2) {
        a7r3_log_str("SDK_TTRACK_NO_VU2\n");
        return -1;
    }

    g_real_flex_on         = (touch_flex_on_fn)(uintptr_t)(vu2 + VU2_TOUCH_FLEX_SPOT_ON_REAL);
    g_real_flex_off        = (touch_flex_off_fn)(uintptr_t)(vu2 + VU2_TOUCH_FLEX_SPOT_OFF_REAL);
    g_real_set_af_flex     = (set_af_flex_fn)(uintptr_t)(vu2 + VU2_SET_AF_FLEX_REAL);
    g_real_set_af_exp_flex = (set_af_flex_fn)(uintptr_t)(vu2 + VU2_SET_AF_EXP_FLEX_REAL);
    g_real_reset_flex      = (reset_flex_fn)(uintptr_t)(vu2 + VU2_RESET_FLEX_REAL);
    g_real_reset_exp_flex  = (reset_flex_fn)(uintptr_t)(vu2 + VU2_RESET_EXP_FLEX_REAL);
    g_real_track_on        = (tracking_on_fn)(uintptr_t)(vu2 + VU2_TRACKING_ON_REAL);
    g_real_obj_status      = (obj_track_status_fn)(uintptr_t)(vu2 + VU2_OBJ_TRACK_STATUS_REAL);
    g_real_touch_mode_off  = (touch_mode_off_fn)(uintptr_t)(vu2 + VU2_SET_TOUCH_MODE_OFF_REAL);
    g_vu2_base = vu2;

    if (hook_got_table(vu2, VU2_PLT0, g_vu2_slots, "SDK_TTRACK_VU2_MISMATCH=") == 0) {
        g_vu2_hooked = 1;
        a7r3_log_hex("SDK_TTRACK_VU2_HOOK=", 1UL);
    }

    g_ready = (g_vu2_hooked || g_vu4_hooked) ? 1 : 0;
    try_hook_vu4();
    if (g_vu2_hooked || g_vu4_hooked)
        g_ready = 1;

    a7r3_log_hex("SDK_TTRACK_READY=",
                 (g_vu2_hooked ? 0x10000UL : 0UL) |
                 (g_vu4_hooked ? 0x20000UL : 0UL) |
                 (unsigned long)g_ready);
    {
        long krc = ttrack_kmod_cmd(A7R3_TTRACK_CMD_QUERY);
        if (krc >= 0L) {
            g_kmod_ready = 1;
            g_kmod_boot_state = krc ? 1 : 0;
            a7r3_log_hex("SDK_TTRACK_KMOD_BOOT=", (unsigned long)g_kmod_boot_state);
        }
    }
    return g_ready ? 0 : -1;
}

void a7r3_touch_track_tick(void)
{
    if (g_vu2_base && !g_vu4_hooked) {
        if (try_hook_vu4() == 0)
            g_ready = 1;
    }
}

void a7r3_touch_track_remove(void)
{
    g_enabled = 0;
    a7r3_dsb();

    if (g_kmod_ready) {
        ttrack_kmod_cmd(g_kmod_boot_state ? A7R3_TTRACK_CMD_ON : A7R3_TTRACK_CMD_OFF);
        g_kmod_ready = 0;
        g_kmod_boot_state = 0;
    }

    if (g_vu2_hooked || g_vu4_hooked) {
        a7r3_maps_reload();
        if (g_vu2_hooked)
            unhook_got_table("/viewUnified2.so", g_vu2_base, g_vu2_slots);
        if (g_vu4_hooked)
            unhook_got_table("/viewUnified4.so", g_vu4_base, g_vu4_slots);
    }

    g_vu4_base = 0UL;
    g_vu2_base = 0UL;
    g_real_flex_on = NULL;
    g_real_flex_off = NULL;
    g_real_set_af_flex = NULL;
    g_real_set_af_exp_flex = NULL;
    g_real_reset_flex = NULL;
    g_real_reset_exp_flex = NULL;
    g_real_track_on = NULL;
    g_real_obj_status = NULL;
    g_real_touch_mode_off = NULL;
    g_vu2_hooked = 0;
    g_vu4_hooked = 0;
    g_ready = 0;
    a7r3_log_hex("SDK_TTRACK_REMOVE=", 1UL);
}

void a7r3_touch_track_reset(void)
{
    a7r3_touch_track_set_enabled(0);
}

int a7r3_touch_track_is_ready(void)
{
    return g_ready ? 1 : 0;
}

int a7r3_touch_track_get_enabled(void)
{
    return g_enabled ? 1 : 0;
}

void a7r3_touch_track_set_enabled(int on)
{
    int want = on ? 1 : 0;
    long krc;

    if (want) {
        if (!g_vu2_base)
            return;
        if (!g_vu4_hooked)
            try_hook_vu4();
        if (a7r3_staple_track_is_ready() && !a7r3_staple_track_get_enabled())
            a7r3_staple_track_set_enabled(1);
        if (!g_kmod_ready) {
            krc = ttrack_kmod_cmd(A7R3_TTRACK_CMD_QUERY);
            if (krc >= 0L) {
                g_kmod_ready = 1;
                g_kmod_boot_state = krc ? 1 : 0;
            }
        }
        if (g_kmod_ready) {
            krc = ttrack_kmod_cmd(A7R3_TTRACK_CMD_ON);
            a7r3_log_hex("SDK_TTRACK_KMOD=", (krc >= 0L) ? (unsigned long)krc : 0x80000000UL);
        }
    } else if (g_kmod_ready) {
        krc = ttrack_kmod_cmd(A7R3_TTRACK_CMD_OFF);
        a7r3_log_hex("SDK_TTRACK_KMOD=", (krc >= 0L) ? (unsigned long)krc : 0x80000000UL);
    }
    g_enabled = want;
    a7r3_dsb();
    a7r3_log_hex("SDK_TTRACK_EN=", (unsigned long)want);
}

unsigned long a7r3_touch_track_get_hits(void)
{
    return g_hits;
}
