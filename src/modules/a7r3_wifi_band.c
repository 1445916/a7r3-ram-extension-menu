#include "a7r3_wifi_band.h"
#include "../core/a7r3_sys.h"

#define WFB_LIB      "/libNetService.so"
#define WFB_GATE     "/tmp_bt/wifi5g"

/* NsP2PStartGroupOwner() file offsets, verified against fw 3.10. */
#define WFB_FN_OFF     0x5da10u
#define WFB_SITE_A     0x5dbe2u
#define WFB_SITE_B     0x5dcd2u
#define WFB_SITE_C     0x5dcfeu
#define WFB_PATCH_PAGE 0x1000u

#define WFB_SYS_MPROTECT 125

static unsigned long g_wfb_base;
static volatile unsigned g_wfb_patched;
static volatile unsigned g_wfb_installed;
static unsigned g_wfb_last_ms;

static int wfb_gate_open(void)
{
    return a7r3_file_exists(WFB_GATE) ? 1 : 0;
}

static int wfb_protect(unsigned long addr)
{
    unsigned long page = addr & ~(unsigned long)(WFB_PATCH_PAGE - 1u);
    long rc;

    rc = a7r3_sys3(WFB_SYS_MPROTECT, (long)page, (long)(WFB_PATCH_PAGE * 2u), 7);
    return rc == 0 ? 0 : -1;
}

static int wfb_unprotect(unsigned long addr)
{
    unsigned long page = addr & ~(unsigned long)(WFB_PATCH_PAGE - 1u);

    return a7r3_sys3(WFB_SYS_MPROTECT, (long)page, (long)(WFB_PATCH_PAGE * 2u), 5) == 0 ? 0 : -1;
}

static int wfb_check_site(unsigned long addr)
{
    const volatile unsigned char *p = (const volatile unsigned char *)addr;

    /* movs r1,#imm encoded little endian as 01 21 / 02 21 */
    if (p[1] != 0x21u)
        return 0;
    return (p[0] == 0x01u || p[0] == 0x02u) ? 1 : 0;
}

static int wfb_apply(unsigned long base, unsigned char value)
{
    const unsigned long sites[3] = { WFB_SITE_A, WFB_SITE_B, WFB_SITE_C };
    unsigned long addrs[3];
    int i;

    for (i = 0; i < 3; i++)
        addrs[i] = base + sites[i];

    if (wfb_protect(addrs[0]) != 0) {
        a7r3_log_str("SDK_WFB_MPROT=FAIL\n");
        return -1;
    }

    for (i = 0; i < 3; i++) {
        volatile unsigned char *p = (volatile unsigned char *)addrs[i];
        if (!wfb_check_site(addrs[i])) {
            (void)wfb_unprotect(addrs[0]);
            a7r3_log_hex("SDK_WFB_BAD_SITE=", sites[i]);
            return -1;
        }
        p[0] = value;
    }

    a7r3_dsb();
    (void)wfb_unprotect(addrs[0]);
    /* the two other sites may sit in the following page */
    (void)wfb_unprotect(addrs[2]);

    a7r3_log_hex("SDK_WFB_PATCH=", (unsigned long)value);
    return 0;
}


/* ------------------------------------------------------------------ */
/* Layer 2 (RAM only): libWlanResource.so builds the NVRAM path        */
/*   /usr/share/network/nvram/{high,low}/bcm4339_{H,L}_%02d.txt        */
/* We redirect that prefix to /tmp_bt/nvram (tmpfs) by patching the    */
/* string in the module's .rodata, and the tmpfs copy of the 09 table   */
/* is filled with the 5 GHz NVRAM (ccode=XR regrev=76) beforehand.      */
/* flash is never written.                                             */
/* ------------------------------------------------------------------ */

#define WFB_WLAN_LIB   "/libWlanResource.so"
#define WFB_OLD_PREFIX "/usr/share/network/nvram/"
#define WFB_NEW_PREFIX "/tmp_bt/nvram////////////"
#define WFB_GATE_NV   "/tmp_bt/nvram5g"
#define WFB_SCAN_BYTES 0x8800u

static unsigned long g_wfb_wlan_base;
static volatile unsigned g_wfb_path_patched;

static int wfb_prefix_at(const unsigned char *p)
{
    static const char oldp[25] = WFB_OLD_PREFIX;
    int i;

    for (i = 0; i < 25; i++) {
        if (p[i] != (unsigned char)oldp[i])
            return 0;
    }
    return 1;
}

