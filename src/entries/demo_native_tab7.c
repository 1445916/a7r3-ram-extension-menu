#include "a7r3_sys.h"
#include "a7r3_fb.h"
#include "a7r3_input.h"
#include "a7r3_dual_hud.h"
#include "a7r3_pb_focus.h"
#include "a7r3_pb_pinch.h"
#include "a7r3_wifi_band.h"
#include "a7r3_wifi_cfg.h"
#include "a7r3_shutter_sfx.h"
#include "a7r3_menu_touch.h"
#include "a7r3_native_tab7.h"

#define GATE_ARM  "/tmp_bt/addon_arm"
#define GATE_OFF  "/tmp_bt/addon_off"
#define GATE_QUIT "/tmp_bt/addon_quit"

extern int pthread_create(unsigned long *tid, const void *attr,
                          void *(*fn)(void *), void *arg)
    __attribute__((weak));

/* Single-instance guard: every dlopen of this module gets its own copy of the
 * statics, so the address of g_inst_token is a per-instance id. Whoever wrote
 * the token last owns the camera; older instances notice the change and quit
 * through the normal teardown path. */
static volatile unsigned g_inst_token;

static unsigned inst_token_self(void)
{
    return (unsigned)(unsigned long)&g_inst_token;
}

static int inst_token_read(unsigned *out)
{
    char buf[4];
    int fd = a7r3_open("/tmp_bt/addon_tok", 0, 0);
    int n;
    if (fd < 0)
        return 0;
    n = a7r3_read(fd, buf, 4);
    a7r3_close(fd);
    if (n != 4)
        return 0;
    *out = (unsigned)(unsigned char)buf[0] |
           ((unsigned)(unsigned char)buf[1] << 8) |
           ((unsigned)(unsigned char)buf[2] << 16) |
           ((unsigned)(unsigned char)buf[3] << 24);
    return 1;
}

static void inst_token_write(void)
{
    char buf[4];
    unsigned tok = inst_token_self();
    int fd;
    buf[0] = (char)(tok & 0xffu);
    buf[1] = (char)((tok >> 8) & 0xffu);
    buf[2] = (char)((tok >> 16) & 0xffu);
    buf[3] = (char)((tok >> 24) & 0xffu);
    a7r3_unlink("/tmp_bt/addon_tok");
    fd = a7r3_open("/tmp_bt/addon_tok", 0x241, 0600);
    if (fd >= 0) {
        a7r3_write(fd, buf, 4);
        a7r3_close(fd);
    }
}

static int inst_token_changed(void)
{
    unsigned tok = 0u;
    if (!inst_token_read(&tok))
        return 1;
    return (tok != inst_token_self()) ? 1 : 0;
}

