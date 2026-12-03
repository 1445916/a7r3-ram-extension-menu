#ifndef A7R3_WIFI_BAND_H
#define A7R3_WIFI_BAND_H

/*
 * RAM-only 5 GHz enablement for ILCE-7RM3 (fw 3.10).
 *
 * Patches three one-byte Thumb immediates inside libNetService.so's
 * NsP2PStartGroupOwner() so the P2P group owner is created with band 2
 * (5 GHz) instead of band 1 (2.4 GHz).  Nothing is written to flash:
 * the patch lives in the running im.elf image and disappears on restart.
 *
 * Activation is gated by /tmp_bt/wifi5g so a normal user never gets the
 * experimental path by accident; a7r3_wifi_band_tick() applies/undoes the
 * patch as that file appears/disappears, so the band can be toggled
 * without redeploying this module.
 */

int  a7r3_wifi_band_install(void);
void a7r3_wifi_band_remove(void);
void a7r3_wifi_band_tick(void);
int  a7r3_wifi_band_active(void);

#endif