static int wfb_redirect_nvram_path(void)
{
    static const char newp[25] = WFB_NEW_PREFIX;
    unsigned char *base;
    unsigned off;
    int hits = 0;

    base = (unsigned char *)g_wfb_wlan_base;
    if (!base) {
        a7r3_log_str("SDK_WFB_NOWLAN\n");
        return -1;
    }
    a7r3_maps_reload();

    for (off = 0; off + 25u <= WFB_SCAN_BYTES; off++) {
        unsigned char *p = base + off;
        unsigned long page;
        int i, ok = 1;

        if ((off & 0xfffu) == 0u) {
            if (!a7r3_pm_readable(p, 0x1000u)) {
                off += 0xfffu;
                continue;
            }
        }
        if (p[0] != (unsigned char)'/')
            continue;
        if (!wfb_prefix_at(p))
            continue;

        /* 25-byte prefix never crosses a page here, but clamp anyway */
        page = ((unsigned long)p) & ~(unsigned long)(WFB_PATCH_PAGE - 1u);
        if (wfb_protect(page) != 0)
            return -2;

        for (i = 0; i < 25; i++) {
            if (p[i] != (unsigned char)WFB_OLD_PREFIX[i]) { ok = 0; break; }
        }
        if (!ok) {
            (void)wfb_unprotect(page);
            continue;
        }
        for (i = 0; i < 25; i++)
            p[i] = (unsigned char)newp[i];
        a7r3_dsb();
        (void)wfb_unprotect(page);
        hits++;
    }

    if (hits) {
        g_wfb_path_patched = 1u;
        a7r3_log_hex("SDK_WFB_NVPATH=", (unsigned long)hits);
    } else {
        a7r3_log_str("SDK_WFB_NONVMSTR\n");
    }
    return hits ? 0 : -3;
}

int a7r3_wifi_band_install(void)
{
    const volatile unsigned char *fn;

    if (g_wfb_installed)
        return 0;
    if (!a7r3_comm_is_im())
        return -1;

    g_wfb_base = (unsigned long)a7r3_mod_base(WFB_LIB);
    if (!g_wfb_base || !a7r3_pm_readable((const void *)(g_wfb_base + WFB_FN_OFF), 8u)) {
        a7r3_log_str("SDK_WFB_NOBASE\n");
        return -2;
    }

    fn = (const volatile unsigned char *)(g_wfb_base + WFB_FN_OFF);
    /* ldr r2,[pc,#..]; movs r3,#0 -- first four bytes of NsP2PStartGroupOwner */
    if (fn[0] != 0xd3u || fn[1] != 0x4au || fn[2] != 0x00u || fn[3] != 0x23u) {
        a7r3_log_hex("SDK_WFB_NOANCHOR=", g_wfb_base);
        return -3;
    }

    g_wfb_wlan_base = (unsigned long)a7r3_mod_base(WFB_WLAN_LIB);
    if (g_wfb_wlan_base && a7r3_file_exists(WFB_GATE_NV))
        (void)wfb_redirect_nvram_path();
    else if (g_wfb_wlan_base)
        a7r3_log_str("SDK_WFB_NVSKIP\n");
    else
        a7r3_log_str("SDK_WFB_NOWLAN\n");

    g_wfb_installed = 1u;
    g_wfb_last_ms = a7r3_now_ms();
    a7r3_log_hex("SDK_WFB_BASE=", g_wfb_base);
    return 0;
}

void a7r3_wifi_band_remove(void)
{
    if (!g_wfb_installed)
        return;
    if (g_wfb_patched)
        (void)wfb_apply(g_wfb_base, 0x01u);
    g_wfb_patched = 0u;
    g_wfb_installed = 0u;
    g_wfb_base = 0ul;
}

int a7r3_wifi_band_active(void)
{
    return g_wfb_patched ? 1 : 0;
}

void a7r3_wifi_band_tick(void)
{
    unsigned now;

    if (!g_wfb_installed)
        return;

    now = a7r3_now_ms();
    if (now - g_wfb_last_ms < 500u)
        return;
    g_wfb_last_ms = now;

    if (wfb_gate_open()) {
        if (!g_wfb_patched && wfb_apply(g_wfb_base, 0x02u) == 0) {
            g_wfb_patched = 1u;
            a7r3_log_str("SDK_WFB_ON\n");
        }
    } else if (g_wfb_patched) {
        (void)wfb_apply(g_wfb_base, 0x01u);
        g_wfb_patched = 0u;
        a7r3_log_str("SDK_WFB_OFF\n");
    }
}
