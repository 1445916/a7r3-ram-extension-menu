#include "a7r3_sys.h"
#include "a7r3_fb.h"
#include "a7r3_input.h"
#include "a7r3_dual_hud.h"
#include "a7r3_pb_focus.h"
#include "a7r3_pb_wave.h"
#include "a7r3_lv_wave.h"
#include "a7r3_audio_pos.h"
#include "a7r3_disp_state.h"
#include "a7r3_ai_bridge.h"
#include "a7r3_shutter_sfx.h"
#include "a7r3_menu_touch.h"
#include "a7r3_gesture.h"
#include "a7r3_frame_mask.h"
#include "a7r3_lut.h"
#include "a7r3_lut_view.h"
#include "a7r3_kmod.h"
#include "a7r3_bulb14.h"
#include "a7r3_aspect43.h"
#include "a7r3_staple_track.h"
#include "a7r3_liro.h"
#include "a7r3_wifi5g.h"
#include "a7r3_focus_bracket.h"
#include "a7r3_focus_bracket_view.h"
#include "a7r3_radial_menu.h"
#include "a7r3_video_mod.h"
#include "a7r3_display_cal.h"
#include "a7r3_long_exp.h"
#include "a7r3_perf_fix.h"
#include "a7r3_rear_lcd60.h"
#include "a7r3_ev_dial.h"
#include "a7r3_double_exp.h"
#include "a7r3_config.h"
#include "a7r3_native_tab7.h"

#define GATE_ARM  "/tmp_bt/addon_arm"
#define GATE_OFF  "/tmp_bt/addon_off"
#define GATE_QUIT "/tmp_bt/addon_quit"

extern int pthread_create(unsigned long *tid, const void *attr,
                          void *(*fn)(void *), void *arg)
    __attribute__((weak));

static void *native_tab7_worker(void *arg)
{
    unsigned last_gate_ms = 0u;
    unsigned last_sfx_ms = 0u;
    unsigned last_dcal_ms = 0u;
    unsigned last_wave_ms = 0u;

    (void)arg;

    a7r3_log_init("/tmp_bt/addon.log");
    a7r3_log_str("SDK_TAB7_ALIVE\n");
    a7r3_maps_reload();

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

    a7r3_pb_focus_install();
    a7r3_pb_wave_install();         /* 需要 fb ioctl 钩子与 pb_focus 回放状态；默认关闭，由菜单开启 */
    a7r3_lv_wave_install();
    a7r3_audio_pos_install();
    a7r3_disp_state_install();
    a7r3_ai_bridge_install();
    /* SFX first: it resolves the fsys/SD read symbols the histogram payload falls back to. */
    a7r3_shutter_sfx_install();
    a7r3_dual_hud_install();
    a7r3_shutter_sfx_refresh_state();
    a7r3_menu_touch_install();
    a7r3_gesture_install();
    a7r3_frame_mask_install();
    /* Card-side a7r3_fl4.ko must be loaded before the LUT module checks its device. */
    a7r3_kmod_ensure_fl4();
    a7r3_lut_install();
    a7r3_bulb14_install();
    a7r3_aspect43_install();
    a7r3_staple_track_install();
    a7r3_liro_install();             /* Liro frame probe / filter, no-op without a gate */
    a7r3_wifi5g_install();
    a7r3_focus_bracket_install();
    a7r3_video_mod_install();
    a7r3_display_cal_install();
    a7r3_perf_fix_install();
    a7r3_rear_lcd60_install();
    a7r3_lut_view_install();
    a7r3_focus_bracket_view_install();
    a7r3_long_exp_install();
    a7r3_ev_dial_install();
    a7r3_dexp_install();
    a7r3_radial_menu_install();

    if (a7r3_native_tab7_install() != 0) {
        a7r3_log_str("SDK_TAB7_INSTALL_ERR\n");
    } else {
        (void)a7r3_config_load_and_apply();
        /* Success feedback for EXEC / RAM load: the add-on is installed and menu hooks are live. */
        a7r3_fb_toast_show("EXT LOADED", 2500u);
        a7r3_log_str("SDK_TOAST_SHOWN\n");
    }

    for (;;) {
        unsigned now;
        unsigned mh = 0, gh = 0, th = 0;
        unsigned dp = 0, dg = 0, dr = 0;
        unsigned mt_taps = 0, mt_acts = 0;

        a7r3_nanosleep_ms(a7r3_menu_touch_get_enabled() ? 15u : 25u);
        now = a7r3_now_ms();

        if ((unsigned)(now - last_gate_ms) >= 200u) {
            last_gate_ms = now;
            if (a7r3_file_exists(GATE_QUIT)) {
                a7r3_config_shutdown();
                a7r3_input_set_ev_dial_shield(0);
                a7r3_dual_hud_set_enabled(0);
                a7r3_pb_focus_set_enabled(0);
                a7r3_pb_wave_set_mode(0);
                a7r3_lv_wave_set_mode(0);
                a7r3_shutter_sfx_set_enabled(0);
                a7r3_menu_touch_set_enabled(0);
                a7r3_gesture_set_enabled(0);
                a7r3_frame_mask_set_ratio(0);
                a7r3_frame_mask_set_rec_frame(0);
                a7r3_lut_select(0);

                a7r3_native_tab7_remove();
                a7r3_radial_menu_remove();
                a7r3_dexp_remove();
                a7r3_ev_dial_remove();
                a7r3_long_exp_remove();
                a7r3_lut_view_remove();
                a7r3_focus_bracket_view_remove();
                a7r3_rear_lcd60_set_enabled(0, 0);
                a7r3_rear_lcd60_remove();
                a7r3_perf_fix_set_enabled(0);
                a7r3_perf_fix_remove();
                a7r3_display_cal_set_preset(0);
                a7r3_display_cal_remove();
                a7r3_video_mod_set_enabled(0);
                a7r3_video_mod_remove();
                a7r3_focus_bracket_remove();
                a7r3_wifi5g_set_enabled(0);
                a7r3_wifi5g_remove();
                a7r3_aspect43_set_enabled(0);
                a7r3_aspect43_remove();
                a7r3_staple_track_remove();
                a7r3_liro_remove();
                a7r3_bulb14_remove();
                a7r3_lut_remove();
                a7r3_frame_mask_remove();
                a7r3_gesture_remove();
                a7r3_menu_touch_remove();
                a7r3_shutter_sfx_uninstall();
                a7r3_ai_bridge_remove();
                a7r3_disp_state_remove();
                a7r3_audio_pos_set_moved(0);
                a7r3_audio_pos_remove();
                a7r3_lv_wave_remove();
                a7r3_pb_wave_remove();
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

        if ((unsigned)(now - last_dcal_ms) >= 150u) {
            last_dcal_ms = now;
            a7r3_display_cal_tick();
            a7r3_config_tick();
        }

        a7r3_gesture_tick();
        a7r3_menu_touch_tick();
        a7r3_pb_focus_tick(0);
        if ((unsigned)(now - last_wave_ms) >= 100u) {
            last_wave_ms = now;
            a7r3_pb_wave_tick();
        }
        a7r3_lv_wave_tick();
        a7r3_disp_state_tick();
        a7r3_audio_pos_set_moved(a7r3_lv_wave_get_mode() != A7R3_LV_WAVE_OFF);
        a7r3_radial_menu_tick();
        a7r3_frame_mask_tick();
        a7r3_lut_view_tick();
        a7r3_display_cal_view_tick();
        a7r3_focus_bracket_view_tick();
        a7r3_long_exp_tick();
        a7r3_liro_tick();
        a7r3_ev_dial_tick();
        a7r3_dexp_tick();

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