static void *native_tab7_worker(void *arg)
{
    unsigned last_gate_ms = 0u;
    unsigned last_sfx_ms = 0u;
    unsigned last_spy_ms = 0u;
    unsigned last_ckey_ms = 0u;
    int key_spy = 0;
    unsigned key_spy_lines = 0u;

    (void)arg;

    a7r3_log_init("/tmp_bt/addon.log");
    a7r3_log_str("SDK_TAB7_ALIVE\n");
    a7r3_maps_reload();
    inst_token_write();

    if (a7r3_fb_open() != 0) {
        a7r3_log_str("SDK_FB_FAIL\n");
        return NULL;
    }

    /* Native Route A1 never draws a full-screen overlay; keep guard=0 & swallow=0
     * so Sony's GPU UI runs at full native frame rate with zero flicker overhead. */
    a7r3_fb_install_ioctl_hook();
    a7r3_fb_set_guard_active(0);

    a7r3_input_install();
    a7r3_input_set_swallow(0, 0);

    a7r3_dual_hud_install();
    a7r3_pb_focus_install();
    /* a7r3_pb_pinch is armed lazily from the worker tick the first time the menu
     * item is switched on, so a stock boot installs exactly the built-in hooks.
     * Only the two native module bases are resolved here, on the boot path that
     * every other module already uses. */
    a7r3_pb_pinch_prime();
    a7r3_wifi_band_install();
    a7r3_wifi_cfg_install();
    a7r3_shutter_sfx_install();
    a7r3_shutter_sfx_refresh_state();
    a7r3_menu_touch_install();

    if (a7r3_native_tab7_install() != 0)
        a7r3_log_str("SDK_TAB7_INSTALL_ERR\n");

    for (;;) {
        unsigned now;
        unsigned mh = 0, gh = 0, th = 0;
        unsigned dp = 0, dg = 0, dr = 0;
        unsigned mt_taps = 0, mt_acts = 0;
        unsigned pn_samples = 0, pn_steps = 0, pn_rejects = 0, pn_drops = 0;

        a7r3_nanosleep_ms(a7r3_menu_touch_get_enabled() ? 15u : 25u);
        now = a7r3_now_ms();

        if ((unsigned)(now - last_gate_ms) >= 200u) {
            last_gate_ms = now;
            if (a7r3_file_exists(GATE_QUIT) || inst_token_changed()) {
                a7r3_input_set_ev_dial_shield(0);
                a7r3_dual_hud_set_enabled(0);
                a7r3_pb_focus_set_enabled(0);
                a7r3_pb_pinch_set_enabled(0);
                a7r3_shutter_sfx_set_enabled(0);
                a7r3_menu_touch_set_enabled(0);

                a7r3_native_tab7_remove();
                a7r3_menu_touch_remove();
                a7r3_shutter_sfx_uninstall();
                a7r3_pb_pinch_remove();
                a7r3_wifi_cfg_remove();
            a7r3_wifi_band_remove();
                a7r3_pb_focus_remove();
                a7r3_dual_hud_remove();
                a7r3_input_remove();
                a7r3_fb_remove_ioctl_hook();
                a7r3_fb_close();
                a7r3_log_str("SDK_TAB7_QUIT\n");
                return NULL;
            }
        }

        if ((unsigned)(now - last_sfx_ms) >= 500u) {
            last_sfx_ms = now;
            a7r3_shutter_sfx_refresh_state();
        }

        if ((unsigned)(now - last_spy_ms) >= 500u) {
            last_spy_ms = now;
            key_spy = (a7r3_file_exists("/tmp_bt/dbg") && a7r3_file_exists("/tmp_bt/keylog")) ? 1 : 0;
            /* Remote switch used while debugging over USB: the file content is
             * '0' or '1' and is consumed after applying. */
            if ((a7r3_file_exists("/tmp_bt/dbg") && a7r3_file_exists("/tmp_bt/pinch_set"))) {
                int fd = a7r3_open("/tmp_bt/pinch_set", 0, 0);
                if (fd >= 0) {
                    char vb[4];
                    int vn = a7r3_read(fd, vb, sizeof(vb));
                    a7r3_close(fd);
                    if (vn > 0) {
                        a7r3_pb_pinch_set_enabled(vb[0] == '1' ? 1 : 0);
                        a7r3_log_hex("SDK_PINCH_REMOTE=", vb[0] == '1' ? 1UL : 0UL);
                    }
                }
                a7r3_unlink("/tmp_bt/pinch_set");
            }
        }

        a7r3_menu_touch_tick();
        a7r3_pb_focus_tick(0);
        a7r3_pb_pinch_tick(a7r3_menu_touch_menu_open());
        a7r3_wifi_band_tick();
        a7r3_wifi_cfg_tick();

        /* Temporary read-only key spy: while /tmp_bt/keylog exists every physical
         * key / wheel message is mirrored into the log so a body button can be
         * identified by the code it emits. Nothing is consumed or altered. */
        if (key_spy) {
            struct a7r3_key_raw kr;
            a7r3_input_set_key_watch(1);
            while (a7r3_input_poll_key_raw(&kr)) {
                if (key_spy_lines < 200u) {
                    key_spy_lines++;
                    a7r3_log_hex("SDK_KEY0=", (unsigned long)kr.w0);
                    a7r3_log_hex("SDK_KEY1=", (unsigned long)kr.w1);
                    a7r3_log_hex("SDK_KEY2=", (unsigned long)kr.w2);
                    a7r3_log_hex("SDK_KEY3=", (unsigned long)kr.w3);
                }
            }
        } else {
            a7r3_input_set_key_watch(0);
        }

        if ((unsigned)(now - last_ckey_ms) >= 150u) {
            last_ckey_ms = now;
            if ((a7r3_file_exists("/tmp_bt/dbg") && a7r3_file_exists("/tmp_bt/sendkey"))) {
                int fd = a7r3_open("/tmp_bt/sendkey", 0, 0);
                if (fd >= 0) {
                    char kb[16];
                    int kn = a7r3_read(fd, kb, sizeof(kb) - 1);
                    unsigned code = 0u;
                    int kd = 0;
                    a7r3_close(fd);
                    if (kn > 0) {
                        int i;
                        for (i = 0; i < kn && kd < 8; i++) {
                            char ch = kb[i];
                            if (ch >= '0' && ch <= '9')
                                code = (code << 4) | (unsigned)(ch - '0');
                            else if (ch >= 'a' && ch <= 'f')
                                code = (code << 4) | (unsigned)(ch - 'a' + 10);
                            else if (ch >= 'A' && ch <= 'F')
                                code = (code << 4) | (unsigned)(ch - 'A' + 10);
                            else
                                break;
                            kd++;
                        }
                    }
                    a7r3_unlink("/tmp_bt/sendkey");
                    if (kd > 0) {
                        a7r3_log_hex("SDK_SENDKEY=", (unsigned long)code);
                        a7r3_input_send_key_click(code, 40u);
                    }
                }
            }
            /* Raw four-word injection, used to replay a physical wheel/key
             * message exactly as captured by the key spy. File format:
             * "w0 w1 w2 w3" in hex, posted on the main input queue. */
            if (a7r3_file_exists("/tmp_bt/dbg") && a7r3_file_exists("/tmp_bt/rawkey")) {
                int fd = a7r3_open("/tmp_bt/rawkey", 0, 0);
                if (fd >= 0) {
                    char rb[64];
                    int rn = a7r3_read(fd, rb, sizeof(rb) - 1);
                    unsigned wv[4] = { 0u, 0u, 0u, 0u };
                    int wi = 0, ri = 0;
                    a7r3_close(fd);
                    while (ri < rn && wi < 4) {
                        unsigned acc = 0u;
                        int got = 0;
                        while (ri < rn && rb[ri] != ' ') {
                            char ch = rb[ri++];
                            if (ch >= '0' && ch <= '9')
                                acc = (acc << 4) | (unsigned)(ch - '0');
                            else if (ch >= 'a' && ch <= 'f')
                                acc = (acc << 4) | (unsigned)(ch - 'a' + 10);
                            else if (ch >= 'A' && ch <= 'F')
                                acc = (acc << 4) | (unsigned)(ch - 'A' + 10);
                            else if (ch == 'x' || ch == 'X')
                                acc = 0u;
                            else
                                break;
                            got = 1;
                        }
                        if (got)
                            wv[wi++] = acc;
                        ri++;
                    }
                    a7r3_unlink("/tmp_bt/rawkey");
                    if (wi == 4) {
                        a7r3_log_hex("SDK_RAWKEY=", (unsigned long)wv[0]);
                        a7r3_input_send_raw4(wv[0], wv[1], wv[2], wv[3]);
                    }
                }
            }
        }

        /* Stats are a debugging aid, not a heartbeat: logging them on every
         * tick filled the tmpfs log during long sessions. Report once a
         * minute (and only when something changed). */
        {
            static unsigned long stat_ms;
            unsigned long now_ms = a7r3_now_ms();
            if (stat_ms == 0ul || now_ms - stat_ms >= 60000ul)
                stat_ms = now_ms;
            else
                goto skip_stats;
        }
        if (a7r3_pb_pinch_take_stats(&pn_samples, &pn_steps, &pn_rejects, &pn_drops)) {
            a7r3_log_hex("SDK_PINCH_SAMPLES=", (unsigned long)pn_samples);
            a7r3_log_hex("SDK_PINCH_STEPS=", (unsigned long)pn_steps);
            a7r3_log_hex("SDK_PINCH_REJECTS=", (unsigned long)pn_rejects);
            a7r3_log_hex("SDK_PINCH_DROPS=", (unsigned long)pn_drops);
        }

        if (a7r3_menu_touch_take_stats(&mt_taps, &mt_acts)) {
            a7r3_log_hex("SDK_MTOUCH_TAPS=", (unsigned long)mt_taps);
            a7r3_log_hex("SDK_MTOUCH_ACTS=", (unsigned long)mt_acts);
        }

        if (a7r3_native_tab7_take_stats(&mh, &gh, &th)) {
            a7r3_log_hex("SDK_TAB7_MLT_HITS=", (unsigned long)mh);
            a7r3_log_hex("SDK_TAB7_MGR_HITS=", (unsigned long)gh);
            a7r3_log_hex("SDK_TAB7_TXT_HITS=", (unsigned long)th);
        }
        if (a7r3_dual_hud_take_stats(&dp, &dg, &dr)) {
            a7r3_log_hex("SDK_DUAL_PARSE=", (unsigned long)dp);
            a7r3_log_hex("SDK_DUAL_GATE1=", (unsigned long)dg);
            a7r3_log_hex("SDK_DUAL_ROUTE=", (unsigned long)dr);
        }
    skip_stats:
        (void)0;
    }
}

__attribute__((constructor)) static void demo_tab7_ctor(void)
{
    unsigned long tid = 0;
    int (*volatile pcreate)(unsigned long *, const void *,
                            void *(*)(void *), void *) = pthread_create;
    if (!a7r3_comm_is_im())
        return;
    if (!a7r3_file_exists(GATE_ARM) || a7r3_file_exists(GATE_OFF))
        return;
    if (pcreate)
        pcreate(&tid, NULL, native_tab7_worker, NULL);
}
