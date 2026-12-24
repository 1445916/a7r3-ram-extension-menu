#include "a7r3_features.h"

/*
 * Zero-cost no-op stubs compiled ONLY for features disabled via
 * -DA7R3_FEAT_<NAME>=0 (managed by tools/build_addon.py --features/--profile).
 * Keeps core entry, Tab 7 UI, config persistence, and inter-module references
 * cleanly linkable without scattering #ifdef guards across every .c file.
 */

#if !A7R3_FEAT_PB_FOCUS
#include "a7r3_pb_focus.h"
int  a7r3_pb_focus_install(void) { return 0; }
void a7r3_pb_focus_remove(void) {}
void a7r3_pb_focus_set_mode(int mode) { (void)mode; }
int  a7r3_pb_focus_get_mode(void) { return 0; }
void a7r3_pb_focus_set_enabled(int enable) { (void)enable; }
int  a7r3_pb_focus_get_enabled(void) { return 0; }
void a7r3_pb_focus_tick(int md3_open) { (void)md3_open; }
void a7r3_pb_focus_on_disp_mode(int mode) { (void)mode; }
int  a7r3_pb_focus_allow_stamp(void) { return 0; }
int  a7r3_pb_focus_in_playback(void) { return 0; }
int  a7r3_pb_focus_in_enlarge(void) { return 0; }
int  a7r3_pb_focus_in_group_cover(void) { return 0; }
int  a7r3_pb_focus_in_group_inside(void) { return 0; }
int  a7r3_pb_focus_is_movie(void) { return 0; }
int  a7r3_pb_focus_is_liveview(void) { return 1; }
unsigned a7r3_pb_focus_main_info(unsigned *w, unsigned *h, unsigned *rot, unsigned *orient) {
    (void)w; (void)h; (void)rot; (void)orient; return 0u;
}
int  a7r3_pb_focus_get_point(int *cx, int *cy) { (void)cx; (void)cy; return 0; }
#endif

#if !A7R3_FEAT_MENU_TOUCH
#include "a7r3_menu_touch.h"
int  a7r3_menu_touch_install(void) { return 0; }
void a7r3_menu_touch_remove(void) {}
void a7r3_menu_touch_set_enabled(int enable) { (void)enable; }
int  a7r3_menu_touch_get_enabled(void) { return 0; }
void a7r3_menu_touch_notify_mlt(void *mlt, int cur_cat, int cur_page, int cur_row_cnt) {
    (void)mlt; (void)cur_cat; (void)cur_page; (void)cur_row_cnt;
}
void a7r3_menu_touch_tick(void) {}
int  a7r3_menu_touch_take_stats(unsigned *out_taps, unsigned *out_actions) {
    (void)out_taps; (void)out_actions; return 0;
}
int  a7r3_menu_touch_menu_open(void) { return 0; }
int  a7r3_menu_touch_fn_open(void) { return 0; }
int  a7r3_menu_touch_wb_open(void) { return 0; }
int  a7r3_menu_touch_fn_belt_open(void) { return 0; }
int  a7r3_menu_touch_fn_dial_step(int dir) { (void)dir; return 0; }
void a7r3_menu_exit_begin(struct a7r3_menu_exit_sm *sm) { if (sm) sm->state = 0; }
void a7r3_menu_exit_cancel(struct a7r3_menu_exit_sm *sm) { if (sm) sm->state = 0; }
int  a7r3_menu_exit_step(struct a7r3_menu_exit_sm *sm, unsigned now_ms) {
    (void)sm; (void)now_ms; return 0;
}
#endif

#if !A7R3_FEAT_DISP_STATE
#include "a7r3_disp_state.h"
int  a7r3_disp_state_install(void) { return 0; }
void a7r3_disp_state_remove(void) {}
void a7r3_disp_state_tick(void) {}
void a7r3_disp_state_on_res(unsigned res) { (void)res; }
int  a7r3_disp_has_left_bar(void) { return 0; }
#endif

#if !A7R3_FEAT_DUAL_HUD
#include "a7r3_dual_hud.h"
int  a7r3_dual_hud_install(void) { return 0; }
void a7r3_dual_hud_remove(void) {}
int  a7r3_dual_hud_has_payload(void) { return 0; }
int  a7r3_dual_hud_has_v2(void) { return 0; }
int  a7r3_dual_hud_get_lcd_mode(void) { return -1; }
void a7r3_dual_hud_set_enabled(int enable) { (void)enable; }
int  a7r3_dual_hud_get_enabled(void) { return 0; }
int  a7r3_dual_hud_take_stats(unsigned *out_parse, unsigned *out_gate1, unsigned *out_route) {
    (void)out_parse; (void)out_gate1; (void)out_route; return 0;
}
#endif

