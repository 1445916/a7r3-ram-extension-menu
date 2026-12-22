#ifndef A7R3_TOUCH_TRACK_H
#define A7R3_TOUCH_TRACK_H

int  a7r3_touch_track_install(void);
void a7r3_touch_track_remove(void);
void a7r3_touch_track_reset(void);
void a7r3_touch_track_tick(void);

int  a7r3_touch_track_is_ready(void);
int  a7r3_touch_track_get_enabled(void);
void a7r3_touch_track_set_enabled(int on);
unsigned long a7r3_touch_track_get_hits(void);

#endif /* A7R3_TOUCH_TRACK_H */
