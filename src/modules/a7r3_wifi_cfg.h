#ifndef A7R3_WIFI_CFG_H
#define A7R3_WIFI_CFG_H

/* Persisted 5 GHz Wi-Fi configuration switch (writes Backup entries through
 * the camera's own /usr/bin/bk.elf).  See docs/WIFI_5GHZ.md. */

int  a7r3_wifi_cfg_install(void);
void a7r3_wifi_cfg_remove(void);
void a7r3_wifi_cfg_tick(void);

/* 1 = Backup currently holds the 5 GHz NVRAM index (02). */
int  a7r3_wifi_cfg_active(void);

/* which: 1 = apply, 2 = restore.  First call arms, a second call within 15 s
 * performs the write.  Returns 0 when executed, 1 when armed, -1 on busy. */
int  a7r3_wifi_cfg_press(unsigned which);

/* Menu toggle: 1 = enable 5 GHz (writes Backup entries), 0 = restore. */
int  a7r3_wifi_cfg_set(unsigned enable);

int  a7r3_wifi_cfg_apply(void);
int  a7r3_wifi_cfg_restore(void);
int  a7r3_wifi_cfg_detect(void);

#endif