#if !A7R3_FEAT_PB_WAVE
#include "a7r3_pb_wave.h"
int  a7r3_pb_wave_install(void) { return 0; }
void a7r3_pb_wave_remove(void) {}
void a7r3_pb_wave_tick(void) {}
void a7r3_pb_wave_set_mode(int mode) { (void)mode; }
int  a7r3_pb_wave_get_mode(void) { return 0; }
int  a7r3_pb_wave_is_enlarged(void) { return 0; }
void a7r3_pb_wave_note_layout(void *self, int dev, int mode) {
    (void)self; (void)dev; (void)mode;
}
void a7r3_pb_wave_note_group_type(int t) { (void)t; }
#endif

#if !A7R3_FEAT_LV_WAVE
#include "a7r3_lv_wave.h"
int  a7r3_lv_wave_install(void) { return 0; }
void a7r3_lv_wave_remove(void) {}
void a7r3_lv_wave_set_mode(int mode) { (void)mode; }
int  a7r3_lv_wave_get_mode(void) { return 0; }
void a7r3_lv_wave_tick(void) {}
int  a7r3_lv_wave_handle_touch(unsigned phase, int x, int y, unsigned ms) {
    (void)phase; (void)x; (void)y; (void)ms; return 0;
}
void a7r3_lv_wave_clear_grab(void) {}
#endif

#if !A7R3_FEAT_AUDIO_POS
#include "a7r3_audio_pos.h"
int  a7r3_audio_pos_install(void) { return 0; }
void a7r3_audio_pos_remove(void) {}
void a7r3_audio_pos_set_moved(int moved) { (void)moved; }
int  a7r3_audio_pos_is_moved(void) { return 0; }
#endif

#if !A7R3_FEAT_FRAME_MASK
#include "a7r3_frame_mask.h"
int  a7r3_frame_mask_install(void) { return 0; }
void a7r3_frame_mask_remove(void) {}
void a7r3_frame_mask_set_ratio(int ratio) { (void)ratio; }
int  a7r3_frame_mask_get_ratio(void) { return 0; }
void a7r3_frame_mask_set_style(int style) { (void)style; }
int  a7r3_frame_mask_get_style(void) { return 0; }
int  a7r3_frame_mask_rec_frame_is_ready(void) { return 0; }
void a7r3_frame_mask_set_rec_frame(int enable) { (void)enable; }
int  a7r3_frame_mask_get_rec_frame(void) { return 0; }
void a7r3_frame_mask_tick(void) {}
#endif

#if !A7R3_FEAT_GESTURE
#include "a7r3_gesture.h"
void a7r3_gesture_install(void) {}
void a7r3_gesture_remove(void) {}
void a7r3_gesture_set_enabled(int enable) { (void)enable; }
int  a7r3_gesture_get_enabled(void) { return 0; }
void a7r3_gesture_tick(void) {}
#endif

#if !A7R3_FEAT_RADIAL_MENU
#include "a7r3_radial_menu.h"
int  a7r3_radial_menu_install(void) { return 0; }
void a7r3_radial_menu_remove(void) {}
int  a7r3_radial_menu_is_ready(void) { return 0; }
int  a7r3_radial_menu_is_open(void) { return 0; }
int  a7r3_radial_menu_get_shortcut(void) { return 0; }
void a7r3_radial_menu_set_shortcut(int mode) { (void)mode; }
void a7r3_radial_menu_reset(void) {}
void a7r3_radial_menu_tick(void) {}
#endif

