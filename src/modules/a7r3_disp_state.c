/* Pure-RAM DISP state tracker + native Photo histogram X-offset patch
 * for Sony ILCE-7RM3 v3.10.
 *
 * Note: libObj.so's getResID GOT slot (0x0121a5c0) is owned exclusively by
 * a7r3_dual_hud.c, which forwards every ResourceLayoutParser res_id here via
 * a7r3_disp_state_on_res().
 */
#include "a7r3_disp_state.h"
#include "a7r3_dual_hud.h"
#include "a7r3_sys.h"

#define SYS_MPROTECT           125
#define PROT_READ              1
#define PROT_WRITE             2

#define HIST_X_OFF             0x7cd5UL
#define HIST_OLD_X             500u
#define HIST_NEW_X             430u

/* Photo LCD DISP RES_IDs (viewStlrec.uxc) */
#define RES_ST_WITH_INFO_LR    0x02008026u
#define RES_ST_INFO_OFF_LR     0x02008027u
#define RES_ST_GRAPH_LR        0x02008028u
#define RES_ST_LEVEL_LR        0x02008029u
#define RES_ST_HISTOGRAM_LR    0x0200802au

/* Movie LCD/EVF DISP RES_IDs (viewmovierecpatch.uxc) */
#define RES_MV_INFO_ON_LR      0x0203a01du
#define RES_MV_LEVEL_LR        0x0203a01fu
#define RES_MV_GRAPH_LR        0x0203a027u
#define RES_MV_HISTOGRAM_LR    0x0203a029u

static unsigned long g_mc_base;
static int g_mc_patched;
static unsigned g_last_try_ms;

static volatile unsigned long g_last_res;
static volatile int g_left_bar = 1; /* default safe: avoid covering icons before first DISP */

static uint16_t rd_u16(const uint8_t *p)
{
    return (uint16_t)((unsigned)p[0] | ((unsigned)p[1] << 8));
}

static void wr_u16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)(v >> 8);
}

void a7r3_disp_state_on_res(unsigned res)
{
    switch (res) {
    case RES_ST_INFO_OFF_LR:
    case RES_ST_GRAPH_LR:
    case RES_ST_HISTOGRAM_LR:
    case RES_MV_LEVEL_LR:
    case RES_MV_HISTOGRAM_LR:
        g_last_res = res;
        g_left_bar = 0;
        break;
    case RES_ST_LEVEL_LR:
        g_last_res = res;
        /* When v2 dual-HUD is active, mode 4 (0x29) shows full WITH_INFO icons
         * including the left vertical column. */
        g_left_bar = (a7r3_dual_hud_get_enabled() && a7r3_dual_hud_has_v2()) ? 1 : 0;
        break;
    case RES_ST_WITH_INFO_LR:
    case RES_MV_INFO_ON_LR:
    case RES_MV_GRAPH_LR:
        g_last_res = res;
        g_left_bar = 1;
        break;
    default:
        break;
    }
}

static void try_patch_hist_x(void)
{
    if (g_mc_patched)
        return;
    if (!g_mc_base)
        g_mc_base = a7r3_mod_base("/master_camera.uxc");
    if (!g_mc_base)
        return;
    {
        uint8_t *px = (uint8_t *)(g_mc_base + HIST_X_OFF);
        if (rd_u16(px) == HIST_OLD_X && rd_u16(px + 5u) == 348u) {
            if (a7r3_sys3(SYS_MPROTECT, (long)(g_mc_base + 0x7000UL), 0x1000L,
                          PROT_READ | PROT_WRITE) == 0) {
                wr_u16(px, HIST_NEW_X);
                a7r3_dsb();
                (void)a7r3_sys3(SYS_MPROTECT, (long)(g_mc_base + 0x7000UL), 0x1000L,
                                PROT_READ);
                g_mc_patched = 1;
                a7r3_log_str("SDK_HIST_SHIFT=0x1\n");
            }
        }
    }
}

int a7r3_disp_state_install(void)
{
    g_last_try_ms = 0u;
    try_patch_hist_x();
    a7r3_log_str("SDK_DISPSTATE_OK\n");
    return 0;
}

void a7r3_disp_state_tick(void)
{
    unsigned now;
    if (g_mc_patched)
        return;
    now = a7r3_now_ms();
    if ((unsigned)(now - g_last_try_ms) < 500u)
        return;
    g_last_try_ms = now;
    a7r3_maps_reload();
    try_patch_hist_x();
}

int a7r3_disp_has_left_bar(void)
{
    return g_left_bar;
}

unsigned long a7r3_disp_last_res(void)
{
    return g_last_res;
}

void a7r3_disp_state_remove(void)
{
    if (g_mc_patched && g_mc_base) {
        if (a7r3_sys3(SYS_MPROTECT, (long)(g_mc_base + 0x7000UL), 0x1000L,
                      PROT_READ | PROT_WRITE) == 0) {
            wr_u16((uint8_t *)(g_mc_base + HIST_X_OFF), HIST_OLD_X);
            a7r3_dsb();
            (void)a7r3_sys3(SYS_MPROTECT, (long)(g_mc_base + 0x7000UL), 0x1000L,
                            PROT_READ);
        }
        g_mc_patched = 0;
    }
}
