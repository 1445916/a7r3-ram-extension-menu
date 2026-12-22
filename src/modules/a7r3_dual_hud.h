#ifndef A7R3_DUAL_HUD_H
#define A7R3_DUAL_HUD_H

/* Install / remove atomic GOT and vtable hooks for simultaneous Level + Histogram HUD.
 * Also owns libObj.so's getResID GOT hook and forwards res_id updates to
 * a7r3_disp_state_on_res().
 * Must be called from im.elf process context; call a7r3_dual_hud_remove() on quit. */
int  a7r3_dual_hud_install(void);
void a7r3_dual_hud_remove(void);

/* Enable or disable simultaneous Level + Histogram.
 * When dual_hud_v2_payload.bin is loaded:
 *   - Photo LCD mode 4 (0x29 LEVEL): full WITH_INFO (incl. card + battery) + Level + Hist
 *   - Photo LCD mode 5 (0x2a HIST):  Hist + Level
 *   - Photo LCD 0x26 / 0x27 / 0x28 / mode 6: untouched.
 * Falls back cleanly to legacy dual_hud_payload.bin (0x29 Level + Hist) when v2 is absent. */
int  a7r3_dual_hud_has_payload(void);
int  a7r3_dual_hud_has_v2(void);
int  a7r3_dual_hud_get_lcd_mode(void);
void a7r3_dual_hud_set_enabled(int enable);
int  a7r3_dual_hud_get_enabled(void);

/* Poll runtime hit counters for diagnostic logging; returns 1 if any changed. */
int  a7r3_dual_hud_take_stats(unsigned *out_parse, unsigned *out_gate1, unsigned *out_route);

#endif /* A7R3_DUAL_HUD_H */