#if !A7R3_FEAT_DOUBLE_EXP
#include "a7r3_double_exp.h"
int  a7r3_dexp_install(void) { return 0; }
void a7r3_dexp_remove(void) {}
int  a7r3_dexp_can_enable(int *out_reason) { if (out_reason) *out_reason = A7R3_DEXP_GATE_NOT_READY; return 0; }
int  a7r3_dexp_get_enabled(void) { return 0; }
void a7r3_dexp_set_enabled(int on) { (void)on; }
int  a7r3_dexp_get_state(void) { return A7R3_DEXP_ST_OFF; }
void a7r3_dexp_cancel_shot1(void) {}
int  a7r3_dexp_get_blend_mode(void) { return 0; }
void a7r3_dexp_set_blend_mode(int mode) { (void)mode; }
int  a7r3_dexp_get_quality_idx(void) { return 1; }
void a7r3_dexp_set_quality_idx(int idx) { (void)idx; }
int  a7r3_dexp_get_ghost_idx(void) { return 0; }
void a7r3_dexp_set_ghost_idx(int idx) { (void)idx; }
int  a7r3_dexp_get_hide_key(void) { return 0; }
void a7r3_dexp_set_hide_key(int mode) { (void)mode; }
void a7r3_dexp_request_open_browser(void) {}
int  a7r3_dexp_browser_is_open(void) { return 0; }
int  a7r3_dexp_ghost_active(void) { return 0; }
void a7r3_dexp_on_write_still(void *mpr_if) { (void)mpr_if; }
void a7r3_dexp_note_mpr(void *mpr_if, unsigned long media_id) { (void)mpr_if; (void)media_id; }
void a7r3_dexp_note_prereg(void *mpr_if, unsigned long media_id,
                           uint32_t ltm_w0, uint32_t ltm_w1, uint32_t ltm_w2,
                           uint32_t dcf_obj_info, uint32_t dir_no, uint32_t file_no) {
    (void)mpr_if; (void)media_id; (void)ltm_w0; (void)ltm_w1; (void)ltm_w2;
    (void)dcf_obj_info; (void)dir_no; (void)file_no;
}
void a7r3_dexp_tick(void) {}
void a7r3_dexp_get_diag(int *out_drv_mode, int *out_img_qual) {
    if (out_drv_mode) *out_drv_mode = -1;
    if (out_img_qual) *out_img_qual = -1;
}
#endif

#if !A7R3_FEAT_FOCUS_BRACKET
#include "a7r3_focus_bracket.h"
#include "a7r3_focus_bracket_view.h"
int  a7r3_focus_bracket_install(void) { return 0; }
void a7r3_focus_bracket_remove(void) {}
void a7r3_focus_bracket_reset(void) {}
int  a7r3_focus_bracket_is_ready(void) { return 0; }
int  a7r3_focus_bracket_is_running(void) { return 0; }
void a7r3_focus_bracket_start_or_stop(void) {}
int  a7r3_focus_bracket_get_shots_idx(void) { return 0; }
void a7r3_focus_bracket_set_shots_idx(int idx) { (void)idx; }
int  a7r3_focus_bracket_get_step_idx(void) { return 0; }
void a7r3_focus_bracket_set_step_idx(int idx) { (void)idx; }
int  a7r3_focus_bracket_get_dir(void) { return 0; }
void a7r3_focus_bracket_set_dir(int dir) { (void)dir; }
int  a7r3_focus_bracket_get_auto_return(void) { return 0; }
void a7r3_focus_bracket_set_auto_return(int on) { (void)on; }
int  a7r3_focus_bracket_get_group_photos(void) { return 0; }
void a7r3_focus_bracket_set_group_photos(int on) { (void)on; }
int  a7r3_focus_bracket_get_shots_count(void) { return 0; }
int  a7r3_focus_bracket_get_shots_count_at(int idx) { (void)idx; return 0; }
int  a7r3_focus_bracket_get_hud_sticky(void) { return 0; }
void a7r3_focus_bracket_set_hud_sticky(int on) { (void)on; }
int  a7r3_focus_bracket_get_done_count(void) { return 0; }
int  a7r3_focus_bracket_get_total_count(void) { return 0; }
int  a7r3_focus_bracket_view_install(void) { return 0; }
void a7r3_focus_bracket_view_remove(void) {}
int  a7r3_focus_bracket_view_is_ready(void) { return 0; }
int  a7r3_focus_bracket_view_is_open(void) { return 0; }
void a7r3_focus_bracket_view_request_open_from_menu(void) {}
void a7r3_focus_bracket_view_force_close(int save_cfg) { (void)save_cfg; }
int  a7r3_focus_bracket_view_get_shortcut(void) { return 0; }
void a7r3_focus_bracket_view_set_shortcut(int mode) { (void)mode; }
void a7r3_focus_bracket_view_reset(void) {}
void a7r3_focus_bracket_view_tick(void) {}
#endif

