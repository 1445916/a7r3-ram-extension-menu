#ifndef A7R3_DISP_STATE_H
#define A7R3_DISP_STATE_H

/* Tracks the active Photo/Video DISP layout (fed from a7r3_dual_hud's single
 * libObj.so getResID GOT hook so both modules never collide on 0x0121a5c0) so
 * overlays such as a7r3_lv_wave automatically dodge the left vertical icon
 * column (x=0..61), and shifts the native Photo LCD histogram (ACT_Histogram
 * in master_camera.uxc) left from x=500 to x=430 so it stays clear of the
 * right icon column.
 *
 * Restores master_camera.uxc COW page cleanly on remove.
 */

int  a7r3_disp_state_install(void);
void a7r3_disp_state_remove(void);
void a7r3_disp_state_tick(void);
void a7r3_disp_state_on_res(unsigned res);

int  a7r3_disp_has_left_bar(void);
unsigned long a7r3_disp_last_res(void);

#endif /* A7R3_DISP_STATE_H */
