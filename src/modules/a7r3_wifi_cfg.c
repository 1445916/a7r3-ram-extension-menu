#include "a7r3_wifi_cfg.h"
#include "../core/a7r3_sys.h"

/* Persisted Wi-Fi band configuration (Backup entries), driven by the camera's
 * own helper /usr/bin/bk.elf so we never have to re-implement the Backup
 * format.  Everything is idempotent: pressing the item twice writes, pressing
 * the restore item twice puts the factory values back.
 */

#define WFC_READ_FILE  "/tmp_bt/wifi_read.txt"
#define WFC_APPLY_FILE "/tmp_bt/wifi_apply.txt"
#define WFC_REST_FILE  "/tmp_bt/wifi_restore.txt"

#define WFC_CONFIRM_MS 15000u

/* Provided by libc-2.11.2.so (spawns /bin/sh).  Declared here because the
 * add-on is built freestanding, without <stdlib.h>. */
extern int system(const char *command);

static volatile unsigned g_wfc_installed;
static volatile unsigned g_wfc_5g;
static volatile unsigned g_wfc_busy;
static unsigned g_wfc_arm_ms;
static unsigned g_wfc_arm_which;

static int wfc_file_has(const char *path, const char *needle)
{
    char buf[384];
    int fd, n, hit;

    fd = a7r3_open(path, 0, 0);
    if (fd < 0)
        return -1;
    n = (int)a7r3_read(fd, buf, sizeof(buf) - 1u);
    a7r3_close(fd);
    if (n <= 0)
        return -1;
    buf[n] = 0;
    hit = a7r3_str_has(buf, needle);
    return hit ? 1 : 0;
}

int a7r3_wifi_cfg_detect(void)
{
    int rc;

    a7r3_unlink(WFC_READ_FILE);
    rc = system("/usr/bin/bk.elf r 00a50006 > /tmp_bt/wifi_read.txt 2>&1");
    (void)rc;
    rc = wfc_file_has(WFC_READ_FILE, "02,");
    if (rc >= 0) {
        g_wfc_5g = (rc == 1) ? 1u : 0u;
        a7r3_log_hex("SDK_WFC_DETECT=", g_wfc_5g);
    } else {
        a7r3_log_str("SDK_WFC_NOREAD\n");
    }
    return (int)g_wfc_5g;
}

int a7r3_wifi_cfg_apply(void)
{
    int rc;

    if (g_wfc_busy)
        return -1;
    g_wfc_busy = 1u;
    a7r3_log_str("SDK_WFC_APPLY\n");
    a7r3_unlink(WFC_APPLY_FILE);
    rc = system("/usr/bin/bk.elf w 01071563 01 > /tmp_bt/wifi_apply.txt 2>&1");
    rc |= system("/usr/bin/bk.elf w 00a50006 02 >> /tmp_bt/wifi_apply.txt 2>&1");
    rc |= system("/usr/bin/bk.elf w 013e0022 02 5f >> /tmp_bt/wifi_apply.txt 2>&1");
    rc |= system("/usr/bin/bk.elf s >> /tmp_bt/wifi_apply.txt 2>&1");
    g_wfc_busy = 0u;
    g_wfc_5g = 1u;
    a7r3_log_hex("SDK_WFC_APPLY_RC=", (unsigned long)(rc & 0xff));
    return 0;
}

int a7r3_wifi_cfg_restore(void)
{
    int rc;

    if (g_wfc_busy)
        return -1;
    g_wfc_busy = 1u;
    a7r3_log_str("SDK_WFC_RESTORE\n");
    a7r3_unlink(WFC_REST_FILE);
    rc = system("/usr/bin/bk.elf w 00a50006 09 > /tmp_bt/wifi_restore.txt 2>&1");
    rc |= system("/usr/bin/bk.elf w 01071563 00 >> /tmp_bt/wifi_restore.txt 2>&1");
    rc |= system("/usr/bin/bk.elf w 013e0022 01 0b >> /tmp_bt/wifi_restore.txt 2>&1");
    rc |= system("/usr/bin/bk.elf s >> /tmp_bt/wifi_restore.txt 2>&1");
    g_wfc_busy = 0u;
    g_wfc_5g = 0u;
    a7r3_log_hex("SDK_WFC_RESTORE_RC=", (unsigned long)(rc & 0xff));
    return 0;
}

/* Two presses within 15 s: a cheap guard against an accidental flash write. */
int a7r3_wifi_cfg_press(unsigned which)
{
    unsigned now = a7r3_now_ms();

    if (g_wfc_arm_which == which && (now - g_wfc_arm_ms) <= WFC_CONFIRM_MS) {
        g_wfc_arm_which = 0u;
        if (which == 1u)
            return a7r3_wifi_cfg_apply();
        return a7r3_wifi_cfg_restore();
    }
    g_wfc_arm_which = which;
    g_wfc_arm_ms = now;
    a7r3_log_hex("SDK_WFC_ARM=", which);
    return 1;
}

/* Menu entry point: 1 = enable 5 GHz (writes Backup), 0 = restore factory. */
int a7r3_wifi_cfg_set(unsigned enable)
{
    if (g_wfc_busy)
        return -1;
    if (enable && !g_wfc_5g)
        return a7r3_wifi_cfg_apply();
    if (!enable && g_wfc_5g)
        return a7r3_wifi_cfg_restore();
    a7r3_log_hex("SDK_WFC_NOOP=", enable);
    return 0;
}

int a7r3_wifi_cfg_active(void)
{
    return (int)g_wfc_5g;
}

int a7r3_wifi_cfg_install(void)
{
    if (g_wfc_installed)
        return 0;
    if (!a7r3_comm_is_im())
        return -1;
    g_wfc_installed = 1u;
    (void)a7r3_wifi_cfg_detect();
    return 0;
}

void a7r3_wifi_cfg_remove(void)
{
    g_wfc_installed = 0u;
}

void a7r3_wifi_cfg_tick(void)
{
    static unsigned last;
    unsigned want;

    if (!g_wfc_installed)
        return;
    want = g_wfc_5g;
    if (want == last)
        return;
    last = want;
    /* Keep the runtime band patch (three "movs r1,#1" sites in
     * libNetService.so) in sync with what the Backup says, using the same
     * gate file the band module already watches. */
    if (want) {
        int fd = a7r3_open("/tmp_bt/wifi5g", 0x241, 0600);
        if (fd >= 0)
            a7r3_close(fd);
    } else {
        a7r3_unlink("/tmp_bt/wifi5g");
    }
}