#if !A7R3_FEAT_BULB14
#include "a7r3_bulb14.h"
int  a7r3_bulb14_install(void) { return 0; }
void a7r3_bulb14_remove(void) {}
void a7r3_bulb14_reset(void) {}
int  a7r3_bulb14_is_ready(void) { return 0; }
int  a7r3_bulb14_get_enabled(void) { return 0; }
void a7r3_bulb14_set_enabled(int on) { (void)on; }
#endif

#if !A7R3_FEAT_ASPECT43
#include "a7r3_aspect43.h"
int  a7r3_aspect43_install(void) { return 0; }
void a7r3_aspect43_remove(void) {}
int  a7r3_aspect43_is_ready(void) { return 0; }
int  a7r3_aspect43_get_enabled(void) { return 0; }
void a7r3_aspect43_set_enabled(int on) { (void)on; }
void a7r3_aspect43_reset(void) {}
void a7r3_aspect43_on_menu_root(void *menu_root) { (void)menu_root; }
void a7r3_aspect43_on_popup_open(void *node) { (void)node; }
#endif

#if !A7R3_FEAT_LONG_EXP
#include "a7r3_long_exp.h"
int  a7r3_long_exp_install(void) { return 0; }
void a7r3_long_exp_remove(void) {}
void a7r3_long_exp_tick(void) {}
int  a7r3_long_exp_is_ready(void) { return 0; }
int  a7r3_long_exp_get_preset(void) { return 0; }
void a7r3_long_exp_set_preset(int preset) { (void)preset; }
void a7r3_long_exp_reset(void) {}
int  a7r3_long_exp_get_active_sec(void) { return 0; }
int  a7r3_long_exp_is_exposing(void) { return 0; }
void a7r3_long_exp_set_s2_on_block(int on) { (void)on; }
#endif

#if !A7R3_FEAT_EV_DIAL
#include "a7r3_ev_dial.h"
int  a7r3_ev_dial_install(void) { return 0; }
void a7r3_ev_dial_remove(void) {}
int  a7r3_ev_dial_is_ready(void) { return 0; }
int  a7r3_ev_dial_get_hold_key(void) { return 0; }
void a7r3_ev_dial_set_hold_key(int mode) { (void)mode; }
void a7r3_ev_dial_reset(void) {}
void a7r3_ev_dial_tick(void) {}
#endif

#if !A7R3_FEAT_STAPLE_TRACK
#include "a7r3_staple_track.h"
int  a7r3_staple_track_install(void) { return 0; }
void a7r3_staple_track_remove(void) {}
void a7r3_staple_track_reset(void) {}
int  a7r3_staple_track_is_ready(void) { return 0; }
int  a7r3_staple_track_get_enabled(void) { return 0; }
void a7r3_staple_track_set_enabled(int on) { (void)on; }
#endif

#if !A7R3_FEAT_REAR_LCD60
#include "a7r3_rear_lcd60.h"
int  a7r3_rear_lcd60_install(void) { return 0; }
void a7r3_rear_lcd60_remove(void) {}
int  a7r3_rear_lcd60_is_ready(void) { return 0; }
int  a7r3_rear_lcd60_get_enabled(void) { return 0; }
void a7r3_rear_lcd60_set_enabled(int on, int apply_live) { (void)on; (void)apply_live; }
void a7r3_rear_lcd60_reset(void) {}
#endif

