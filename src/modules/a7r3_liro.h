#ifndef A7R3_LIRO_H
#define A7R3_LIRO_H

/* Liro command-frame probe / filter.
 *
 * libObj turns every ObjCamera message into a small byte frame for "Liro"
 * (the camera core behind the UIPC link) through a table of converters in
 * libObj's .got.  This module wraps those table words: it calls the real
 * converter, records the call, and - only when a gate file asks for it -
 * rewrites one payload byte or makes the frame fail.
 *
 * No gate file: mode 8 (menu-driven) is enabled by default, so ordinary users
 * only need the page-4 toggle; gate files select debug modes 0..8.
 *
 * Gate (first digit 0..8 in the file wins):
 *   /tmp_bt/liro_on   or   A7R3EXT\LIRO_ON.TXT
 *     0  record only
 *     1  SetEMntExtStrobeForLiro   (Liro 0x4089)  frame[8] = 0
 *     2  SetLiveViewDisplayForLiro (Liro 0x4098)  frame[8] = 1
 *     3  both of the above
 *     4  0x4089 frame dropped (the dispatcher is told "not supported")
 *     5  0x4089 dropped, 0x4098 frame[8] = 1
 *     6  time-gated: idle live view gets an injected 0x4089 "no strobe" frame
 *        (exposure simulation back); the real state is injected again as soon
 *        as the shutter is half / full pressed, a capture or the self-timer
 *        is running, or a shot event arrives.  Nothing is sent when no flash
 *        is mounted.
 *     7  like 6, and additionally every real 0x4089 "mounted" frame is
 *        rewritten to "no strobe" while the camera is idle, and every injected
 *        frame is announced with the status-pin notice the real sender issues
 *        (libObj 0x00a4e828).  This is the mode that has to restore the
 *        exposure simulation without breaking TTL / AF assist / HSS.
 *     8  like 6, but instead of injecting a frame the camera's own command
 *        is issued again (ObjMsg(0x3100, 0x75ee), param 0x972a = 0x229 / 0x22a
 *        through ObjIf(8)), so ObjCamera runs its normal sequence and Liro
 *        gets a frame that is indistinguishable from a hot-shoe change.
 *        Real frames are never rewritten; nothing is commanded while no
 *        flash is mounted.
 *
 * Report: A7R3EXT\LIRO.TXT - every converter that was called (count, return
 * address, last frame bytes) plus the last 16 calls of 0x4089 / 0x4098, plus
 * a "gate ..." line with the mode 6 state (real / told value, sender object,
 * injection counters, capture / self-timer status).
 *
 * All 62 rows are generated from the v3.10 firmware by
 * build/ss_probe/gen_liro_table.py into a7r3_liro_table.h. */

int  a7r3_liro_install(void);
void a7r3_liro_tick(void);
void a7r3_liro_remove(void);
int  a7r3_liro_mode(void);      /* current gate mode, 0 when nothing is hooked */
int  a7r3_liro_menu_enabled(void);
void a7r3_liro_menu_set_enabled(int on);
void a7r3_liro_menu_clear_phys_latch(void);
int  a7r3_liro_menu_ready(void);

#endif /* A7R3_LIRO_H */
