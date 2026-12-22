#ifndef A7R3_LONG_EXP_H
#define A7R3_LONG_EXP_H

typedef enum {
    A7R3_LEXP_OFF       = 0,
    A7R3_LEXP_PRACTICAL = 1, /* 45, 60, 90, 120, 180, 240, 300 */
    A7R3_LEXP_THIRD_EV  = 2, /* 40, 50, 60, 80, 100, 120 */
    A7R3_LEXP_FULL_EV   = 3, /* 60, 120, 240, 480 */
    A7R3_LEXP_PRESET_COUNT = 4
} a7r3_long_exp_preset_t;

int  a7r3_long_exp_install(void);
void a7r3_long_exp_remove(void);
void a7r3_long_exp_tick(void);

int  a7r3_long_exp_is_ready(void);
int  a7r3_long_exp_get_preset(void);
void a7r3_long_exp_set_preset(int preset);
void a7r3_long_exp_reset(void);

/* Returns target seconds if currently parked on a virtual >30s stop, else 0. */
int  a7r3_long_exp_get_active_sec(void);
int  a7r3_long_exp_is_exposing(void);

/* Focus-bracket helper: while non-zero, patch RTOS S2_ON (full-press handler)
 * so a physical shutter press cannot start a capture; the input hook still
 * sees the key event and focus bracket uses it as a start trigger. */
void a7r3_long_exp_set_s2_on_block(int on);

#endif /* A7R3_LONG_EXP_H */