#if !A7R3_FEAT_LUT
#include "a7r3_lut.h"
#include "a7r3_lut_view.h"
int  a7r3_lut_install(void) { return 0; }
void a7r3_lut_remove(void) {}
void a7r3_lut_reset(void) {}
int  a7r3_lut_is_ready(void) { return 0; }
int  a7r3_lut_get_abi(void) { return 0; }
int  a7r3_lut_get_caps(void) { return 0; }
int  a7r3_lut_get_mode(void) { return 0; }
void a7r3_lut_set_mode(int mode) { (void)mode; }
int  a7r3_lut_get_pp_active(void) { return 0; }
int  a7r3_lut_get_live_status(int *out_prof, int *out_active) {
    if (out_prof) *out_prof = 0;
    if (out_active) *out_active = 0;
    return 0;
}
int  a7r3_lut_get_selected_target(void) { return 0; }
int  a7r3_lut_count(void) { return 0; }
int  a7r3_lut_get_selected(void) { return 0; }
void a7r3_lut_select(int idx) { (void)idx; }
int  a7r3_lut_get_strength(void) { return 9; }
void a7r3_lut_set_strength(int idx) { (void)idx; }
int  a7r3_lut_get_contrast(void) { return 3; }
void a7r3_lut_set_contrast(int idx) { (void)idx; }
int  a7r3_lut_get_sat(void) { return 3; }
void a7r3_lut_set_sat(int idx) { (void)idx; }
int  a7r3_lut_get_fade(void) { return 0; }
void a7r3_lut_set_fade(int idx) { (void)idx; }
int  a7r3_lut_get_highlights(void) { return 3; }
void a7r3_lut_set_highlights(int idx) { (void)idx; }
int  a7r3_lut_get_shadows(void) { return 3; }
void a7r3_lut_set_shadows(int idx) { (void)idx; }
int  a7r3_lut_pack_count(void) { return 0; }
int  a7r3_lut_pack_selected(void) { return 0; }
int  a7r3_lut_pack_select(int idx) { (void)idx; return -1; }
int  a7r3_lut_rescan_sd_sync(void) { return 0; }
const char *a7r3_lut_get_name(int idx) { (void)idx; return ""; }
const char *a7r3_lut_pack_name(int idx) { (void)idx; return ""; }
int  a7r3_lut_view_install(void) { return 0; }
void a7r3_lut_view_remove(void) {}
int  a7r3_lut_view_is_ready(void) { return 0; }
int  a7r3_lut_view_is_open(void) { return 0; }
void a7r3_lut_view_request_open_from_menu(void) {}
void a7r3_lut_view_force_close(int save_cfg) { (void)save_cfg; }
int  a7r3_lut_view_get_shortcut(void) { return 0; }
void a7r3_lut_view_set_shortcut(int mode) { (void)mode; }
int  a7r3_lut_view_get_side(void) { return 0; }
void a7r3_lut_view_set_side(int side) { (void)side; }
int  a7r3_lut_view_get_s1_exit(void) { return 0; }
void a7r3_lut_view_set_s1_exit(int enable) { (void)enable; }
void a7r3_lut_view_reset(void) {}
void a7r3_lut_view_tick(void) {}
#endif

#if !A7R3_FEAT_DISPLAY_CAL
#include "a7r3_display_cal.h"
int  a7r3_display_cal_install(void) { return 0; }
void a7r3_display_cal_remove(void) {}
int  a7r3_display_cal_is_ready(void) { return 0; }
int  a7r3_display_cal_get_preset(void) { return 0; }
void a7r3_display_cal_set_preset(int preset) { (void)preset; }
int  a7r3_display_cal_get_param(int param) { (void)param; return 0; }
void a7r3_display_cal_set_param(int param, int val) { (void)param; (void)val; }
void a7r3_display_cal_set_param_noapply(int param, int val) { (void)param; (void)val; }
int  a7r3_display_cal_get_shortcut(void) { return 0; }
void a7r3_display_cal_set_shortcut(int mode) { (void)mode; }
int  a7r3_display_cal_get_side(void) { return 0; }
void a7r3_display_cal_set_side(int side) { (void)side; }
int  a7r3_display_cal_get_s1_exit(void) { return 0; }
void a7r3_display_cal_set_s1_exit(int enable) { (void)enable; }
void a7r3_display_cal_request_open_from_menu(void) {}
void a7r3_display_cal_view_force_close(int save_cfg) { (void)save_cfg; }
void a7r3_display_cal_request_save_sd(void) {}
int  a7r3_display_cal_is_view_open(void) { return 0; }
void a7r3_display_cal_reset(void) {}
void a7r3_display_cal_tick(void) {}
void a7r3_display_cal_view_tick(void) {}
#endif

#if !A7R3_FEAT_VIDEO_MOD
#include "a7r3_video_mod.h"
int  a7r3_video_mod_install(void) { return 0; }
void a7r3_video_mod_remove(void) {}
int  a7r3_video_mod_is_ready(void) { return 0; }
int  a7r3_video_mod_nr_is_ready(void) { return 0; }
int  a7r3_video_mod_dcv_is_ready(void) { return 0; }
int  a7r3_video_mod_get_enabled(void) { return 0; }
void a7r3_video_mod_set_enabled(int on) { (void)on; }
int  a7r3_video_mod_get_os_mode(void) { return 0; }
void a7r3_video_mod_set_os_mode(int mode) { (void)mode; }
int  a7r3_video_mod_get_gop_mode(void) { return 0; }
void a7r3_video_mod_set_gop_mode(int mode) { (void)mode; }
int  a7r3_video_mod_get_max_tier(void) { return 0; }
void a7r3_video_mod_set_max_tier(int tier) { (void)tier; }
int  a7r3_video_mod_get_codec(void) { return 0; }
void a7r3_video_mod_set_codec(int mode) { (void)mode; }
int  a7r3_video_mod_get_nr_mode(void) { return 0; }
void a7r3_video_mod_set_nr_mode(int mode) { (void)mode; }
int  a7r3_video_mod_get_dcv_mode(void) { return 0; }
void a7r3_video_mod_set_dcv_mode(int mode) { (void)mode; }
int  a7r3_video_mod_get_chroma(void) { return 0; }
void a7r3_video_mod_set_chroma(int mode) { (void)mode; }
void a7r3_video_mod_reset(void) {}
void a7r3_video_mod_on_menu_root(void *menu_root) { (void)menu_root; }
void a7r3_video_mod_on_popup_open(void *node) { (void)node; }
const char *a7r3_video_mod_lookup_utf8(unsigned res_id) { (void)res_id; return 0; }
int  a7r3_video_mod_mgr_get_value(void *mgr, a7r3_vid_mgr_get_fn real_get,
                                  a7r3_vid_mgr_qval_fn real_dis_val, int *out_val) {
    (void)real_dis_val;
    return real_get ? real_get(mgr, 0, out_val) : 0;
}
int  a7r3_video_mod_mgr_set_value(void *mgr, a7r3_vid_mgr_set_fn real_set, int val) {
    return real_set ? real_set(mgr, 0, val) : 0;
}
int  a7r3_video_mod_mgr_is_disable_val(void *mgr, a7r3_vid_mgr_qval_fn real_dis_val, int val) {
    return real_dis_val ? real_dis_val(mgr, 0, val) : 0;
}
int  a7r3_video_mod_mgr_is_grayout_val(void *mgr, a7r3_vid_mgr_qval_fn real_gray_val, int val) {
    return real_gray_val ? real_gray_val(mgr, 0, val) : 0;
}
#endif

#if !A7R3_FEAT_WIFI5G
#include "a7r3_wifi5g.h"
int      a7r3_wifi5g_install(void) { return 0; }
void     a7r3_wifi5g_remove(void) {}
int      a7r3_wifi5g_is_ready(void) { return 0; }
int      a7r3_wifi5g_get_mode(void) { return 0; }
void     a7r3_wifi5g_set_mode(int mode) { (void)mode; }
unsigned a7r3_wifi5g_get_channel(void) { return 0u; }
int      a7r3_wifi5g_get_enabled(void) { return 0; }
void     a7r3_wifi5g_set_enabled(int on) { (void)on; }
void     a7r3_wifi5g_reset(void) {}
#endif

#if !A7R3_FEAT_PERF_FIX
#include "a7r3_perf_fix.h"
int  a7r3_perf_fix_install(void) { return 0; }
void a7r3_perf_fix_remove(void) {}
int  a7r3_perf_fix_is_ready(void) { return 0; }
int  a7r3_perf_fix_get_enabled(void) { return 0; }
void a7r3_perf_fix_set_enabled(int on) { (void)on; }
void a7r3_perf_fix_reset(void) {}
#endif

#if !A7R3_FEAT_AI_BRIDGE
#include "a7r3_ai_bridge.h"
int  a7r3_ai_bridge_install(void) { return 0; }
void a7r3_ai_bridge_remove(void) {}
#endif

#if !A7R3_FEAT_LIRO
#include "a7r3_liro.h"
int  a7r3_liro_install(void) { return 0; }
void a7r3_liro_tick(void) {}
void a7r3_liro_remove(void) {}
int  a7r3_liro_mode(void) { return 0; }
int  a7r3_liro_menu_enabled(void) { return 0; }
void a7r3_liro_menu_set_enabled(int on) { (void)on; }
void a7r3_liro_menu_clear_phys_latch(void) {}
int  a7r3_liro_menu_ready(void) { return 0; }
#endif
