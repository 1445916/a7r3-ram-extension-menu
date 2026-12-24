#include "a7r3_native_tab7.h"
#include "a7r3_dual_hud.h"
#include "a7r3_input.h"
#include "a7r3_ev_dial.h"
#include "a7r3_menu_touch.h"
#include "a7r3_pb_focus.h"
#include "a7r3_shutter_sfx.h"
#include "a7r3_frame_mask.h"
#include "a7r3_lut.h"
#include "a7r3_lut_view.h"
#include "a7r3_bulb14.h"
#include "a7r3_aspect43.h"
#include "a7r3_staple_track.h"
#include "a7r3_wifi5g.h"
#include "a7r3_pb_wave.h"
#include "a7r3_lv_wave.h"
#include "a7r3_focus_bracket.h"
#include "a7r3_focus_bracket_view.h"
#include "a7r3_radial_menu.h"
#include "a7r3_video_mod.h"
#include "a7r3_display_cal.h"
#include "a7r3_long_exp.h"
#include "a7r3_perf_fix.h"
#include "a7r3_rear_lcd60.h"
#include "a7r3_double_exp.h"
#include "a7r3_liro.h"
#include "a7r3_config.h"
#include "a7r3_sys.h"

/* Verified A7R3 v3.10 viewUnified2.so & libObj.so offsets */
#define VU2_MENU_ROOT_OFF         0x00a51c60UL
#define VU2_MLT_UPDATE_SLOT       0x008bcb7cUL /* PAS_MenuListTab vtable +0x1ac */
#define VU2_MLT_UPDATE_REAL       0x0056ef3dUL /* Thumb */
#define VU2_MLT_PLACE_WGT_REAL    0x0056d71bUL /* Thumb */
#define VU2_MLT_GET_ROW_CNT_REAL  0x0056d5c3UL /* Thumb: int(mlt*, int cat, int page) */
#define VU2_MLT_TAB_COUNT_OFF     0x1c8u
#define VU2_MLT_TAB_BG_OFF        0x960u
#define VU2_MLT_TAB6_ICON_OFF     0x1840u      /* 0xb80 + 6 * 0x220 */
#define VU2_MLT_TAB6_BAR_OFF      0x2720u      /* 0x1a60 + 6 * 0x220 */
#define GEN_ICON_SET_IMG_VT_IDX   (0x104u / 4u)
#define SONY_TAB_BG_6TAB          0x020cc146u

#define VU2_PROC_MGR_GUARD        0x00a48b0cUL
#define VU2_PROC_MGR_INST         0x00a48b10UL
#define VU2_PROC_MGR_VPTR         0x00867ae0UL
#define PROC_MGR_VT_COPY_WORDS    28u          /* -2 RTTI/offset words + 26 slots */
#define VU2_POPUP_OPEN_GOT        0x008cc46cUL
#define VU2_POPUP_OPEN_REAL       0x0053c8c5UL /* Thumb */
#define VU2_POPUP_OPEN_PLT0       0x00152c38UL /* viewUnified2.so .plt[0] lazy stub */
#define VU2_POPUP_OPEN_FLAG_OFF   0x15ad6u

#define LIBOBJ_TEXT_SETSTR_ID_GOT    0x0121aa9cUL
#define LIBOBJ_TEXT_SETSTR_ID_REAL   0x005dbe09UL /* Thumb */
#define LIBOBJ_TEXT_SETSTR_CSTR_REAL 0x005dbfa1UL /* Thumb */
#define LIBOBJ_ICON_SET_SCALING      0x003cfc4fUL /* Thumb: GEN_Icon::setScalingFlag(bool) */
#define LIBOBJ_ICON_SET_FILTER       0x003cfe91UL /* Thumb: GEN_Icon::setImageFilter(bool) */
#define LIBOBJ_RES_GET_IMG_SIZE      0x005c63e5UL /* Thumb: ResourceManager::getImageSize */

#define SONY_TAB7_BG_NORM            0x0205d9b5u
#define SONY_TAB7_FG_ICON            0x0205cb79u

/* Sony native string / icon IDs reused for ON/OFF option rows */
#define SONY_STR_ON               0x0204e109u
#define SONY_STR_OFF              0x0204e0d2u
#define SONY_ICON_ON              0x020ce47eu
#define SONY_ICON_OFF             0x020ce47cu
#define SONY_STAT_ON              0x020ce47du
#define SONY_STAT_OFF             0x020ce491u

/* Sony native MovieRecordingSetting proc_id (ViewSettingMenu / CautionConfig) */
#define PROC_ID_MOVIE_RECORDING_SETTING 8

/* Custom virtual proc_ids (far above Sony's 0x259 range) */
#define PROC_ID_EXT_BASE          0x7f01
#define PROC_ID_EXT_EV_SHIELD     0x7f01
#define PROC_ID_EXT_DUAL_HUD      0x7f02
#define PROC_ID_EXT_PB_FOCUS      0x7f03
#define PROC_ID_EXT_SFX_ENABLE    0x7f04
#define PROC_ID_EXT_SFX_VOL       0x7f05
#define PROC_ID_EXT_SFX_PREVIEW   0x7f06
#define PROC_ID_EXT_SFX_SELECT    0x7f07
#define PROC_ID_EXT_SFX_RESCAN    0x7f08
#define PROC_ID_EXT_RESET_ALL     0x7f09
#define PROC_ID_EXT_MENU_TOUCH    0x7f0a
#define PROC_ID_EXT_FRAME_MASK       0x7f0b
#define PROC_ID_EXT_FRAME_MASK_STYLE 0x7f0c
#define PROC_ID_EXT_LUT_SELECT       0x7f0d
#define PROC_ID_EXT_LUT_STRENGTH     0x7f0e
#define PROC_ID_EXT_LUT_CONTRAST     0x7f0f
#define PROC_ID_EXT_LUT_SAT          0x7f10
#define PROC_ID_EXT_LUT_FADE         0x7f11
#define PROC_ID_EXT_LUT_RESCAN       0x7f12
#define PROC_ID_EXT_BULB14           0x7f13
#define PROC_ID_EXT_ASPECT43         0x7f14
#define PROC_ID_EXT_WIFI5G           0x7f15
#define PROC_ID_EXT_LUT_HIGHLIGHTS   0x7f16
#define PROC_ID_EXT_LUT_SHADOWS      0x7f17
#define PROC_ID_EXT_LUT_PACK         0x7f18
#define PROC_ID_EXT_LUT_SUBMENU      0x7f19
#define PROC_ID_EXT_SFX_SUBMENU      0x7f1a
#define PROC_ID_EXT_FB_SUBMENU       0x7f1b
#define PROC_ID_EXT_FB_START         0x7f1c
#define PROC_ID_EXT_FB_SHOTS         0x7f1d
#define PROC_ID_EXT_FB_STEP          0x7f1e
#define PROC_ID_EXT_FB_DIR           0x7f1f
#define PROC_ID_EXT_FB_RETURN        0x7f21
#define PROC_ID_EXT_FB_GROUP         0x7f22
#define PROC_ID_EXT_FB_HUD           0x7f4c
#define PROC_ID_EXT_FB_SHORTCUT      0x7f4d
#define PROC_ID_EXT_FB_VIEW_OPEN     0x7f4e
#define PROC_ID_EXT_RADIAL_SHORTCUT  0x7f4f
#define PROC_ID_EXT_VID_SUBMENU      0x7f23
#define PROC_ID_EXT_VID_ENABLE       0x7f24
#define PROC_ID_EXT_VID_OS_MODE      0x7f25
#define PROC_ID_EXT_VID_GOP_MODE     0x7f26
#define PROC_ID_EXT_VID_MAX_TIER     0x7f27
#define PROC_ID_EXT_VID_CODEC        0x7f28
#define PROC_ID_EXT_DISPLAY_CAL      0x7f29
#define PROC_ID_EXT_PERF_FIX         0x7f2a
#define PROC_ID_EXT_LUT_LIVE_PICK    0x7f2b
#define PROC_ID_EXT_LUT_SHORTCUT     0x7f2c
#define PROC_ID_EXT_LUT_SIDE         0x7f2d
#define PROC_ID_EXT_LUT_S1_EXIT      0x7f2e
#define PROC_ID_EXT_DCAL_SUBMENU     0x7f2f
#define PROC_ID_EXT_DCAL_LIVE        0x7f30
#define PROC_ID_EXT_DCAL_TEMP        0x7f31
#define PROC_ID_EXT_DCAL_TINT        0x7f32
#define PROC_ID_EXT_DCAL_SAT         0x7f33
#define PROC_ID_EXT_DCAL_HUE         0x7f34
#define PROC_ID_EXT_DCAL_RGAIN       0x7f35
#define PROC_ID_EXT_DCAL_GGAIN       0x7f36
#define PROC_ID_EXT_DCAL_BGAIN       0x7f37
#define PROC_ID_EXT_DCAL_SAVE_SD     0x7f38
#define PROC_ID_EXT_DCAL_RESET       0x7f39
#define PROC_ID_EXT_DCAL_SHORTCUT    0x7f3a
#define PROC_ID_EXT_DCAL_SIDE        0x7f3b
#define PROC_ID_EXT_DCAL_S1_EXIT     0x7f3c
#define PROC_ID_EXT_STAPLE           0x7f3d
#define PROC_ID_EXT_CFG_AUTOSAVE     0x7f3e
#define PROC_ID_EXT_CFG_SAVE         0x7f3f
#define PROC_ID_EXT_LONG_EXP         0x7f40
#define PROC_ID_EXT_PB_WAVE          0x7f41
#define PROC_ID_EXT_PBE_SUBMENU      0x7f42
#define PROC_ID_EXT_LUT_MODE         0x7f43
#define PROC_ID_EXT_VID_NR_MODE      0x7f44
#define PROC_ID_EXT_VID_DCV          0x7f45
#define PROC_ID_EXT_REAR_LCD60       0x7f46
#define PROC_ID_EXT_EV_SUBMENU       0x7f47
#define PROC_ID_EXT_EV_HOLD_KEY      0x7f48
#define PROC_ID_EXT_REC_FRAME        0x7f49
#define PROC_ID_EXT_VID_CHROMA       0x7f4a
#define PROC_ID_EXT_LV_WAVE          0x7f4b
#define PROC_ID_EXT_DEXP_SUBMENU     0x7f50
#define PROC_ID_EXT_DEXP_ENABLE      0x7f51
#define PROC_ID_EXT_DEXP_BLEND       0x7f52
#define PROC_ID_EXT_DEXP_GHOST       0x7f53
#define PROC_ID_EXT_DEXP_QUALITY     0x7f54
#define PROC_ID_EXT_DEXP_CLEAR       0x7f55
#define PROC_ID_EXT_DEXP_BROWSE      0x7f56
#define PROC_ID_EXT_DEXP_HIDEKEY     0x7f57
#define PROC_ID_EXT_LIRO_MENU        0x7f60
#define PROC_ID_EXT_MAX              0x7f60

/* Custom synthetic string resource IDs */
#define STR_SYN_BASE              0x7f010000u
#define STR_SYN_TAB_TITLE         0x7f010001u
#define STR_SYN_EV_SHIELD_T       0x7f010002u
#define STR_SYN_EV_SHIELD_G       0x7f010003u
#define STR_SYN_DUAL_HUD_T        0x7f010004u
#define STR_SYN_DUAL_HUD_G        0x7f010005u
#define STR_SYN_PB_FOCUS_T        0x7f010006u
#define STR_SYN_PB_FOCUS_G        0x7f010007u
#define STR_SYN_SFX_EN_T          0x7f010008u
#define STR_SYN_SFX_EN_G          0x7f010009u
#define STR_SYN_SFX_VOL_T         0x7f01000au
#define STR_SYN_SFX_VOL_G         0x7f01000bu
#define STR_SYN_SFX_PREV_T        0x7f01000cu
#define STR_SYN_SFX_PREV_G        0x7f01000du
#define STR_SYN_SFX_SEL_T         0x7f01000eu
#define STR_SYN_SFX_SEL_G         0x7f01000fu
#define STR_SYN_SFX_SCAN_T        0x7f010010u
#define STR_SYN_SFX_SCAN_G        0x7f010011u
#define STR_SYN_RESET_T           0x7f010012u
#define STR_SYN_RESET_G           0x7f010013u
#define STR_SYN_VOL_LOW           0x7f010014u
#define STR_SYN_VOL_MID           0x7f010015u
#define STR_SYN_VOL_HIGH          0x7f010016u
#define STR_SYN_TOUCH_T           0x7f010017u
#define STR_SYN_TOUCH_G           0x7f010018u
#define STR_SYN_SFX_MODE_OFF      0x7f010019u
#define STR_SYN_SFX_MODE_MECH     0x7f01001au
#define STR_SYN_SFX_MODE_ESHUT    0x7f01001bu
#define STR_SYN_SFX_MODE_BOTH     0x7f01001cu
#define STR_SYN_SFX_SCAN_DONE     0x7f01001du
#define STR_SYN_SFX_SCAN_OK       0x7f01001eu
#define STR_SYN_PB_SMALL          0x7f01001fu
#define STR_SYN_PB_LARGE          0x7f010020u
#define STR_SYN_MASK_T            0x7f010021u
#define STR_SYN_MASK_G            0x7f010022u
#define STR_SYN_MASK_11           0x7f010023u
#define STR_SYN_MASK_235          0x7f010024u
#define STR_SYN_MASK_43           0x7f010025u
#define STR_SYN_MASK_STYLE_T      0x7f010026u
#define STR_SYN_MASK_STYLE_G      0x7f010027u
#define STR_SYN_MASK_STYLE_SEMI   0x7f010028u
#define STR_SYN_MASK_STYLE_SOLID  0x7f010029u
#define STR_SYN_MASK_STYLE_LINE   0x7f01002au
#define STR_SYN_LUT_SEL_T         0x7f01002bu
#define STR_SYN_LUT_SEL_G         0x7f01002cu
#define STR_SYN_LUT_STR_T         0x7f01002du
#define STR_SYN_LUT_STR_G         0x7f01002eu
#define STR_SYN_LUT_CON_T         0x7f01002fu
#define STR_SYN_LUT_CON_G         0x7f010030u
#define STR_SYN_LUT_SAT_T         0x7f010031u
#define STR_SYN_LUT_SAT_G         0x7f010032u
#define STR_SYN_LUT_FADE_T        0x7f010033u
#define STR_SYN_LUT_FADE_G        0x7f010034u
#define STR_SYN_LUT_SCAN_T        0x7f010035u
#define STR_SYN_LUT_SCAN_G        0x7f010036u
#define STR_SYN_LUT_SCAN_DONE     0x7f010037u
#define STR_SYN_LUT_SCAN_OK       0x7f010038u
#define STR_SYN_BULB14_T          0x7f010039u
#define STR_SYN_BULB14_G          0x7f01003au
#define STR_SYN_ASPECT43_T        0x7f01003bu
#define STR_SYN_ASPECT43_G        0x7f01003cu
#define STR_SYN_WIFI5G_T          0x7f01003du
#define STR_SYN_WIFI5G_G          0x7f01003eu
#define STR_SYN_LUT_HL_T          0x7f010040u
#define STR_SYN_LUT_HL_G          0x7f010041u
#define STR_SYN_LUT_SH_T          0x7f010042u
#define STR_SYN_LUT_SH_G          0x7f010043u
#define STR_SYN_LUT_PACK_T        0x7f010044u
#define STR_SYN_LUT_PACK_G        0x7f010045u
#define STR_SYN_LUT_SUB_T         0x7f010046u
#define STR_SYN_LUT_SUB_G         0x7f010047u
#define STR_SYN_SFX_SUB_T         0x7f010048u
#define STR_SYN_SFX_SUB_G         0x7f010049u
#define STR_SYN_LUT_LVL_BASE      0x7f010050u /* 7 items: -6,-4,-2,0,+2,+4,+6 */
#define STR_SYN_LUT_FADE_BASE     0x7f010060u /* 10 items: 0..9 */
#define STR_SYN_WIFI5G_OPT_BASE   0x7f010070u /* 6 items: 关闭/自动/36/44/149/161 */
#define STR_SYN_SFX_ITEM_BASE     0x7f010080u /* up to 17 SFX items */
#define STR_SYN_LUT_ITEM_BASE     0x7f010100u /* up to 65 LUT items */
#define STR_SYN_LUT_PACK_BASE     0x7f010180u /* up to 16 LUT packs */
#define STR_SYN_LUT_STR_BASE      0x7f010200u /* 20 items: 10%..200% */
#define STR_SYN_FB_SUB_T          0x7f010220u
#define STR_SYN_FB_SUB_G          0x7f010221u
#define STR_SYN_FB_START_T        0x7f010222u
#define STR_SYN_FB_START_G        0x7f010223u
#define STR_SYN_FB_SHOTS_T        0x7f010224u
#define STR_SYN_FB_SHOTS_G        0x7f010225u
#define STR_SYN_FB_STEP_T         0x7f010226u
#define STR_SYN_FB_STEP_G         0x7f010227u
#define STR_SYN_FB_DIR_T          0x7f010228u
#define STR_SYN_FB_DIR_G          0x7f010229u
#define STR_SYN_FB_DIR_FAR        0x7f01022au
#define STR_SYN_FB_DIR_NEAR       0x7f01022bu
#define STR_SYN_FB_DIR_AROUND     0x7f0102beu
#define STR_SYN_FB_RET_T          0x7f01022eu
#define STR_SYN_FB_RET_G          0x7f01022fu
#define STR_SYN_FB_SHOTS_BASE     0x7f010230u /* 8 items: 3..99 */
#define STR_SYN_FB_STEP_BASE      0x7f010240u /* 10 items: 1..10 */
#define STR_SYN_FB_GRP_T          0x7f01025au
#define STR_SYN_FB_GRP_G          0x7f01025bu
#define STR_SYN_FB_HUD_T          0x7f01025cu
#define STR_SYN_FB_HUD_G          0x7f01025du
#define STR_SYN_FB_KEY_T          0x7f01025eu
#define STR_SYN_FB_KEY_G          0x7f01025fu
#define STR_SYN_VID_SUB_T         0x7f010260u
#define STR_SYN_VID_SUB_G         0x7f010261u
#define STR_SYN_VID_EN_T          0x7f010262u
#define STR_SYN_VID_EN_G          0x7f010263u
#define STR_SYN_VID_OS_T          0x7f010264u
#define STR_SYN_VID_OS_G          0x7f010265u
#define STR_SYN_VID_GOP_T         0x7f010266u
#define STR_SYN_VID_GOP_G         0x7f010267u
#define STR_SYN_VID_TIER_T        0x7f010268u
#define STR_SYN_VID_TIER_G        0x7f010269u
#define STR_SYN_VID_CODEC_T       0x7f01026au
#define STR_SYN_VID_CODEC_G       0x7f01026bu
#define STR_SYN_VID_OS_BASE       0x7f010270u /* 3 items */
#define STR_SYN_VID_GOP_BASE      0x7f010280u /* 3 items */
#define STR_SYN_VID_TIER_BASE     0x7f010290u /* 2 items */
#define STR_SYN_VID_CODEC_BASE    0x7f0102a0u /* 2 items */
#define STR_SYN_DCAL_T            0x7f0102b0u
#define STR_SYN_DCAL_G            0x7f0102b1u
#define STR_SYN_PERF_T            0x7f0102b2u
#define STR_SYN_PERF_G            0x7f0102b3u
#define STR_SYN_LUTVIEW_OPEN_T    0x7f0102b4u
#define STR_SYN_LUTVIEW_OPEN_G    0x7f0102b5u
#define STR_SYN_LUTVIEW_KEY_T     0x7f0102b6u
#define STR_SYN_LUTVIEW_KEY_G     0x7f0102b7u
#define STR_SYN_LUTVIEW_SIDE_T    0x7f0102b8u
#define STR_SYN_LUTVIEW_SIDE_G    0x7f0102b9u
#define STR_SYN_LUTVIEW_S1_T      0x7f0102bau
#define STR_SYN_LUTVIEW_S1_G      0x7f0102bbu
#define STR_SYN_FB_OPEN_T         0x7f0102bcu
#define STR_SYN_FB_OPEN_G         0x7f0102bdu
#define STR_SYN_DCAL_OPT_BASE     0x7f0102c0u /* 6 items */
#define STR_SYN_LUTVIEW_KEY_BASE  0x7f0102d0u /* 7 items */
#define STR_SYN_LUTVIEW_SIDE_BASE 0x7f0102d8u /* 2 items */
#define STR_SYN_VID_PRESET_BASE   0x7f010300u /* up to 64 preset title/guide pairs */
#define STR_SYN_DCAL_SUB_T        0x7f010400u
#define STR_SYN_DCAL_SUB_G        0x7f010401u
#define STR_SYN_DCAL_LIVE_T       0x7f010402u
#define STR_SYN_DCAL_LIVE_G       0x7f010403u
#define STR_SYN_DCAL_TEMP_T       0x7f010404u
#define STR_SYN_DCAL_TEMP_G       0x7f010405u
#define STR_SYN_DCAL_TINT_T       0x7f010406u
#define STR_SYN_DCAL_TINT_G       0x7f010407u
#define STR_SYN_DCAL_SAT_T        0x7f010408u
#define STR_SYN_DCAL_SAT_G        0x7f010409u
#define STR_SYN_DCAL_HUE_T        0x7f01040au
#define STR_SYN_DCAL_HUE_G        0x7f01040bu
#define STR_SYN_DCAL_RGAIN_T      0x7f01040cu
#define STR_SYN_DCAL_RGAIN_G      0x7f01040du
#define STR_SYN_DCAL_GGAIN_T      0x7f01040eu
#define STR_SYN_DCAL_GGAIN_G      0x7f01040fu
#define STR_SYN_DCAL_BGAIN_T      0x7f010410u
#define STR_SYN_DCAL_BGAIN_G      0x7f010411u
#define STR_SYN_DCAL_SAVE_T       0x7f010412u
#define STR_SYN_DCAL_SAVE_G       0x7f010413u
#define STR_SYN_DCAL_RESET_T      0x7f010414u
#define STR_SYN_DCAL_RESET_G      0x7f010415u
#define STR_SYN_DCAL_KEY_T        0x7f010416u
#define STR_SYN_DCAL_KEY_G        0x7f010417u
#define STR_SYN_DCAL_SIDE_T       0x7f010418u
#define STR_SYN_DCAL_SIDE_G       0x7f010419u
#define STR_SYN_DCAL_S1_T         0x7f01041au
#define STR_SYN_DCAL_S1_G         0x7f01041bu
#define STR_SYN_DCAL_LVL_BASE     0x7f010420u /* 21 items: -10..0..+10 */
#define STR_SYN_STAPLE_T          0x7f010440u
#define STR_SYN_STAPLE_G          0x7f010441u
#define STR_SYN_CFG_AUTO_T        0x7f010442u
#define STR_SYN_CFG_AUTO_G        0x7f010443u
#define STR_SYN_CFG_SAVE_T        0x7f010444u
#define STR_SYN_CFG_SAVE_G        0x7f010445u
#define STR_SYN_LEXP_T            0x7f010446u
#define STR_SYN_LEXP_G            0x7f010447u
#define STR_SYN_LEXP_OPT_BASE     0x7f010450u /* 4 items */
#define STR_SYN_PBWAVE_T          0x7f010460u
#define STR_SYN_PBWAVE_G          0x7f010461u
#define STR_SYN_PBWAVE_LUMA       0x7f010462u
#define STR_SYN_PBE_SUB_T         0x7f010464u
#define STR_SYN_PBE_SUB_G         0x7f010465u
#define STR_SYN_PBWAVE_PARADE     0x7f010466u
#define STR_SYN_PBWAVE_WAVEVEC    0x7f010467u
#define STR_SYN_PBWAVE_FALSECOLOR 0x7f010468u
#define STR_SYN_LUT_MODE_T        0x7f010470u
#define STR_SYN_LUT_MODE_G        0x7f010471u
#define STR_SYN_LUT_MODE_BASE     0x7f010472u /* 4 items */
#define STR_SYN_VID_NR_T          0x7f010480u
#define STR_SYN_VID_NR_G          0x7f010481u
#define STR_SYN_VID_DCV_T         0x7f010482u
#define STR_SYN_VID_DCV_G         0x7f010483u
#define STR_SYN_RLCD60_T          0x7f010484u
#define STR_SYN_RLCD60_G          0x7f010485u
#define STR_SYN_VID_NR_BASE       0x7f010490u /* 3 items */
#define STR_SYN_VID_DCV_BASE      0x7f010498u /* 2 items */
#define STR_SYN_EV_SUB_T          0x7f0104a0u
#define STR_SYN_EV_SUB_G          0x7f0104a1u
#define STR_SYN_EV_HOLD_T         0x7f0104a2u
#define STR_SYN_EV_HOLD_G         0x7f0104a3u
#define STR_SYN_EV_HOLD_BASE      0x7f0104b0u /* 9 items: 关闭/Fn/MENU/C1~C4/AEL/录像键 */
#define STR_SYN_REC_FRAME_T       0x7f0104c0u
#define STR_SYN_REC_FRAME_G       0x7f0104c1u
#define STR_SYN_VID_CHROMA_T      0x7f0104c2u
#define STR_SYN_VID_CHROMA_G      0x7f0104c3u
#define STR_SYN_VID_CHROMA_BASE   0x7f0104c4u /* 3 items */
#define STR_SYN_LVWAVE_T          0x7f0104d0u
#define STR_SYN_LVWAVE_G          0x7f0104d1u
#define STR_SYN_LVWAVE_LUMA       0x7f0104d2u
#define STR_SYN_LVWAVE_PARADE     0x7f0104d3u
#define STR_SYN_LVWAVE_WAVEVEC    0x7f0104d4u
#define STR_SYN_LVWAVE_FALSECOLOR 0x7f0104d5u
#define STR_SYN_DEXP_SUB_T        0x7f010500u
#define STR_SYN_DEXP_SUB_G        0x7f010501u
#define STR_SYN_DEXP_EN_T         0x7f010502u
#define STR_SYN_DEXP_EN_G         0x7f010503u
#define STR_SYN_DEXP_BLEND_T      0x7f010504u
#define STR_SYN_DEXP_BLEND_G      0x7f010505u
#define STR_SYN_DEXP_GHOST_T      0x7f010506u
#define STR_SYN_DEXP_GHOST_G      0x7f010507u
#define STR_SYN_DEXP_QUAL_T       0x7f010508u
#define STR_SYN_DEXP_QUAL_G       0x7f010509u
#define STR_SYN_DEXP_CLR_T        0x7f01050au
#define STR_SYN_DEXP_CLR_G        0x7f01050bu
#define STR_SYN_DEXP_BR_T         0x7f01050cu
#define STR_SYN_DEXP_BR_G         0x7f01050du
#define STR_SYN_DEXP_HK_T         0x7f01050eu
#define STR_SYN_DEXP_HK_G         0x7f01050fu
#define STR_SYN_DEXP_EN_BASE      0x7f010510u /* 2 items: 关/开 */
#define STR_SYN_DEXP_BLEND_BASE   0x7f010514u /* 5 items */
#define STR_SYN_DEXP_GHOST_BASE   0x7f010520u /* 4 items */
#define STR_SYN_DEXP_QUAL_BASE    0x7f010528u /* 3 items */
#define STR_SYN_DEXP_HK_BASE      0x7f010530u /* 6 items */
#define STR_SYN_RADIAL_SHORTCUT_T 0x7f0104e0u
#define STR_SYN_RADIAL_SHORTCUT_G 0x7f0104e1u
#define STR_SYN_LIRO_MENU_T       0x7f010540u
#define STR_SYN_LIRO_MENU_G       0x7f010541u

/* Exact 40-byte A7R3 CmnViewSettingNode layout */
struct cmn_setting_prop_rec {
    int32_t key;
    int32_t kind;
    uint32_t value;
};

struct cmn_setting_props {
    const struct cmn_setting_prop_rec *recs;
    int count;
};

struct cmn_setting_node {
    unsigned vptr;
    void **children;
    int count;
    const struct cmn_setting_props *properties;
    void *parent;
    int depth;
    int selected;
    int selectable;
    int physical;
    unsigned state;
};

typedef int  (*mlt_update_fn)(void *self);
typedef void (*mlt_place_wgt_fn)(void *self, void *widget, const int16_t rect[4], int visible);
typedef int  (*mlt_get_row_cnt_fn)(void *self, int cat, int page);
typedef void (*gen_icon_set_img_fn)(void *icon, unsigned res_id, int flag);
typedef void (*gen_icon_set_bool_fn)(void *icon, int flag);
typedef void (*res_get_img_size_fn)(unsigned res_id, uint16_t *out_w, uint16_t *out_h);
typedef void (*text_setstr_id_fn)(void *sprite, unsigned res_id);
typedef void (*text_setstr_cstr_fn)(void *sprite, const char *utf8);
typedef int  (*popup_open_fn)(void *popup, void *open_info, void *node);

typedef int (*mgr_get_value_fn)(void *mgr, int proc_id, int *out_val);
typedef int (*mgr_set_value_fn)(void *mgr, int proc_id, int val);
typedef int (*mgr_query_fn)(void *mgr, int proc_id);
typedef int (*mgr_query_val_fn)(void *mgr, int proc_id, int val);
typedef int (*mgr_exec_fn)(void *mgr, int proc_id);

/* Hook state */
static int g_tab7_installed;
static unsigned long g_vu2_base;
static unsigned long g_obj_base;

static struct cmn_setting_node *g_root_node;
static void **g_orig_root_children;
static int g_orig_root_count;
static void *g_root_children7[7];

static volatile unsigned long *g_mlt_update_slot;
static unsigned long g_orig_mlt_update;
static mlt_update_fn g_real_mlt_update;
static mlt_place_wgt_fn g_mlt_place_wgt;
static mlt_get_row_cnt_fn g_mlt_get_row_cnt;
static gen_icon_set_bool_fn g_icon_set_scaling;
static gen_icon_set_bool_fn g_icon_set_filter;
static uint16_t g_tab7_fg_w;
static uint16_t g_tab7_fg_h;

static unsigned long g_mgr_vt_raw[PROC_MGR_VT_COPY_WORDS];
static volatile unsigned long *g_mgr_vptr_slot;
static unsigned long g_orig_mgr_vptr;
static mgr_get_value_fn g_real_get_value;
static mgr_set_value_fn g_real_set_value;
static void *g_last_native_mgr;   /* last CmnViewProcessDataMgr* seen by hooks */
static mgr_query_fn     g_real_is_grayout;
static mgr_query_val_fn g_real_is_grayout_val;
static mgr_query_fn     g_real_is_disable;
static mgr_query_val_fn g_real_is_disable_val;
static mgr_exec_fn      g_real_exec;

static volatile unsigned long *g_text_setstr_got;
static unsigned long g_orig_text_setstr_got;
static text_setstr_id_fn g_real_text_setstr_id;
static text_setstr_cstr_fn g_real_text_setstr_cstr;

static volatile unsigned long *g_popup_open_got;
static unsigned long g_orig_popup_open_got;
static popup_open_fn g_real_popup_open;
static void *volatile g_last_mlt;
static void *volatile g_last_popup;
static volatile int g_scan_popup_opening;
static char g_scan_popup_msg[64];
static char g_scan_row_msg[32];
static char g_lut_scan_popup_msg[64];
static char g_lut_scan_row_msg[32];

static volatile unsigned g_mlt_hits;
static volatile unsigned g_mgr_hits;
static volatile unsigned g_text_hits;
static unsigned g_last_mlt_hits;
static unsigned g_last_mgr_hits;
static unsigned g_last_text_hits;

/* =========================================================================
 * Custom CmnViewSettingNode Tree for Tab 6 (2 Pages, 9 Native Setting Items)
 * ========================================================================= */

static const struct cmn_setting_prop_rec g_tab7_recs[] = {
    { 0x00, 0, 0xffffffffu },
    { 0x02, 0, SONY_TAB7_FG_ICON }, /* Foreground white icon overlay (paired with 0x0205d9b5/b7/b4) */
    { 0x06, 0, 0xffffffffu },
    { 0x13, 1, 2u },                /* Tab theme group */
    { 0x1d, 0, SONY_TAB7_BG_NORM }, /* Sony unused 7th tab background normal */
    { 0x1e, 0, 0x0205d9b7u },       /* Sony unused 7th tab background active */
    { 0x1f, 0, 0x0205d9b4u },       /* Sony unused 7th tab background highlight */
};
static const struct cmn_setting_props g_tab7_props = { g_tab7_recs, 7 };

static const struct cmn_setting_prop_rec g_page1_recs[] = {
    { 0x00, 0, STR_SYN_TAB_TITLE },
    { 0x06, 0, STR_SYN_TAB_TITLE },
    { 0x0b, 1, 1u },
};
static const struct cmn_setting_props g_page1_props = { g_page1_recs, 3 };

static const struct cmn_setting_prop_rec g_page2_recs[] = {
    { 0x00, 0, STR_SYN_TAB_TITLE },
    { 0x06, 0, STR_SYN_TAB_TITLE },
    { 0x0b, 1, 2u },
};
static const struct cmn_setting_props g_page2_props = { g_page2_recs, 3 };

static const struct cmn_setting_prop_rec g_page3_recs[] = {
    { 0x00, 0, STR_SYN_TAB_TITLE },
    { 0x06, 0, STR_SYN_TAB_TITLE },
    { 0x0b, 1, 3u },
};
static const struct cmn_setting_props g_page3_props = { g_page3_recs, 3 };

static const struct cmn_setting_prop_rec g_page4_recs[] = {
    { 0x00, 0, STR_SYN_TAB_TITLE },
    { 0x06, 0, STR_SYN_TAB_TITLE },
    { 0x0b, 1, 4u },
};
static const struct cmn_setting_props g_page4_props = { g_page4_recs, 3 };

static const struct cmn_setting_prop_rec g_page5_recs[] = {
    { 0x00, 0, STR_SYN_TAB_TITLE },
    { 0x06, 0, STR_SYN_TAB_TITLE },
    { 0x0b, 1, 5u },
};
static const struct cmn_setting_props g_page5_props = { g_page5_recs, 3 };

static const struct cmn_setting_prop_rec g_subpage_recs[] = {
    { 0x0b, 1, 2u },
};
static const struct cmn_setting_props g_subpage_props = { g_subpage_recs, 1 };

#define DECL_TOGGLE_ITEM(TAG, STR_T, STR_G, PROC_ID) \
    static const struct cmn_setting_prop_rec TAG##_recs[] = { \
        { 0x00, 0, (STR_T) }, \
        { 0x06, 0, (STR_G) }, \
        { 0x0b, 1, 2u }, \
        { 0x0c, 1, 0u }, /* style 0: level-2 option list popup */ \
        { 0x0e, 1, (uint32_t)(PROC_ID) }, \
        { 0x20, 1, 0u }, \
    }; \
    static const struct cmn_setting_props TAG##_props = { TAG##_recs, 6 };

#define DECL_SUBMENU_ITEM(TAG, STR_T, STR_G, PROC_ID) \
    static const struct cmn_setting_prop_rec TAG##_recs[] = { \
        { 0x00, 0, (STR_T) }, \
        { 0x06, 0, (STR_G) }, \
        { 0x0b, 1, 0u }, \
        { 0x0c, 1, 3u }, /* style 3: PAS_MenuListCategorizedItem sub-menu */ \
        { 0x0e, 1, (uint32_t)(PROC_ID) }, \
    }; \
    static const struct cmn_setting_props TAG##_props = { TAG##_recs, 5 };

DECL_SUBMENU_ITEM(g_sub_lut_root,  STR_SYN_LUT_SUB_T,  STR_SYN_LUT_SUB_G,  PROC_ID_EXT_LUT_SUBMENU)
DECL_SUBMENU_ITEM(g_sub_sfx_root,  STR_SYN_SFX_SUB_T,  STR_SYN_SFX_SUB_G,  PROC_ID_EXT_SFX_SUBMENU)
DECL_SUBMENU_ITEM(g_sub_fb_root,   STR_SYN_FB_SUB_T,   STR_SYN_FB_SUB_G,   PROC_ID_EXT_FB_SUBMENU)
DECL_SUBMENU_ITEM(g_sub_dexp_root, STR_SYN_DEXP_SUB_T, STR_SYN_DEXP_SUB_G, PROC_ID_EXT_DEXP_SUBMENU)
DECL_TOGGLE_ITEM(g_dexp_en,        STR_SYN_DEXP_EN_T,  STR_SYN_DEXP_EN_G,  PROC_ID_EXT_DEXP_ENABLE)
DECL_TOGGLE_ITEM(g_dexp_blend,     STR_SYN_DEXP_BLEND_T, STR_SYN_DEXP_BLEND_G, PROC_ID_EXT_DEXP_BLEND)
DECL_TOGGLE_ITEM(g_dexp_ghost,     STR_SYN_DEXP_GHOST_T, STR_SYN_DEXP_GHOST_G, PROC_ID_EXT_DEXP_GHOST)
DECL_TOGGLE_ITEM(g_dexp_qual,      STR_SYN_DEXP_QUAL_T,  STR_SYN_DEXP_QUAL_G,  PROC_ID_EXT_DEXP_QUALITY)
DECL_TOGGLE_ITEM(g_dexp_hk,        STR_SYN_DEXP_HK_T,    STR_SYN_DEXP_HK_G,    PROC_ID_EXT_DEXP_HIDEKEY)
DECL_SUBMENU_ITEM(g_sub_vid_root,  STR_SYN_VID_SUB_T,  STR_SYN_VID_SUB_G,  PROC_ID_EXT_VID_SUBMENU)
DECL_SUBMENU_ITEM(g_sub_dcal_root, STR_SYN_DCAL_SUB_T, STR_SYN_DCAL_SUB_G, PROC_ID_EXT_DCAL_SUBMENU)
DECL_SUBMENU_ITEM(g_sub_pbe_root,  STR_SYN_PBE_SUB_T,  STR_SYN_PBE_SUB_G,  PROC_ID_EXT_PBE_SUBMENU)
DECL_SUBMENU_ITEM(g_sub_ev_root,   STR_SYN_EV_SUB_T,   STR_SYN_EV_SUB_G,   PROC_ID_EXT_EV_SUBMENU)

#define DECL_EXEC_ITEM(TAG, STR_T, STR_G, PROC_ID) \
    static const struct cmn_setting_prop_rec TAG##_recs[] = { \
        { 0x00, 0, (STR_T) }, \
        { 0x06, 0, (STR_G) }, \
        { 0x0b, 1, 2u }, \
        { 0x0c, 1, 4u }, /* style 4: direct action item */ \
        { 0x0e, 1, (uint32_t)(PROC_ID) }, \
        { 0x20, 1, 0u }, \
    }; \
    static const struct cmn_setting_props TAG##_props = { TAG##_recs, 6 };

DECL_TOGGLE_ITEM(g_p1_ev,   STR_SYN_EV_SHIELD_T, STR_SYN_EV_SHIELD_G, PROC_ID_EXT_EV_SHIELD)
DECL_TOGGLE_ITEM(g_ev_hold_item, STR_SYN_EV_HOLD_T, STR_SYN_EV_HOLD_G, PROC_ID_EXT_EV_HOLD_KEY)
DECL_TOGGLE_ITEM(g_p1_dual, STR_SYN_DUAL_HUD_T,  STR_SYN_DUAL_HUD_G,  PROC_ID_EXT_DUAL_HUD)
DECL_TOGGLE_ITEM(g_p1_pb,   STR_SYN_PB_FOCUS_T,  STR_SYN_PB_FOCUS_G,  PROC_ID_EXT_PB_FOCUS)
DECL_TOGGLE_ITEM(g_p1_tch,  STR_SYN_TOUCH_T,     STR_SYN_TOUCH_G,     PROC_ID_EXT_MENU_TOUCH)
DECL_TOGGLE_ITEM(g_p1_sfx,  STR_SYN_SFX_EN_T,    STR_SYN_SFX_EN_G,    PROC_ID_EXT_SFX_ENABLE)
DECL_TOGGLE_ITEM(g_p1_vol,  STR_SYN_SFX_VOL_T,   STR_SYN_SFX_VOL_G,   PROC_ID_EXT_SFX_VOL)

DECL_TOGGLE_ITEM(g_p2_sel,  STR_SYN_SFX_SEL_T,   STR_SYN_SFX_SEL_G,   PROC_ID_EXT_SFX_SELECT)
DECL_EXEC_ITEM  (g_p2_prv,  STR_SYN_SFX_PREV_T,  STR_SYN_SFX_PREV_G,  PROC_ID_EXT_SFX_PREVIEW)
DECL_TOGGLE_ITEM(g_p2_scan,   STR_SYN_SFX_SCAN_T,   STR_SYN_SFX_SCAN_G,   PROC_ID_EXT_SFX_RESCAN)
DECL_TOGGLE_ITEM(g_p2_mask,   STR_SYN_MASK_T,       STR_SYN_MASK_G,       PROC_ID_EXT_FRAME_MASK)
DECL_TOGGLE_ITEM(g_p2_mstyle, STR_SYN_MASK_STYLE_T, STR_SYN_MASK_STYLE_G, PROC_ID_EXT_FRAME_MASK_STYLE)
DECL_EXEC_ITEM  (g_p2_rst,    STR_SYN_RESET_T,      STR_SYN_RESET_G,      PROC_ID_EXT_RESET_ALL)

DECL_TOGGLE_ITEM(g_p3_lut_sel,  STR_SYN_LUT_SEL_T,  STR_SYN_LUT_SEL_G,  PROC_ID_EXT_LUT_SELECT)
DECL_TOGGLE_ITEM(g_p3_lut_str,  STR_SYN_LUT_STR_T,  STR_SYN_LUT_STR_G,  PROC_ID_EXT_LUT_STRENGTH)
DECL_TOGGLE_ITEM(g_p3_lut_con,  STR_SYN_LUT_CON_T,  STR_SYN_LUT_CON_G,  PROC_ID_EXT_LUT_CONTRAST)
DECL_TOGGLE_ITEM(g_p3_lut_sat,  STR_SYN_LUT_SAT_T,  STR_SYN_LUT_SAT_G,  PROC_ID_EXT_LUT_SAT)
DECL_TOGGLE_ITEM(g_p3_lut_fade, STR_SYN_LUT_FADE_T, STR_SYN_LUT_FADE_G, PROC_ID_EXT_LUT_FADE)
DECL_TOGGLE_ITEM(g_p3_lut_scan, STR_SYN_LUT_SCAN_T, STR_SYN_LUT_SCAN_G, PROC_ID_EXT_LUT_RESCAN)
DECL_TOGGLE_ITEM(g_p4_bulb14,   STR_SYN_BULB14_T,   STR_SYN_BULB14_G,   PROC_ID_EXT_BULB14)
DECL_TOGGLE_ITEM(g_p4_aspect43, STR_SYN_ASPECT43_T, STR_SYN_ASPECT43_G, PROC_ID_EXT_ASPECT43)
DECL_TOGGLE_ITEM(g_p4_staple,   STR_SYN_STAPLE_T,   STR_SYN_STAPLE_G,   PROC_ID_EXT_STAPLE)
DECL_TOGGLE_ITEM(g_p4_rlcd60,   STR_SYN_RLCD60_T,   STR_SYN_RLCD60_G,   PROC_ID_EXT_REAR_LCD60)
DECL_TOGGLE_ITEM(g_p4_cfg_auto, STR_SYN_CFG_AUTO_T, STR_SYN_CFG_AUTO_G, PROC_ID_EXT_CFG_AUTOSAVE)
DECL_EXEC_ITEM  (g_p4_cfg_save, STR_SYN_CFG_SAVE_T, STR_SYN_CFG_SAVE_G, PROC_ID_EXT_CFG_SAVE)
DECL_TOGGLE_ITEM(g_p4_lexp,     STR_SYN_LEXP_T,     STR_SYN_LEXP_G,     PROC_ID_EXT_LONG_EXP)
DECL_TOGGLE_ITEM(g_p4_pbwave,   STR_SYN_PBWAVE_T,   STR_SYN_PBWAVE_G,   PROC_ID_EXT_PB_WAVE)
DECL_TOGGLE_ITEM(g_p4_lvwave,   STR_SYN_LVWAVE_T,   STR_SYN_LVWAVE_G,   PROC_ID_EXT_LV_WAVE)
DECL_TOGGLE_ITEM(g_p4_radial_key, STR_SYN_RADIAL_SHORTCUT_T, STR_SYN_RADIAL_SHORTCUT_G, PROC_ID_EXT_RADIAL_SHORTCUT)
DECL_TOGGLE_ITEM(g_p4_liro,     STR_SYN_LIRO_MENU_T, STR_SYN_LIRO_MENU_G, PROC_ID_EXT_LIRO_MENU)
DECL_TOGGLE_ITEM(g_p4_wifi5g,   STR_SYN_WIFI5G_T,   STR_SYN_WIFI5G_G,   PROC_ID_EXT_WIFI5G)
DECL_TOGGLE_ITEM(g_p4_lut_hl,   STR_SYN_LUT_HL_T,   STR_SYN_LUT_HL_G,   PROC_ID_EXT_LUT_HIGHLIGHTS)
DECL_TOGGLE_ITEM(g_p4_lut_sh,   STR_SYN_LUT_SH_T,   STR_SYN_LUT_SH_G,   PROC_ID_EXT_LUT_SHADOWS)
DECL_TOGGLE_ITEM(g_p4_lut_pack, STR_SYN_LUT_PACK_T, STR_SYN_LUT_PACK_G, PROC_ID_EXT_LUT_PACK)

DECL_EXEC_ITEM  (g_fb_start,    STR_SYN_FB_START_T, STR_SYN_FB_START_G, PROC_ID_EXT_FB_START)
DECL_EXEC_ITEM  (g_dexp_clr,    STR_SYN_DEXP_CLR_T, STR_SYN_DEXP_CLR_G, PROC_ID_EXT_DEXP_CLEAR)
DECL_EXEC_ITEM  (g_dexp_br,     STR_SYN_DEXP_BR_T,  STR_SYN_DEXP_BR_G,  PROC_ID_EXT_DEXP_BROWSE)
DECL_TOGGLE_ITEM(g_fb_shots,    STR_SYN_FB_SHOTS_T, STR_SYN_FB_SHOTS_G, PROC_ID_EXT_FB_SHOTS)
DECL_TOGGLE_ITEM(g_fb_step,     STR_SYN_FB_STEP_T,  STR_SYN_FB_STEP_G,  PROC_ID_EXT_FB_STEP)
DECL_TOGGLE_ITEM(g_fb_dir,      STR_SYN_FB_DIR_T,   STR_SYN_FB_DIR_G,   PROC_ID_EXT_FB_DIR)
DECL_TOGGLE_ITEM(g_fb_grp,      STR_SYN_FB_GRP_T,   STR_SYN_FB_GRP_G,   PROC_ID_EXT_FB_GROUP)
DECL_TOGGLE_ITEM(g_fb_ret,      STR_SYN_FB_RET_T,   STR_SYN_FB_RET_G,   PROC_ID_EXT_FB_RETURN)
DECL_TOGGLE_ITEM(g_fb_hud,      STR_SYN_FB_HUD_T,   STR_SYN_FB_HUD_G,   PROC_ID_EXT_FB_HUD)
DECL_TOGGLE_ITEM(g_fb_key,      STR_SYN_FB_KEY_T,   STR_SYN_FB_KEY_G,   PROC_ID_EXT_FB_SHORTCUT)
DECL_EXEC_ITEM  (g_fb_open,     STR_SYN_FB_OPEN_T,  STR_SYN_FB_OPEN_G,  PROC_ID_EXT_FB_VIEW_OPEN)
DECL_TOGGLE_ITEM(g_vid_en,      STR_SYN_VID_EN_T,   STR_SYN_VID_EN_G,   PROC_ID_EXT_VID_ENABLE)
DECL_TOGGLE_ITEM(g_vid_os,      STR_SYN_VID_OS_T,   STR_SYN_VID_OS_G,   PROC_ID_EXT_VID_OS_MODE)
DECL_TOGGLE_ITEM(g_vid_gop,     STR_SYN_VID_GOP_T,  STR_SYN_VID_GOP_G,  PROC_ID_EXT_VID_GOP_MODE)
DECL_TOGGLE_ITEM(g_vid_tier,    STR_SYN_VID_TIER_T, STR_SYN_VID_TIER_G, PROC_ID_EXT_VID_MAX_TIER)
DECL_TOGGLE_ITEM(g_vid_codec,   STR_SYN_VID_CODEC_T,STR_SYN_VID_CODEC_G,PROC_ID_EXT_VID_CODEC)
DECL_TOGGLE_ITEM(g_vid_nr,      STR_SYN_VID_NR_T,   STR_SYN_VID_NR_G,   PROC_ID_EXT_VID_NR_MODE)
DECL_TOGGLE_ITEM(g_vid_dcv,     STR_SYN_VID_DCV_T,  STR_SYN_VID_DCV_G,  PROC_ID_EXT_VID_DCV)
DECL_TOGGLE_ITEM(g_vid_rec_frame, STR_SYN_REC_FRAME_T, STR_SYN_REC_FRAME_G, PROC_ID_EXT_REC_FRAME)
DECL_TOGGLE_ITEM(g_vid_chroma,    STR_SYN_VID_CHROMA_T, STR_SYN_VID_CHROMA_G, PROC_ID_EXT_VID_CHROMA)
DECL_TOGGLE_ITEM(g_p3_dcal,     STR_SYN_DCAL_T,        STR_SYN_DCAL_G,        PROC_ID_EXT_DISPLAY_CAL)
DECL_EXEC_ITEM  (g_dcal_live,   STR_SYN_DCAL_LIVE_T,   STR_SYN_DCAL_LIVE_G,   PROC_ID_EXT_DCAL_LIVE)
DECL_TOGGLE_ITEM(g_dcal_temp,   STR_SYN_DCAL_TEMP_T,   STR_SYN_DCAL_TEMP_G,   PROC_ID_EXT_DCAL_TEMP)
DECL_TOGGLE_ITEM(g_dcal_tint,   STR_SYN_DCAL_TINT_T,   STR_SYN_DCAL_TINT_G,   PROC_ID_EXT_DCAL_TINT)
DECL_TOGGLE_ITEM(g_dcal_sat,    STR_SYN_DCAL_SAT_T,    STR_SYN_DCAL_SAT_G,    PROC_ID_EXT_DCAL_SAT)
DECL_TOGGLE_ITEM(g_dcal_hue,    STR_SYN_DCAL_HUE_T,    STR_SYN_DCAL_HUE_G,    PROC_ID_EXT_DCAL_HUE)
DECL_TOGGLE_ITEM(g_dcal_rgain,  STR_SYN_DCAL_RGAIN_T,  STR_SYN_DCAL_RGAIN_G,  PROC_ID_EXT_DCAL_RGAIN)
DECL_TOGGLE_ITEM(g_dcal_ggain,  STR_SYN_DCAL_GGAIN_T,  STR_SYN_DCAL_GGAIN_G,  PROC_ID_EXT_DCAL_GGAIN)
DECL_TOGGLE_ITEM(g_dcal_bgain,  STR_SYN_DCAL_BGAIN_T,  STR_SYN_DCAL_BGAIN_G,  PROC_ID_EXT_DCAL_BGAIN)
DECL_EXEC_ITEM  (g_dcal_save,   STR_SYN_DCAL_SAVE_T,   STR_SYN_DCAL_SAVE_G,   PROC_ID_EXT_DCAL_SAVE_SD)
DECL_EXEC_ITEM  (g_dcal_reset,  STR_SYN_DCAL_RESET_T,  STR_SYN_DCAL_RESET_G,  PROC_ID_EXT_DCAL_RESET)
DECL_TOGGLE_ITEM(g_dcal_key,    STR_SYN_DCAL_KEY_T,    STR_SYN_DCAL_KEY_G,    PROC_ID_EXT_DCAL_SHORTCUT)
DECL_TOGGLE_ITEM(g_dcal_side,   STR_SYN_DCAL_SIDE_T,   STR_SYN_DCAL_SIDE_G,   PROC_ID_EXT_DCAL_SIDE)
DECL_TOGGLE_ITEM(g_dcal_s1,     STR_SYN_DCAL_S1_T,     STR_SYN_DCAL_S1_G,     PROC_ID_EXT_DCAL_S1_EXIT)
DECL_TOGGLE_ITEM(g_p3_perf,     STR_SYN_PERF_T,        STR_SYN_PERF_G,        PROC_ID_EXT_PERF_FIX)
DECL_EXEC_ITEM  (g_p4_lut_open, STR_SYN_LUTVIEW_OPEN_T,STR_SYN_LUTVIEW_OPEN_G,PROC_ID_EXT_LUT_LIVE_PICK)
DECL_TOGGLE_ITEM(g_p4_lut_key,  STR_SYN_LUTVIEW_KEY_T, STR_SYN_LUTVIEW_KEY_G, PROC_ID_EXT_LUT_SHORTCUT)
DECL_TOGGLE_ITEM(g_p4_lut_side, STR_SYN_LUTVIEW_SIDE_T,STR_SYN_LUTVIEW_SIDE_G,PROC_ID_EXT_LUT_SIDE)
DECL_TOGGLE_ITEM(g_p4_lut_s1,   STR_SYN_LUTVIEW_S1_T,  STR_SYN_LUTVIEW_S1_G,  PROC_ID_EXT_LUT_S1_EXIT)
DECL_TOGGLE_ITEM(g_sub_lut_mode, STR_SYN_LUT_MODE_T,   STR_SYN_LUT_MODE_G,    PROC_ID_EXT_LUT_MODE)

#define DECL_OPT_REC(TAG, STR_T, STR_G, ICON, STAT, VAL) \
    static const struct cmn_setting_prop_rec TAG##_recs[] = { \
        { 0x00, 0, (STR_T) }, \
        { 0x01, 0, (ICON) }, \
        { 0x05, 0, (STAT) }, \
        { 0x06, 0, (STR_G) }, \
        { 0x0b, 1, 0u }, \
        { 0x0c, 1, 1u }, \
        { 0x0f, 1, (uint32_t)(VAL) }, \
        { 0x10, 1, (uint32_t)(VAL) }, \
    }; \
    static const struct cmn_setting_props TAG##_props = { TAG##_recs, 8 };

/* Shared ON/OFF option children for binary toggles */
DECL_OPT_REC(g_opt_on_ev,   SONY_STR_ON,  STR_SYN_EV_SHIELD_G, SONY_ICON_ON,  SONY_STAT_ON,  0u)
DECL_OPT_REC(g_opt_off_ev,  SONY_STR_OFF, STR_SYN_EV_SHIELD_G, SONY_ICON_OFF, SONY_STAT_OFF, 1u)
DECL_OPT_REC(g_opt_on_dh,   SONY_STR_ON,  STR_SYN_DUAL_HUD_G,  SONY_ICON_ON,  SONY_STAT_ON,  0u)
DECL_OPT_REC(g_opt_off_dh,  SONY_STR_OFF, STR_SYN_DUAL_HUD_G,  SONY_ICON_OFF, SONY_STAT_OFF, 1u)
DECL_OPT_REC(g_opt_on_tch,    SONY_STR_ON,  STR_SYN_TOUCH_G,     SONY_ICON_ON,  SONY_STAT_ON,  0u)
DECL_OPT_REC(g_opt_off_tch,   SONY_STR_OFF, STR_SYN_TOUCH_G,     SONY_ICON_OFF, SONY_STAT_OFF, 1u)
DECL_OPT_REC(g_opt_on_bulb14,   SONY_STR_ON,  STR_SYN_BULB14_G,    SONY_ICON_ON,  SONY_STAT_ON,  0u)
DECL_OPT_REC(g_opt_off_bulb14,  SONY_STR_OFF, STR_SYN_BULB14_G,    SONY_ICON_OFF, SONY_STAT_OFF, 1u)
DECL_OPT_REC(g_opt_on_aspect43, SONY_STR_ON,  STR_SYN_ASPECT43_G,  SONY_ICON_ON,  SONY_STAT_ON,  0u)
DECL_OPT_REC(g_opt_off_aspect43,SONY_STR_OFF, STR_SYN_ASPECT43_G,  SONY_ICON_OFF, SONY_STAT_OFF, 1u)
DECL_OPT_REC(g_opt_on_fb_ret,   SONY_STR_ON,  STR_SYN_FB_RET_G,    SONY_ICON_ON,  SONY_STAT_ON,  0u)
DECL_OPT_REC(g_opt_off_fb_ret,  SONY_STR_OFF, STR_SYN_FB_RET_G,    SONY_ICON_OFF, SONY_STAT_OFF, 1u)
DECL_OPT_REC(g_opt_on_fb_grp,   SONY_STR_ON,  STR_SYN_FB_GRP_G,    SONY_ICON_ON,  SONY_STAT_ON,  0u)
DECL_OPT_REC(g_opt_off_fb_grp,  SONY_STR_OFF, STR_SYN_FB_GRP_G,    SONY_ICON_OFF, SONY_STAT_OFF, 1u)
DECL_OPT_REC(g_opt_on_fb_hud,   SONY_STR_ON,  STR_SYN_FB_HUD_G,    SONY_ICON_ON,  SONY_STAT_ON,  0u)
DECL_OPT_REC(g_opt_off_fb_hud,  SONY_STR_OFF, STR_SYN_FB_HUD_G,    SONY_ICON_OFF, SONY_STAT_OFF, 1u)
DECL_OPT_REC(g_opt_on_liro,     SONY_STR_ON,  STR_SYN_LIRO_MENU_G, SONY_ICON_ON,  SONY_STAT_ON,  0u)
DECL_OPT_REC(g_opt_off_liro,    SONY_STR_OFF, STR_SYN_LIRO_MENU_G, SONY_ICON_OFF, SONY_STAT_OFF, 1u)
DECL_OPT_REC(g_opt_on_vid_en,   SONY_STR_ON,  STR_SYN_VID_EN_G,    SONY_ICON_ON,  SONY_STAT_ON,  0u)
DECL_OPT_REC(g_opt_off_vid_en,  SONY_STR_OFF, STR_SYN_VID_EN_G,    SONY_ICON_OFF, SONY_STAT_OFF, 1u)
DECL_OPT_REC(g_opt_on_perf,     SONY_STR_ON,  STR_SYN_PERF_G,       SONY_ICON_ON,  SONY_STAT_ON,  0u)
DECL_OPT_REC(g_opt_off_perf,    SONY_STR_OFF, STR_SYN_PERF_G,       SONY_ICON_OFF, SONY_STAT_OFF, 1u)
DECL_OPT_REC(g_opt_on_lut_s1,   SONY_STR_ON,  STR_SYN_LUTVIEW_S1_G, SONY_ICON_ON,  SONY_STAT_ON,  0u)
DECL_OPT_REC(g_opt_off_lut_s1,  SONY_STR_OFF, STR_SYN_LUTVIEW_S1_G, SONY_ICON_OFF, SONY_STAT_OFF, 1u)
DECL_OPT_REC(g_opt_on_dcal_s1,  SONY_STR_ON,  STR_SYN_DCAL_S1_G,    SONY_ICON_ON,  SONY_STAT_ON,  0u)
DECL_OPT_REC(g_opt_off_dcal_s1, SONY_STR_OFF, STR_SYN_DCAL_S1_G,    SONY_ICON_OFF, SONY_STAT_OFF, 1u)
DECL_OPT_REC(g_opt_on_staple,   SONY_STR_ON,  STR_SYN_STAPLE_G,     SONY_ICON_ON,  SONY_STAT_ON,  0u)
DECL_OPT_REC(g_opt_off_staple,  SONY_STR_OFF, STR_SYN_STAPLE_G,     SONY_ICON_OFF, SONY_STAT_OFF, 1u)
DECL_OPT_REC(g_opt_on_cfg_auto, SONY_STR_ON,  STR_SYN_CFG_AUTO_G,   SONY_ICON_ON,  SONY_STAT_ON,  0u)
DECL_OPT_REC(g_opt_off_cfg_auto,SONY_STR_OFF, STR_SYN_CFG_AUTO_G,   SONY_ICON_OFF, SONY_STAT_OFF, 1u)
DECL_OPT_REC(g_opt_on_rlcd60,   SONY_STR_ON,  STR_SYN_RLCD60_G,     SONY_ICON_ON,  SONY_STAT_ON,  0u)
DECL_OPT_REC(g_opt_off_rlcd60,  SONY_STR_OFF, STR_SYN_RLCD60_G,     SONY_ICON_OFF, SONY_STAT_OFF, 1u)
DECL_OPT_REC(g_opt_on_rec_frame,  SONY_STR_ON,  STR_SYN_REC_FRAME_G, SONY_ICON_ON,  SONY_STAT_ON,  0u)
DECL_OPT_REC(g_opt_off_rec_frame, SONY_STR_OFF, STR_SYN_REC_FRAME_G, SONY_ICON_OFF, SONY_STAT_OFF, 1u)

/* Focus bracket direction options (0=Near->Far, 1=Far->Near) */
DECL_OPT_REC(g_opt_fb_dir_far,  STR_SYN_FB_DIR_FAR,  STR_SYN_FB_DIR_G, 0u, 0u, 0u)
DECL_OPT_REC(g_opt_fb_dir_near, STR_SYN_FB_DIR_NEAR, STR_SYN_FB_DIR_G, 0u, 0u, 1u)
DECL_OPT_REC(g_opt_fb_dir_around, STR_SYN_FB_DIR_AROUND, STR_SYN_FB_DIR_G, 0u, 0u, 2u)

/* Playback focus reticle style options (0=Off, 1=Small, 2=Large) */
DECL_OPT_REC(g_opt_pb_m0, STR_SYN_SFX_MODE_OFF, STR_SYN_PB_FOCUS_G, 0u, 0u, 0u)
DECL_OPT_REC(g_opt_pb_m1, STR_SYN_PB_SMALL,     STR_SYN_PB_FOCUS_G, 0u, 0u, 1u)
DECL_OPT_REC(g_opt_pb_m2, STR_SYN_PB_LARGE,     STR_SYN_PB_FOCUS_G, 0u, 0u, 2u)

/* Playback scopes options (0=Off, 1=Luma, 2=Parade, 3=Wave+Vec, 4=FalseColor) */
DECL_OPT_REC(g_opt_pbwave_m0, STR_SYN_SFX_MODE_OFF,      STR_SYN_PBWAVE_G, 0u, 0u, 0u)
DECL_OPT_REC(g_opt_pbwave_m1, STR_SYN_PBWAVE_LUMA,       STR_SYN_PBWAVE_G, 0u, 0u, 1u)
DECL_OPT_REC(g_opt_pbwave_m2, STR_SYN_PBWAVE_PARADE,     STR_SYN_PBWAVE_G, 0u, 0u, 2u)
DECL_OPT_REC(g_opt_pbwave_m3, STR_SYN_PBWAVE_WAVEVEC,    STR_SYN_PBWAVE_G, 0u, 0u, 3u)
DECL_OPT_REC(g_opt_pbwave_m4, STR_SYN_PBWAVE_FALSECOLOR, STR_SYN_PBWAVE_G, 0u, 0u, 4u)

/* Live-View scopes options (0=Off, 1=Luma, 2=Parade, 3=Wave+Vec, 4=FalseColor) */
DECL_OPT_REC(g_opt_lvwave_m0, STR_SYN_SFX_MODE_OFF,      STR_SYN_LVWAVE_G, 0u, 0u, 0u)
DECL_OPT_REC(g_opt_lvwave_m1, STR_SYN_LVWAVE_LUMA,       STR_SYN_LVWAVE_G, 0u, 0u, 1u)
DECL_OPT_REC(g_opt_lvwave_m2, STR_SYN_LVWAVE_PARADE,     STR_SYN_LVWAVE_G, 0u, 0u, 2u)
DECL_OPT_REC(g_opt_lvwave_m3, STR_SYN_LVWAVE_WAVEVEC,    STR_SYN_LVWAVE_G, 0u, 0u, 3u)
DECL_OPT_REC(g_opt_lvwave_m4, STR_SYN_LVWAVE_FALSECOLOR, STR_SYN_LVWAVE_G, 0u, 0u, 4u)

/* Live-view framing mask options (0=Off, 1=4:3, 2=1:1, 3=2.35:1) */
DECL_OPT_REC(g_opt_mask_m0, STR_SYN_SFX_MODE_OFF, STR_SYN_MASK_G, 0u, 0u, 0u)
DECL_OPT_REC(g_opt_mask_m1, STR_SYN_MASK_43,      STR_SYN_MASK_G, 0u, 0u, 1u)
DECL_OPT_REC(g_opt_mask_m2, STR_SYN_MASK_11,      STR_SYN_MASK_G, 0u, 0u, 2u)
DECL_OPT_REC(g_opt_mask_m3, STR_SYN_MASK_235,     STR_SYN_MASK_G, 0u, 0u, 3u)

/* Live-view framing mask display style options (0=Semi, 1=Solid, 2=Line) */
DECL_OPT_REC(g_opt_mstyle_m0, STR_SYN_MASK_STYLE_SEMI,  STR_SYN_MASK_STYLE_G, 0u, 0u, 0u)
DECL_OPT_REC(g_opt_mstyle_m1, STR_SYN_MASK_STYLE_SOLID, STR_SYN_MASK_STYLE_G, 0u, 0u, 1u)
DECL_OPT_REC(g_opt_mstyle_m2, STR_SYN_MASK_STYLE_LINE,  STR_SYN_MASK_STYLE_G, 0u, 0u, 2u)

/* Shutter SFX mode options (0=Off, 1=Mech, 2=EShut, 3=Both) */
DECL_OPT_REC(g_opt_sfx_m0, STR_SYN_SFX_MODE_OFF,   STR_SYN_SFX_EN_G, 0u, 0u, A7R3_SFX_MODE_OFF)
DECL_OPT_REC(g_opt_sfx_m1, STR_SYN_SFX_MODE_MECH,  STR_SYN_SFX_EN_G, 0u, 0u, A7R3_SFX_MODE_MECH)
DECL_OPT_REC(g_opt_sfx_m2, STR_SYN_SFX_MODE_ESHUT, STR_SYN_SFX_EN_G, 0u, 0u, A7R3_SFX_MODE_ESHUT)
DECL_OPT_REC(g_opt_sfx_m3, STR_SYN_SFX_MODE_BOTH,  STR_SYN_SFX_EN_G, 0u, 0u, A7R3_SFX_MODE_BOTH)

/* SD scan completion options (2 children required for ViewSettingMenu Level-2 popup) */
DECL_OPT_REC(g_opt_scan_done,     STR_SYN_SFX_SCAN_DONE, STR_SYN_SFX_SCAN_G, 0u, 0u, 0u)
DECL_OPT_REC(g_opt_scan_ok,       STR_SYN_SFX_SCAN_OK,   STR_SYN_SFX_SCAN_G, 0u, 0u, 1u)
DECL_OPT_REC(g_opt_lut_scan_done, STR_SYN_LUT_SCAN_DONE, STR_SYN_LUT_SCAN_G, 0u, 0u, 0u)
DECL_OPT_REC(g_opt_lut_scan_ok,   STR_SYN_LUT_SCAN_OK,   STR_SYN_LUT_SCAN_G, 0u, 0u, 1u)

/* Volume options (0=Low, 1=Mid, 2=High) */
DECL_OPT_REC(g_opt_vol0, STR_SYN_VOL_LOW,  STR_SYN_SFX_VOL_G, 0u, 0u, 0u)
DECL_OPT_REC(g_opt_vol1, STR_SYN_VOL_MID,  STR_SYN_SFX_VOL_G, 0u, 0u, 1u)
DECL_OPT_REC(g_opt_vol2, STR_SYN_VOL_HIGH, STR_SYN_SFX_VOL_G, 0u, 0u, 2u)

/* Sound track dynamic option table (0..16) */
static struct cmn_setting_prop_rec g_sfx_opt_recs[A7R3_SFX_MAX_TOTAL][8];
static struct cmn_setting_props g_sfx_opt_props[A7R3_SFX_MAX_TOTAL];
static struct cmn_setting_node g_sfx_opt_nodes[A7R3_SFX_MAX_TOTAL];
static void *g_sfx_opt_ptrs[A7R3_SFX_MAX_TOTAL];

/* LUT Page 3 dynamic option tables */
static struct cmn_setting_prop_rec g_lut_opt_recs[A7R3_LUT_MAX_TOTAL][8];
static struct cmn_setting_props g_lut_opt_props[A7R3_LUT_MAX_TOTAL];
static struct cmn_setting_node g_lut_opt_nodes[A7R3_LUT_MAX_TOTAL];
static void *g_lut_opt_ptrs[A7R3_LUT_MAX_TOTAL];

static struct cmn_setting_prop_rec g_lut_str_recs[20][8];
static struct cmn_setting_props g_lut_str_props[20];
static struct cmn_setting_node g_lut_str_nodes[20];
static void *g_lut_str_ptrs[20];

static struct cmn_setting_prop_rec g_lut_con_recs[7][8];
static struct cmn_setting_props g_lut_con_props[7];
static struct cmn_setting_node g_lut_con_nodes[7];
static void *g_lut_con_ptrs[7];

static struct cmn_setting_prop_rec g_lut_sat_recs[7][8];
static struct cmn_setting_props g_lut_sat_props[7];
static struct cmn_setting_node g_lut_sat_nodes[7];
static void *g_lut_sat_ptrs[7];

static struct cmn_setting_prop_rec g_lut_fade_recs[10][8];
static struct cmn_setting_props g_lut_fade_props[10];
static struct cmn_setting_node g_lut_fade_nodes[10];
static void *g_lut_fade_ptrs[10];

static struct cmn_setting_prop_rec g_lut_hl_recs[7][8];
static struct cmn_setting_props g_lut_hl_props[7];
static struct cmn_setting_node g_lut_hl_nodes[7];
static void *g_lut_hl_ptrs[7];

static struct cmn_setting_prop_rec g_lut_sh_recs[7][8];
static struct cmn_setting_props g_lut_sh_props[7];
static struct cmn_setting_node g_lut_sh_nodes[7];
static void *g_lut_sh_ptrs[7];

static struct cmn_setting_prop_rec g_lut_pack_recs[A7R3_LUT_MAX_PACKS][8];
static struct cmn_setting_props g_lut_pack_props[A7R3_LUT_MAX_PACKS];
static struct cmn_setting_node g_lut_pack_nodes[A7R3_LUT_MAX_PACKS];
static void *g_lut_pack_ptrs[A7R3_LUT_MAX_PACKS];

/* 5GHz Wi-Fi multi-channel options (0..5) */
static struct cmn_setting_prop_rec g_wifi5g_opt_recs[A7R3_WIFI5G_MODE_COUNT][8];
static struct cmn_setting_props g_wifi5g_opt_props[A7R3_WIFI5G_MODE_COUNT];
static struct cmn_setting_node g_wifi5g_opt_nodes[A7R3_WIFI5G_MODE_COUNT];
static void *g_wifi5g_opt_ptrs[A7R3_WIFI5G_MODE_COUNT];

/* Focus Bracketing sub-menu dynamic option tables */
static struct cmn_setting_prop_rec g_fb_shots_opt_recs[A7R3_FB_SHOTS_COUNT][8];
static struct cmn_setting_props g_fb_shots_opt_props[A7R3_FB_SHOTS_COUNT];
static struct cmn_setting_node g_fb_shots_opt_nodes[A7R3_FB_SHOTS_COUNT];
static void *g_fb_shots_ptrs[A7R3_FB_SHOTS_COUNT];

static struct cmn_setting_prop_rec g_fb_step_opt_recs[A7R3_FB_STEP_COUNT][8];
static struct cmn_setting_props g_fb_step_opt_props[A7R3_FB_STEP_COUNT];
static struct cmn_setting_node g_fb_step_opt_nodes[A7R3_FB_STEP_COUNT];
static void *g_fb_step_ptrs[A7R3_FB_STEP_COUNT];

static struct cmn_setting_node g_fb_dir_nodes[3];
static void *g_fb_dir_ptrs[3] = { &g_fb_dir_nodes[0], &g_fb_dir_nodes[1], &g_fb_dir_nodes[2] };

/* Video enhancement sub-menu dynamic option tables */
static struct cmn_setting_prop_rec g_vid_os_opt_recs[A7R3_VID_OS_OPT_COUNT][8];
static struct cmn_setting_props g_vid_os_opt_props[A7R3_VID_OS_OPT_COUNT];
static struct cmn_setting_node g_vid_os_opt_nodes[A7R3_VID_OS_OPT_COUNT];
static void *g_vid_os_ptrs[A7R3_VID_OS_OPT_COUNT];

static struct cmn_setting_prop_rec g_vid_gop_opt_recs[A7R3_VID_GOP_OPT_COUNT][8];
static struct cmn_setting_props g_vid_gop_opt_props[A7R3_VID_GOP_OPT_COUNT];
static struct cmn_setting_node g_vid_gop_opt_nodes[A7R3_VID_GOP_OPT_COUNT];
static void *g_vid_gop_ptrs[A7R3_VID_GOP_OPT_COUNT];

static struct cmn_setting_prop_rec g_vid_tier_opt_recs[A7R3_VID_TIER_OPT_COUNT][8];
static struct cmn_setting_props g_vid_tier_opt_props[A7R3_VID_TIER_OPT_COUNT];
static struct cmn_setting_node g_vid_tier_opt_nodes[A7R3_VID_TIER_OPT_COUNT];
static void *g_vid_tier_ptrs[A7R3_VID_TIER_OPT_COUNT];

static struct cmn_setting_prop_rec g_vid_codec_opt_recs[A7R3_VID_CODEC_OPT_COUNT][8];
static struct cmn_setting_props g_vid_codec_opt_props[A7R3_VID_CODEC_OPT_COUNT];
static struct cmn_setting_node g_vid_codec_opt_nodes[A7R3_VID_CODEC_OPT_COUNT];
static void *g_vid_codec_ptrs[A7R3_VID_CODEC_OPT_COUNT];

static struct cmn_setting_prop_rec g_vid_nr_opt_recs[A7R3_VID_NR_OPT_COUNT][8];
static struct cmn_setting_props g_vid_nr_opt_props[A7R3_VID_NR_OPT_COUNT];
static struct cmn_setting_node g_vid_nr_opt_nodes[A7R3_VID_NR_OPT_COUNT];
static void *g_vid_nr_ptrs[A7R3_VID_NR_OPT_COUNT];

static struct cmn_setting_prop_rec g_vid_dcv_opt_recs[A7R3_VID_DCV_OPT_COUNT][8];
static struct cmn_setting_props g_vid_dcv_opt_props[A7R3_VID_DCV_OPT_COUNT];
static struct cmn_setting_node g_vid_dcv_opt_nodes[A7R3_VID_DCV_OPT_COUNT];
static void *g_vid_dcv_ptrs[A7R3_VID_DCV_OPT_COUNT];

static struct cmn_setting_prop_rec g_vid_chroma_opt_recs[A7R3_VID_CHROMA_OPT_COUNT][8];
static struct cmn_setting_props g_vid_chroma_opt_props[A7R3_VID_CHROMA_OPT_COUNT];
static struct cmn_setting_node g_vid_chroma_opt_nodes[A7R3_VID_CHROMA_OPT_COUNT];
static void *g_vid_chroma_ptrs[A7R3_VID_CHROMA_OPT_COUNT];

/* DisplayCal preset options (0..5) and 7 manual slider options (0..20 -> -10..+10) */
static struct cmn_setting_prop_rec g_dcal_opt_recs[A7R3_DCAL_PRESET_COUNT][8];
static struct cmn_setting_props g_dcal_opt_props[A7R3_DCAL_PRESET_COUNT];
static struct cmn_setting_node g_dcal_opt_nodes[A7R3_DCAL_PRESET_COUNT];
static void *g_dcal_opt_ptrs[A7R3_DCAL_PRESET_COUNT];

static struct cmn_setting_prop_rec g_dcal_lvl_opt_recs[A7R3_DCAL_PARAM_COUNT][A7R3_DCAL_SLIDER_STEPS][8];
static struct cmn_setting_props g_dcal_lvl_opt_props[A7R3_DCAL_PARAM_COUNT][A7R3_DCAL_SLIDER_STEPS];
static struct cmn_setting_node g_dcal_lvl_opt_nodes[A7R3_DCAL_PARAM_COUNT][A7R3_DCAL_SLIDER_STEPS];
static void *g_dcal_lvl_opt_ptrs[A7R3_DCAL_PARAM_COUNT][A7R3_DCAL_SLIDER_STEPS];

/* Live-view LUT & DisplayCal shortcut options (0..6) and sidebar position (0..1) */
static struct cmn_setting_prop_rec g_lutview_key_recs[A7R3_LUTVIEW_SHORTCUT_COUNT][8];
static struct cmn_setting_props g_lutview_key_props[A7R3_LUTVIEW_SHORTCUT_COUNT];
static struct cmn_setting_node g_lutview_key_nodes[A7R3_LUTVIEW_SHORTCUT_COUNT];
static void *g_lutview_key_ptrs[A7R3_LUTVIEW_SHORTCUT_COUNT];

static struct cmn_setting_prop_rec g_lutview_side_recs[A7R3_LUTVIEW_SIDE_COUNT][8];
static struct cmn_setting_props g_lutview_side_props[A7R3_LUTVIEW_SIDE_COUNT];
static struct cmn_setting_node g_lutview_side_nodes[A7R3_LUTVIEW_SIDE_COUNT];
static void *g_lutview_side_ptrs[A7R3_LUTVIEW_SIDE_COUNT];

/* Focus-bracket sidebar shortcut options (0=Off,1=Fn,2=MENU,3..6=C1..C4) */
static struct cmn_setting_prop_rec g_fb_keyopt_recs[A7R3_FBVIEW_SHORTCUT_COUNT][8];
static struct cmn_setting_props g_fb_keyopt_props[A7R3_FBVIEW_SHORTCUT_COUNT];
static struct cmn_setting_node g_fb_keyopt_nodes[A7R3_FBVIEW_SHORTCUT_COUNT];
static void *g_fb_keyopt_ptrs[A7R3_FBVIEW_SHORTCUT_COUNT];

/* Circular quick-menu shortcut options (0=Off,1=Fn,2=MENU,3..6=C1..C4) */
static struct cmn_setting_prop_rec g_radial_key_recs[A7R3_RADIAL_SHORTCUT_COUNT][8];
static struct cmn_setting_props g_radial_key_props[A7R3_RADIAL_SHORTCUT_COUNT];
static struct cmn_setting_node g_radial_key_nodes[A7R3_RADIAL_SHORTCUT_COUNT];
static void *g_radial_key_ptrs[A7R3_RADIAL_SHORTCUT_COUNT];

static struct cmn_setting_prop_rec g_lut_mode_recs[A7R3_LUT_MODE_COUNT][8];
static struct cmn_setting_props g_lut_mode_props[A7R3_LUT_MODE_COUNT];
static struct cmn_setting_node g_lut_mode_nodes[A7R3_LUT_MODE_COUNT];
static void *g_lut_mode_ptrs[A7R3_LUT_MODE_COUNT];

static struct cmn_setting_prop_rec g_dcal_key_opt_recs[A7R3_DCAL_SHORTCUT_COUNT][8];
static struct cmn_setting_props g_dcal_key_opt_props[A7R3_DCAL_SHORTCUT_COUNT];
static struct cmn_setting_node g_dcal_key_nodes[A7R3_DCAL_SHORTCUT_COUNT];
static void *g_dcal_key_ptrs[A7R3_DCAL_SHORTCUT_COUNT];

static struct cmn_setting_prop_rec g_dcal_side_opt_recs[A7R3_DCAL_SIDE_COUNT][8];
static struct cmn_setting_props g_dcal_side_opt_props[A7R3_DCAL_SIDE_COUNT];
static struct cmn_setting_node g_dcal_side_nodes[A7R3_DCAL_SIDE_COUNT];
static void *g_dcal_side_ptrs[A7R3_DCAL_SIDE_COUNT];

static struct cmn_setting_prop_rec g_ev_hold_opt_recs[A7R3_EV_HOLD_COUNT][8];
static struct cmn_setting_props g_ev_hold_opt_props[A7R3_EV_HOLD_COUNT];
static struct cmn_setting_node g_ev_hold_opt_nodes[A7R3_EV_HOLD_COUNT];
static void *g_ev_hold_opt_ptrs[A7R3_EV_HOLD_COUNT];

static struct cmn_setting_node g_opt_nodes_onoff[34];
static void *g_ev_opt_ptrs[2]         = { &g_opt_nodes_onoff[0],  &g_opt_nodes_onoff[1] };
static void *g_dh_opt_ptrs[2]         = { &g_opt_nodes_onoff[2],  &g_opt_nodes_onoff[3] };
static void *g_tch_opt_ptrs[2]        = { &g_opt_nodes_onoff[4],  &g_opt_nodes_onoff[5] };
static void *g_bulb14_opt_ptrs[2]     = { &g_opt_nodes_onoff[6],  &g_opt_nodes_onoff[7] };
static void *g_aspect43_opt_ptrs[2]   = { &g_opt_nodes_onoff[8],  &g_opt_nodes_onoff[9] };
static void *g_fb_ret_opt_ptrs[2]     = { &g_opt_nodes_onoff[10], &g_opt_nodes_onoff[11] };
static void *g_fb_grp_opt_ptrs[2]     = { &g_opt_nodes_onoff[12], &g_opt_nodes_onoff[13] };
static void *g_fb_hud_opt_ptrs[2]     = { &g_opt_nodes_onoff[30], &g_opt_nodes_onoff[31] };
static void *g_liro_opt_ptrs[2]       = { &g_opt_nodes_onoff[32], &g_opt_nodes_onoff[33] };
static void *g_vid_en_opt_ptrs[2]     = { &g_opt_nodes_onoff[14], &g_opt_nodes_onoff[15] };
static void *g_perf_opt_ptrs[2]       = { &g_opt_nodes_onoff[16], &g_opt_nodes_onoff[17] };
static void *g_lutview_s1_opt_ptrs[2] = { &g_opt_nodes_onoff[18], &g_opt_nodes_onoff[19] };
static void *g_dcal_s1_opt_ptrs[2]    = { &g_opt_nodes_onoff[20], &g_opt_nodes_onoff[21] };
static void *g_staple_opt_ptrs[2]     = { &g_opt_nodes_onoff[22], &g_opt_nodes_onoff[23] };
static void *g_cfg_auto_opt_ptrs[2]   = { &g_opt_nodes_onoff[24], &g_opt_nodes_onoff[25] };
static void *g_rlcd60_opt_ptrs[2]     = { &g_opt_nodes_onoff[26], &g_opt_nodes_onoff[27] };
static void *g_rec_frame_opt_ptrs[2]  = { &g_opt_nodes_onoff[28], &g_opt_nodes_onoff[29] };

static struct cmn_setting_node g_pbwave_mode_nodes[A7R3_PB_WAVE_MODE_COUNT];
static void *g_pbwave_mode_ptrs[A7R3_PB_WAVE_MODE_COUNT] = {
    &g_pbwave_mode_nodes[0], &g_pbwave_mode_nodes[1], &g_pbwave_mode_nodes[2],
    &g_pbwave_mode_nodes[3], &g_pbwave_mode_nodes[4]
};
static struct cmn_setting_node g_lvwave_mode_nodes[A7R3_LV_WAVE_MODE_COUNT];
static void *g_lvwave_mode_ptrs[A7R3_LV_WAVE_MODE_COUNT] = {
    &g_lvwave_mode_nodes[0], &g_lvwave_mode_nodes[1], &g_lvwave_mode_nodes[2],
    &g_lvwave_mode_nodes[3], &g_lvwave_mode_nodes[4]
};
static struct cmn_setting_node g_pb_mode_nodes[3];
static void *g_pb_mode_ptrs[3]   = {
    &g_pb_mode_nodes[0], &g_pb_mode_nodes[1], &g_pb_mode_nodes[2]
};

static struct cmn_setting_node g_mask_mode_nodes[4];
static void *g_mask_mode_ptrs[4] = {
    &g_mask_mode_nodes[0], &g_mask_mode_nodes[1],
    &g_mask_mode_nodes[2], &g_mask_mode_nodes[3]
};

static struct cmn_setting_node g_mstyle_nodes[3];
static void *g_mstyle_ptrs[3] = {
    &g_mstyle_nodes[0], &g_mstyle_nodes[1], &g_mstyle_nodes[2]
};

static struct cmn_setting_node g_sfx_mode_nodes[4];
static void *g_sfx_mode_ptrs[4]  = {
    &g_sfx_mode_nodes[0], &g_sfx_mode_nodes[1],
    &g_sfx_mode_nodes[2], &g_sfx_mode_nodes[3]
};

static struct cmn_setting_node g_scan_opt_nodes[2];
static void *g_scan_opt_ptrs[2] = { &g_scan_opt_nodes[0], &g_scan_opt_nodes[1] };

static struct cmn_setting_node g_lut_scan_opt_nodes[2];
static void *g_lut_scan_opt_ptrs[2] = { &g_lut_scan_opt_nodes[0], &g_lut_scan_opt_nodes[1] };

static struct cmn_setting_node g_vol_nodes[3];
static void *g_vol_ptrs[3] = { &g_vol_nodes[0], &g_vol_nodes[1], &g_vol_nodes[2] };

static struct cmn_setting_node g_p1_nodes[6];
static void *g_p1_ptrs[6] = {
    &g_p1_nodes[0], &g_p1_nodes[1], &g_p1_nodes[2],
    &g_p1_nodes[3], &g_p1_nodes[4], &g_p1_nodes[5]
};

static struct cmn_setting_node g_p2_nodes[6];
static void *g_p2_ptrs[6] = {
    &g_p2_nodes[0], &g_p2_nodes[1], &g_p2_nodes[2],
    &g_p2_nodes[3], &g_p2_nodes[4], &g_p2_nodes[5]
};

static struct cmn_setting_node g_p3_nodes[6];
static void *g_p3_ptrs[6] = {
    &g_p3_nodes[0], &g_p3_nodes[1], &g_p3_nodes[2],
    &g_p3_nodes[3], &g_p3_nodes[4], &g_p3_nodes[5]
};

static struct cmn_setting_prop_rec g_lexp_opt_recs[A7R3_LEXP_PRESET_COUNT][8];
static struct cmn_setting_props g_lexp_opt_props[A7R3_LEXP_PRESET_COUNT];
static struct cmn_setting_node g_lexp_opt_nodes[A7R3_LEXP_PRESET_COUNT];
static void *g_lexp_opt_ptrs[A7R3_LEXP_PRESET_COUNT];

static struct cmn_setting_prop_rec g_dexp_en_opt_recs[2][8];
static struct cmn_setting_props    g_dexp_en_opt_props[2];
static struct cmn_setting_node     g_dexp_en_nodes[2];
static void *g_dexp_en_ptrs[2];

static struct cmn_setting_prop_rec g_dexp_blend_opt_recs[A7R3_DEXP_BLEND_COUNT][8];
static struct cmn_setting_props    g_dexp_blend_opt_props[A7R3_DEXP_BLEND_COUNT];
static struct cmn_setting_node     g_dexp_blend_nodes[A7R3_DEXP_BLEND_COUNT];
static void *g_dexp_blend_ptrs[A7R3_DEXP_BLEND_COUNT];

static struct cmn_setting_prop_rec g_dexp_ghost_opt_recs[A7R3_DEXP_GHOST_COUNT][8];
static struct cmn_setting_props    g_dexp_ghost_opt_props[A7R3_DEXP_GHOST_COUNT];
static struct cmn_setting_node     g_dexp_ghost_nodes[A7R3_DEXP_GHOST_COUNT];
static void *g_dexp_ghost_ptrs[A7R3_DEXP_GHOST_COUNT];

static struct cmn_setting_prop_rec g_dexp_qual_opt_recs[A7R3_DEXP_QUAL_COUNT][8];
static struct cmn_setting_props    g_dexp_qual_opt_props[A7R3_DEXP_QUAL_COUNT];
static struct cmn_setting_node     g_dexp_qual_nodes[A7R3_DEXP_QUAL_COUNT];
static void *g_dexp_qual_ptrs[A7R3_DEXP_QUAL_COUNT];

static struct cmn_setting_prop_rec g_dexp_hk_opt_recs[A7R3_DEXP_HKEY_COUNT][8];
static struct cmn_setting_props    g_dexp_hk_opt_props[A7R3_DEXP_HKEY_COUNT];
static struct cmn_setting_node     g_dexp_hk_nodes[A7R3_DEXP_HKEY_COUNT];
static void *g_dexp_hk_ptrs[A7R3_DEXP_HKEY_COUNT];

static struct cmn_setting_node g_sub_dexp_nodes[7];
static void *g_sub_dexp_ptrs[7] = {
    &g_sub_dexp_nodes[0], &g_sub_dexp_nodes[1], &g_sub_dexp_nodes[2],
    &g_sub_dexp_nodes[3], &g_sub_dexp_nodes[4], &g_sub_dexp_nodes[5],
    &g_sub_dexp_nodes[6]
};
static struct cmn_setting_node g_sub_dexp_page;
static void *g_sub_dexp_page_ptrs[1] = { &g_sub_dexp_page };

/* 插灯曝光模拟独立第 5 页：第 4 页保持 6 项 */
static struct cmn_setting_node g_p5_nodes[1];
static void *g_p5_ptrs[1] = { &g_p5_nodes[0] };

static struct cmn_setting_node g_p4_nodes[6];
static void *g_p4_ptrs[6] = {
    &g_p4_nodes[0], &g_p4_nodes[1], &g_p4_nodes[2],
    &g_p4_nodes[3], &g_p4_nodes[4], &g_p4_nodes[5]
};

/* 相册显示增强二级菜单：相册焦点 + 波形图 */
static struct cmn_setting_node g_sub_pbe_nodes[2];
static void *g_sub_pbe_ptrs[2] = { &g_sub_pbe_nodes[0], &g_sub_pbe_nodes[1] };
static struct cmn_setting_node g_sub_pbe_page;
static void *g_sub_pbe_page_ptrs[1] = { &g_sub_pbe_page };

/* 曝光补偿波轮二级菜单：屏蔽物理波轮 + 长按按键+波轮调EV */
static struct cmn_setting_node g_sub_ev_nodes[2];
static void *g_sub_ev_ptrs[2] = { &g_sub_ev_nodes[0], &g_sub_ev_nodes[1] };
static struct cmn_setting_node g_sub_ev_page;
static void *g_sub_ev_page_ptrs[1] = { &g_sub_ev_page };

static struct cmn_setting_node g_sub_vid_p1_nodes[5];
static void *g_sub_vid_p1_ptrs[5] = {
    &g_sub_vid_p1_nodes[0], &g_sub_vid_p1_nodes[1],
    &g_sub_vid_p1_nodes[2], &g_sub_vid_p1_nodes[3], &g_sub_vid_p1_nodes[4]
};
static struct cmn_setting_node g_sub_vid_p2_nodes[4];
static void *g_sub_vid_p2_ptrs[4] = {
    &g_sub_vid_p2_nodes[0], &g_sub_vid_p2_nodes[1],
    &g_sub_vid_p2_nodes[2], &g_sub_vid_p2_nodes[3]
};
static struct cmn_setting_node g_sub_vid_pages[2];
static void *g_sub_vid_page_ptrs[2] = { &g_sub_vid_pages[0], &g_sub_vid_pages[1] };

static struct cmn_setting_node g_sub_lut_p1_nodes[5];
static void *g_sub_lut_p1_ptrs[5] = {
    &g_sub_lut_p1_nodes[0], &g_sub_lut_p1_nodes[1],
    &g_sub_lut_p1_nodes[2], &g_sub_lut_p1_nodes[3],
    &g_sub_lut_p1_nodes[4]
};
static struct cmn_setting_node g_sub_lut_p2_nodes[6];
static void *g_sub_lut_p2_ptrs[6] = {
    &g_sub_lut_p2_nodes[0], &g_sub_lut_p2_nodes[1], &g_sub_lut_p2_nodes[2],
    &g_sub_lut_p2_nodes[3], &g_sub_lut_p2_nodes[4], &g_sub_lut_p2_nodes[5]
};
static struct cmn_setting_node g_sub_lut_p3_nodes[3];
static void *g_sub_lut_p3_ptrs[3] = {
    &g_sub_lut_p3_nodes[0], &g_sub_lut_p3_nodes[1], &g_sub_lut_p3_nodes[2]
};
static struct cmn_setting_node g_sub_lut_pages[3];
static void *g_sub_lut_page_ptrs[3] = {
    &g_sub_lut_pages[0], &g_sub_lut_pages[1], &g_sub_lut_pages[2]
};

static struct cmn_setting_node g_sub_sfx_nodes[5];
static void *g_sub_sfx_ptrs[5] = {
    &g_sub_sfx_nodes[0], &g_sub_sfx_nodes[1], &g_sub_sfx_nodes[2],
    &g_sub_sfx_nodes[3], &g_sub_sfx_nodes[4]
};
static struct cmn_setting_node g_sub_sfx_page;
static void *g_sub_sfx_page_ptrs[1] = { &g_sub_sfx_page };

static struct cmn_setting_node g_sub_fb_p1_nodes[6];
static void *g_sub_fb_p1_ptrs[6] = {
    &g_sub_fb_p1_nodes[0], &g_sub_fb_p1_nodes[1], &g_sub_fb_p1_nodes[2],
    &g_sub_fb_p1_nodes[3], &g_sub_fb_p1_nodes[4], &g_sub_fb_p1_nodes[5]
};
static struct cmn_setting_node g_sub_fb_p2_nodes[3];
static void *g_sub_fb_p2_ptrs[3] = {
    &g_sub_fb_p2_nodes[0], &g_sub_fb_p2_nodes[1], &g_sub_fb_p2_nodes[2]
};
static struct cmn_setting_node g_sub_fb_pages[2];
static void *g_sub_fb_page_ptrs[2] = { &g_sub_fb_pages[0], &g_sub_fb_pages[1] };

static struct cmn_setting_node g_sub_dcal_p1_nodes[5];
static void *g_sub_dcal_p1_ptrs[5] = {
    &g_sub_dcal_p1_nodes[0], &g_sub_dcal_p1_nodes[1], &g_sub_dcal_p1_nodes[2],
    &g_sub_dcal_p1_nodes[3], &g_sub_dcal_p1_nodes[4]
};
static struct cmn_setting_node g_sub_dcal_p2_nodes[4];
static void *g_sub_dcal_p2_ptrs[4] = {
    &g_sub_dcal_p2_nodes[0], &g_sub_dcal_p2_nodes[1],
    &g_sub_dcal_p2_nodes[2], &g_sub_dcal_p2_nodes[3]
};
static struct cmn_setting_node g_sub_dcal_p3_nodes[5];
static void *g_sub_dcal_p3_ptrs[5] = {
    &g_sub_dcal_p3_nodes[0], &g_sub_dcal_p3_nodes[1], &g_sub_dcal_p3_nodes[2],
    &g_sub_dcal_p3_nodes[3], &g_sub_dcal_p3_nodes[4]
};
static struct cmn_setting_node g_sub_dcal_pages[3];
static void *g_sub_dcal_page_ptrs[3] = {
    &g_sub_dcal_pages[0], &g_sub_dcal_pages[1], &g_sub_dcal_pages[2]
};

#define NODE_LUT_SEL   (&g_sub_lut_p1_nodes[0])
#define NODE_LUT_PACK  (&g_sub_lut_p1_nodes[1])
#define NODE_LUT_SCAN  (&g_sub_lut_p1_nodes[2])
#define NODE_SFX_SEL   (&g_sub_sfx_nodes[1])
#define NODE_SFX_SCAN  (&g_sub_sfx_nodes[4])

static struct cmn_setting_node g_page_nodes[5];
static void *g_tab7_page_ptrs[5] = {
    &g_page_nodes[0], &g_page_nodes[1], &g_page_nodes[2], &g_page_nodes[3],
    &g_page_nodes[4]
};

static struct cmn_setting_node g_tab7_node;

static void zero_node(struct cmn_setting_node *n, unsigned vptr,
                      void **children, int count,
                      const struct cmn_setting_props *props)
{
    n->vptr = vptr;
    n->children = children;
    n->count = count;
    n->properties = props;
    n->parent = NULL;
    n->depth = 0;
    n->selected = -1;
    n->selectable = 1;
    n->physical = -1;
    n->state = 0u;
}

static void init_seq_opt_table(unsigned node_vptr,
                               struct cmn_setting_prop_rec (*recs)[8],
                               struct cmn_setting_props *props,
                               struct cmn_setting_node *nodes,
                               void **ptrs,
                               unsigned count,
                               uint32_t str_base,
                               uint32_t guide_id)
{
    unsigned i;
    for (i = 0u; i < count; i++) {
        uint32_t sid = str_base + i;
        recs[i][0] = (struct cmn_setting_prop_rec){ 0x00, 0, sid };
        recs[i][1] = (struct cmn_setting_prop_rec){ 0x01, 0, 0u };
        recs[i][2] = (struct cmn_setting_prop_rec){ 0x05, 0, 0u };
        recs[i][3] = (struct cmn_setting_prop_rec){ 0x06, 0, guide_id };
        recs[i][4] = (struct cmn_setting_prop_rec){ 0x0b, 1, 0u };
        recs[i][5] = (struct cmn_setting_prop_rec){ 0x0c, 1, 1u };
        recs[i][6] = (struct cmn_setting_prop_rec){ 0x0f, 1, i };
        recs[i][7] = (struct cmn_setting_prop_rec){ 0x10, 1, i };
        props[i].recs = recs[i];
        props[i].count = 8;
        zero_node(&nodes[i], node_vptr, NULL, 0, &props[i]);
        ptrs[i] = &nodes[i];
    }
}

static void build_native_tree_nodes(unsigned node_vptr)
{
    unsigned i;
    static const struct cmn_setting_props *const onoff_props[34] = {
        &g_opt_on_ev_props,        &g_opt_off_ev_props,
        &g_opt_on_dh_props,        &g_opt_off_dh_props,
        &g_opt_on_tch_props,       &g_opt_off_tch_props,
        &g_opt_on_bulb14_props,    &g_opt_off_bulb14_props,
        &g_opt_on_aspect43_props,  &g_opt_off_aspect43_props,
        &g_opt_on_fb_ret_props,    &g_opt_off_fb_ret_props,
        &g_opt_on_fb_grp_props,    &g_opt_off_fb_grp_props,
        &g_opt_on_vid_en_props,    &g_opt_off_vid_en_props,
        &g_opt_on_perf_props,      &g_opt_off_perf_props,
        &g_opt_on_lut_s1_props,    &g_opt_off_lut_s1_props,
        &g_opt_on_dcal_s1_props,   &g_opt_off_dcal_s1_props,
        &g_opt_on_staple_props,    &g_opt_off_staple_props,
        &g_opt_on_cfg_auto_props,  &g_opt_off_cfg_auto_props,
        &g_opt_on_rlcd60_props,    &g_opt_off_rlcd60_props,
        &g_opt_on_rec_frame_props, &g_opt_off_rec_frame_props,
        &g_opt_on_fb_hud_props,    &g_opt_off_fb_hud_props,
        &g_opt_on_liro_props,      &g_opt_off_liro_props,
    };

    for (i = 0u; i < 34u; i++)
        zero_node(&g_opt_nodes_onoff[i], node_vptr, NULL, 0, onoff_props[i]);

    zero_node(&g_fb_dir_nodes[0], node_vptr, NULL, 0, &g_opt_fb_dir_far_props);
    zero_node(&g_fb_dir_nodes[1], node_vptr, NULL, 0, &g_opt_fb_dir_near_props);
    zero_node(&g_fb_dir_nodes[2], node_vptr, NULL, 0, &g_opt_fb_dir_around_props);

    zero_node(&g_pbwave_mode_nodes[0], node_vptr, NULL, 0, &g_opt_pbwave_m0_props);
    zero_node(&g_pbwave_mode_nodes[1], node_vptr, NULL, 0, &g_opt_pbwave_m1_props);
    zero_node(&g_pbwave_mode_nodes[2], node_vptr, NULL, 0, &g_opt_pbwave_m2_props);
    zero_node(&g_pbwave_mode_nodes[3], node_vptr, NULL, 0, &g_opt_pbwave_m3_props);
    zero_node(&g_pbwave_mode_nodes[4], node_vptr, NULL, 0, &g_opt_pbwave_m4_props);

    zero_node(&g_lvwave_mode_nodes[0], node_vptr, NULL, 0, &g_opt_lvwave_m0_props);
    zero_node(&g_lvwave_mode_nodes[1], node_vptr, NULL, 0, &g_opt_lvwave_m1_props);
    zero_node(&g_lvwave_mode_nodes[2], node_vptr, NULL, 0, &g_opt_lvwave_m2_props);
    zero_node(&g_lvwave_mode_nodes[3], node_vptr, NULL, 0, &g_opt_lvwave_m3_props);
    zero_node(&g_lvwave_mode_nodes[4], node_vptr, NULL, 0, &g_opt_lvwave_m4_props);

    zero_node(&g_pb_mode_nodes[0], node_vptr, NULL, 0, &g_opt_pb_m0_props);
    zero_node(&g_pb_mode_nodes[1], node_vptr, NULL, 0, &g_opt_pb_m1_props);
    zero_node(&g_pb_mode_nodes[2], node_vptr, NULL, 0, &g_opt_pb_m2_props);

    zero_node(&g_mask_mode_nodes[0], node_vptr, NULL, 0, &g_opt_mask_m0_props);
    zero_node(&g_mask_mode_nodes[1], node_vptr, NULL, 0, &g_opt_mask_m1_props);
    zero_node(&g_mask_mode_nodes[2], node_vptr, NULL, 0, &g_opt_mask_m2_props);
    zero_node(&g_mask_mode_nodes[3], node_vptr, NULL, 0, &g_opt_mask_m3_props);

    zero_node(&g_mstyle_nodes[0], node_vptr, NULL, 0, &g_opt_mstyle_m0_props);
    zero_node(&g_mstyle_nodes[1], node_vptr, NULL, 0, &g_opt_mstyle_m1_props);
    zero_node(&g_mstyle_nodes[2], node_vptr, NULL, 0, &g_opt_mstyle_m2_props);

    zero_node(&g_sfx_mode_nodes[0], node_vptr, NULL, 0, &g_opt_sfx_m0_props);
    zero_node(&g_sfx_mode_nodes[1], node_vptr, NULL, 0, &g_opt_sfx_m1_props);
    zero_node(&g_sfx_mode_nodes[2], node_vptr, NULL, 0, &g_opt_sfx_m2_props);
    zero_node(&g_sfx_mode_nodes[3], node_vptr, NULL, 0, &g_opt_sfx_m3_props);
    zero_node(&g_scan_opt_nodes[0], node_vptr, NULL, 0, &g_opt_scan_done_props);
    zero_node(&g_scan_opt_nodes[1], node_vptr, NULL, 0, &g_opt_scan_ok_props);
    zero_node(&g_lut_scan_opt_nodes[0], node_vptr, NULL, 0, &g_opt_lut_scan_done_props);
    zero_node(&g_lut_scan_opt_nodes[1], node_vptr, NULL, 0, &g_opt_lut_scan_ok_props);

    zero_node(&g_vol_nodes[0], node_vptr, NULL, 0, &g_opt_vol0_props);
    zero_node(&g_vol_nodes[1], node_vptr, NULL, 0, &g_opt_vol1_props);
    zero_node(&g_vol_nodes[2], node_vptr, NULL, 0, &g_opt_vol2_props);

    init_seq_opt_table(node_vptr, g_sfx_opt_recs, g_sfx_opt_props,
                       g_sfx_opt_nodes, g_sfx_opt_ptrs,
                       A7R3_SFX_MAX_TOTAL, STR_SYN_SFX_ITEM_BASE, STR_SYN_SFX_SEL_G);
    init_seq_opt_table(node_vptr, g_lut_opt_recs, g_lut_opt_props,
                       g_lut_opt_nodes, g_lut_opt_ptrs,
                       A7R3_LUT_MAX_TOTAL, STR_SYN_LUT_ITEM_BASE, STR_SYN_LUT_SEL_G);
    init_seq_opt_table(node_vptr, g_lut_str_recs, g_lut_str_props,
                       g_lut_str_nodes, g_lut_str_ptrs,
                       20u, STR_SYN_LUT_STR_BASE, STR_SYN_LUT_STR_G);
    init_seq_opt_table(node_vptr, g_lut_con_recs, g_lut_con_props,
                       g_lut_con_nodes, g_lut_con_ptrs,
                       7u, STR_SYN_LUT_LVL_BASE, STR_SYN_LUT_CON_G);
    init_seq_opt_table(node_vptr, g_lut_sat_recs, g_lut_sat_props,
                       g_lut_sat_nodes, g_lut_sat_ptrs,
                       7u, STR_SYN_LUT_LVL_BASE, STR_SYN_LUT_SAT_G);
    init_seq_opt_table(node_vptr, g_lut_fade_recs, g_lut_fade_props,
                       g_lut_fade_nodes, g_lut_fade_ptrs,
                       10u, STR_SYN_LUT_FADE_BASE, STR_SYN_LUT_FADE_G);
    init_seq_opt_table(node_vptr, g_lut_hl_recs, g_lut_hl_props,
                       g_lut_hl_nodes, g_lut_hl_ptrs,
                       7u, STR_SYN_LUT_LVL_BASE, STR_SYN_LUT_HL_G);
    init_seq_opt_table(node_vptr, g_lut_sh_recs, g_lut_sh_props,
                       g_lut_sh_nodes, g_lut_sh_ptrs,
                       7u, STR_SYN_LUT_LVL_BASE, STR_SYN_LUT_SH_G);
    init_seq_opt_table(node_vptr, g_lut_pack_recs, g_lut_pack_props,
                       g_lut_pack_nodes, g_lut_pack_ptrs,
                       A7R3_LUT_MAX_PACKS, STR_SYN_LUT_PACK_BASE, STR_SYN_LUT_PACK_G);
    init_seq_opt_table(node_vptr, g_wifi5g_opt_recs, g_wifi5g_opt_props,
                       g_wifi5g_opt_nodes, g_wifi5g_opt_ptrs,
                       A7R3_WIFI5G_MODE_COUNT, STR_SYN_WIFI5G_OPT_BASE, STR_SYN_WIFI5G_G);
    init_seq_opt_table(node_vptr, g_fb_shots_opt_recs, g_fb_shots_opt_props,
                       g_fb_shots_opt_nodes, g_fb_shots_ptrs,
                       A7R3_FB_SHOTS_COUNT, STR_SYN_FB_SHOTS_BASE, STR_SYN_FB_SHOTS_G);
    init_seq_opt_table(node_vptr, g_fb_step_opt_recs, g_fb_step_opt_props,
                       g_fb_step_opt_nodes, g_fb_step_ptrs,
                       A7R3_FB_STEP_COUNT, STR_SYN_FB_STEP_BASE, STR_SYN_FB_STEP_G);
    init_seq_opt_table(node_vptr, g_vid_os_opt_recs, g_vid_os_opt_props,
                       g_vid_os_opt_nodes, g_vid_os_ptrs,
                       A7R3_VID_OS_OPT_COUNT, STR_SYN_VID_OS_BASE, STR_SYN_VID_OS_G);
    init_seq_opt_table(node_vptr, g_vid_gop_opt_recs, g_vid_gop_opt_props,
                       g_vid_gop_opt_nodes, g_vid_gop_ptrs,
                       A7R3_VID_GOP_OPT_COUNT, STR_SYN_VID_GOP_BASE, STR_SYN_VID_GOP_G);
    init_seq_opt_table(node_vptr, g_vid_tier_opt_recs, g_vid_tier_opt_props,
                       g_vid_tier_opt_nodes, g_vid_tier_ptrs,
                       A7R3_VID_TIER_OPT_COUNT, STR_SYN_VID_TIER_BASE, STR_SYN_VID_TIER_G);
    init_seq_opt_table(node_vptr, g_vid_codec_opt_recs, g_vid_codec_opt_props,
                       g_vid_codec_opt_nodes, g_vid_codec_ptrs,
                       A7R3_VID_CODEC_OPT_COUNT, STR_SYN_VID_CODEC_BASE, STR_SYN_VID_CODEC_G);
    init_seq_opt_table(node_vptr, g_vid_nr_opt_recs, g_vid_nr_opt_props,
                       g_vid_nr_opt_nodes, g_vid_nr_ptrs,
                       A7R3_VID_NR_OPT_COUNT, STR_SYN_VID_NR_BASE, STR_SYN_VID_NR_G);
    init_seq_opt_table(node_vptr, g_vid_dcv_opt_recs, g_vid_dcv_opt_props,
                       g_vid_dcv_opt_nodes, g_vid_dcv_ptrs,
                       A7R3_VID_DCV_OPT_COUNT, STR_SYN_VID_DCV_BASE, STR_SYN_VID_DCV_G);
    init_seq_opt_table(node_vptr, g_vid_chroma_opt_recs, g_vid_chroma_opt_props,
                       g_vid_chroma_opt_nodes, g_vid_chroma_ptrs,
                       A7R3_VID_CHROMA_OPT_COUNT, STR_SYN_VID_CHROMA_BASE, STR_SYN_VID_CHROMA_G);
    init_seq_opt_table(node_vptr, g_dcal_opt_recs, g_dcal_opt_props,
                       g_dcal_opt_nodes, g_dcal_opt_ptrs,
                       A7R3_DCAL_PRESET_COUNT, STR_SYN_DCAL_OPT_BASE, STR_SYN_DCAL_G);
    {
        static const unsigned dcal_guides[A7R3_DCAL_PARAM_COUNT] = {
            STR_SYN_DCAL_TEMP_G,  STR_SYN_DCAL_TINT_G, STR_SYN_DCAL_SAT_G,
            STR_SYN_DCAL_HUE_G,   STR_SYN_DCAL_RGAIN_G, STR_SYN_DCAL_GGAIN_G,
            STR_SYN_DCAL_BGAIN_G
        };
        for (i = 0u; i < (unsigned)A7R3_DCAL_PARAM_COUNT; i++) {
            init_seq_opt_table(node_vptr,
                               g_dcal_lvl_opt_recs[i], g_dcal_lvl_opt_props[i],
                               g_dcal_lvl_opt_nodes[i], g_dcal_lvl_opt_ptrs[i],
                               A7R3_DCAL_SLIDER_STEPS, STR_SYN_DCAL_LVL_BASE, dcal_guides[i]);
        }
    }
    init_seq_opt_table(node_vptr, g_lutview_key_recs, g_lutview_key_props,
                       g_lutview_key_nodes, g_lutview_key_ptrs,
                       A7R3_LUTVIEW_SHORTCUT_COUNT, STR_SYN_LUTVIEW_KEY_BASE, STR_SYN_LUTVIEW_KEY_G);
    init_seq_opt_table(node_vptr, g_fb_keyopt_recs, g_fb_keyopt_props,
                       g_fb_keyopt_nodes, g_fb_keyopt_ptrs,
                       A7R3_FBVIEW_SHORTCUT_COUNT, STR_SYN_LUTVIEW_KEY_BASE, STR_SYN_FB_KEY_G);
    init_seq_opt_table(node_vptr, g_radial_key_recs, g_radial_key_props,
                       g_radial_key_nodes, g_radial_key_ptrs,
                       A7R3_RADIAL_SHORTCUT_COUNT, STR_SYN_LUTVIEW_KEY_BASE, STR_SYN_RADIAL_SHORTCUT_G);
    init_seq_opt_table(node_vptr, g_lutview_side_recs, g_lutview_side_props,
                       g_lutview_side_nodes, g_lutview_side_ptrs,
                       A7R3_LUTVIEW_SIDE_COUNT, STR_SYN_LUTVIEW_SIDE_BASE, STR_SYN_LUTVIEW_SIDE_G);
    init_seq_opt_table(node_vptr, g_lut_mode_recs, g_lut_mode_props,
                       g_lut_mode_nodes, g_lut_mode_ptrs,
                       A7R3_LUT_MODE_COUNT, STR_SYN_LUT_MODE_BASE, STR_SYN_LUT_MODE_G);
    init_seq_opt_table(node_vptr, g_dcal_key_opt_recs, g_dcal_key_opt_props,
                       g_dcal_key_nodes, g_dcal_key_ptrs,
                       A7R3_DCAL_SHORTCUT_COUNT, STR_SYN_LUTVIEW_KEY_BASE, STR_SYN_DCAL_KEY_G);
    init_seq_opt_table(node_vptr, g_dcal_side_opt_recs, g_dcal_side_opt_props,
                       g_dcal_side_nodes, g_dcal_side_ptrs,
                       A7R3_DCAL_SIDE_COUNT, STR_SYN_LUTVIEW_SIDE_BASE, STR_SYN_DCAL_SIDE_G);
    init_seq_opt_table(node_vptr, g_lexp_opt_recs, g_lexp_opt_props,
                       g_lexp_opt_nodes, g_lexp_opt_ptrs,
                       A7R3_LEXP_PRESET_COUNT, STR_SYN_LEXP_OPT_BASE, STR_SYN_LEXP_G);
    init_seq_opt_table(node_vptr, g_ev_hold_opt_recs, g_ev_hold_opt_props,
                       g_ev_hold_opt_nodes, g_ev_hold_opt_ptrs,
                       A7R3_EV_HOLD_COUNT, STR_SYN_EV_HOLD_BASE, STR_SYN_EV_HOLD_G);
    init_seq_opt_table(node_vptr, g_dexp_en_opt_recs, g_dexp_en_opt_props,
                       g_dexp_en_nodes, g_dexp_en_ptrs,
                       2, STR_SYN_DEXP_EN_BASE, STR_SYN_DEXP_EN_G);
    init_seq_opt_table(node_vptr, g_dexp_blend_opt_recs, g_dexp_blend_opt_props,
                       g_dexp_blend_nodes, g_dexp_blend_ptrs,
                       A7R3_DEXP_BLEND_COUNT, STR_SYN_DEXP_BLEND_BASE, STR_SYN_DEXP_BLEND_G);
    init_seq_opt_table(node_vptr, g_dexp_ghost_opt_recs, g_dexp_ghost_opt_props,
                       g_dexp_ghost_nodes, g_dexp_ghost_ptrs,
                       A7R3_DEXP_GHOST_COUNT, STR_SYN_DEXP_GHOST_BASE, STR_SYN_DEXP_GHOST_G);
    init_seq_opt_table(node_vptr, g_dexp_qual_opt_recs, g_dexp_qual_opt_props,
                       g_dexp_qual_nodes, g_dexp_qual_ptrs,
                       A7R3_DEXP_QUAL_COUNT, STR_SYN_DEXP_QUAL_BASE, STR_SYN_DEXP_QUAL_G);
    init_seq_opt_table(node_vptr, g_dexp_hk_opt_recs, g_dexp_hk_opt_props,
                       g_dexp_hk_nodes, g_dexp_hk_ptrs,
                       A7R3_DEXP_HKEY_COUNT, STR_SYN_DEXP_HK_BASE, STR_SYN_DEXP_HK_G);

    /* Page 1: Live-view, playback, and input enhancements */
    zero_node(&g_p1_nodes[0], node_vptr, g_dh_opt_ptrs,       2,                  &g_p1_dual_props);
    zero_node(&g_p1_nodes[1], node_vptr, g_mask_mode_ptrs,    4,                  &g_p2_mask_props);
    zero_node(&g_p1_nodes[2], node_vptr, g_mstyle_ptrs,       3,                  &g_p2_mstyle_props);
    zero_node(&g_p1_nodes[3], node_vptr, g_sub_pbe_page_ptrs, 1,                  &g_sub_pbe_root_props);
    zero_node(&g_p1_nodes[4], node_vptr, g_tch_opt_ptrs,      2,                  &g_p1_tch_props);
    zero_node(&g_p1_nodes[5], node_vptr, g_sub_ev_page_ptrs,  1,                  &g_sub_ev_root_props);

    /* Page 2: Core camera enhancements + Extended long exposure + 60fps pair */
    zero_node(&g_p2_nodes[0], node_vptr, g_aspect43_opt_ptrs, 2,                      &g_p4_aspect43_props);
    zero_node(&g_p2_nodes[1], node_vptr, g_bulb14_opt_ptrs,   2,                      &g_p4_bulb14_props);
    zero_node(&g_p2_nodes[2], node_vptr, g_wifi5g_opt_ptrs,   A7R3_WIFI5G_MODE_COUNT, &g_p4_wifi5g_props);
    zero_node(&g_p2_nodes[3], node_vptr, g_lexp_opt_ptrs,     A7R3_LEXP_PRESET_COUNT, &g_p4_lexp_props);
    zero_node(&g_p2_nodes[4], node_vptr, g_perf_opt_ptrs,     2,                      &g_p3_perf_props);
    zero_node(&g_p2_nodes[5], node_vptr, g_rlcd60_opt_ptrs,   2,                      &g_p4_rlcd60_props);

    /* Page 3: Native sub-menus (LUT/SFX/FocusBracket/Video/DisplayCal) + Tracking AF */
    zero_node(&g_p3_nodes[0], node_vptr, g_sub_lut_page_ptrs,  3, &g_sub_lut_root_props);
    zero_node(&g_p3_nodes[1], node_vptr, g_sub_sfx_page_ptrs,  1, &g_sub_sfx_root_props);
    zero_node(&g_p3_nodes[2], node_vptr, g_sub_fb_page_ptrs,   2, &g_sub_fb_root_props);
    zero_node(&g_p3_nodes[3], node_vptr, g_sub_vid_page_ptrs,  2, &g_sub_vid_root_props);
    zero_node(&g_p3_nodes[4], node_vptr, g_sub_dcal_page_ptrs, 3, &g_sub_dcal_root_props);
    zero_node(&g_p3_nodes[5], node_vptr, g_staple_opt_ptrs,    2, &g_p4_staple_props);

    /* Page 4: Live-View Scopes, SD config persistence & Reset all */
    zero_node(&g_p4_nodes[0], node_vptr, g_lvwave_mode_ptrs,  A7R3_LV_WAVE_MODE_COUNT, &g_p4_lvwave_props);
    zero_node(&g_p4_nodes[1], node_vptr, g_cfg_auto_opt_ptrs, 2, &g_p4_cfg_auto_props);
    zero_node(&g_p4_nodes[2], node_vptr, NULL,                0, &g_p4_cfg_save_props);
    zero_node(&g_p4_nodes[3], node_vptr, g_radial_key_ptrs,   A7R3_RADIAL_SHORTCUT_COUNT, &g_p4_radial_key_props);
    zero_node(&g_p4_nodes[4], node_vptr, NULL,                 0, &g_p2_rst_props);
    zero_node(&g_p4_nodes[5], node_vptr, g_sub_dexp_page_ptrs, 1, &g_sub_dexp_root_props);

    /* Page 5: External flash exposure simulation (single toggle on its own page) */
    zero_node(&g_p5_nodes[0], node_vptr, g_liro_opt_ptrs,       2, &g_p4_liro_props);

    /* Sub-menu: In-camera double exposure (JPEG-only pure-C codec) */
    zero_node(&g_sub_dexp_nodes[0], node_vptr, g_dexp_en_ptrs,    2,                     &g_dexp_en_props);
    zero_node(&g_sub_dexp_nodes[1], node_vptr, g_dexp_blend_ptrs, A7R3_DEXP_BLEND_COUNT, &g_dexp_blend_props);
    zero_node(&g_sub_dexp_nodes[2], node_vptr, g_dexp_ghost_ptrs, A7R3_DEXP_GHOST_COUNT, &g_dexp_ghost_props);
    zero_node(&g_sub_dexp_nodes[3], node_vptr, g_dexp_qual_ptrs,  A7R3_DEXP_QUAL_COUNT,  &g_dexp_qual_props);
    zero_node(&g_sub_dexp_nodes[4], node_vptr, g_dexp_hk_ptrs,    A7R3_DEXP_HKEY_COUNT,  &g_dexp_hk_props);
    zero_node(&g_sub_dexp_nodes[5], node_vptr, NULL,              0,                     &g_dexp_br_props);
    zero_node(&g_sub_dexp_nodes[6], node_vptr, NULL,              0,                     &g_dexp_clr_props);
    zero_node(&g_sub_dexp_page,     node_vptr, g_sub_dexp_ptrs,   7,                     &g_subpage_props);

    /* Sub-menu 4: Video high-bitrate, 1080p oversampling, Movie NR & DCV Soft */
    zero_node(&g_sub_vid_p1_nodes[0], node_vptr, g_vid_en_opt_ptrs,  2,                        &g_vid_en_props);
    zero_node(&g_sub_vid_p1_nodes[1], node_vptr, g_vid_os_ptrs,      A7R3_VID_OS_OPT_COUNT,    &g_vid_os_props);
    zero_node(&g_sub_vid_p1_nodes[2], node_vptr, g_vid_gop_ptrs,     A7R3_VID_GOP_OPT_COUNT,   &g_vid_gop_props);
    zero_node(&g_sub_vid_p1_nodes[3], node_vptr, g_vid_tier_ptrs,    A7R3_VID_TIER_OPT_COUNT,  &g_vid_tier_props);
    zero_node(&g_sub_vid_p1_nodes[4], node_vptr, g_vid_codec_ptrs,   A7R3_VID_CODEC_OPT_COUNT, &g_vid_codec_props);
    zero_node(&g_sub_vid_pages[0],    node_vptr, g_sub_vid_p1_ptrs,  5,                        &g_subpage_props);

    zero_node(&g_sub_vid_p2_nodes[0], node_vptr, g_vid_nr_ptrs,        A7R3_VID_NR_OPT_COUNT,     &g_vid_nr_props);
    zero_node(&g_sub_vid_p2_nodes[1], node_vptr, g_vid_dcv_ptrs,       A7R3_VID_DCV_OPT_COUNT,    &g_vid_dcv_props);
    zero_node(&g_sub_vid_p2_nodes[2], node_vptr, g_rec_frame_opt_ptrs, 2,                         &g_vid_rec_frame_props);
    zero_node(&g_sub_vid_p2_nodes[3], node_vptr, g_vid_chroma_ptrs,    A7R3_VID_CHROMA_OPT_COUNT, &g_vid_chroma_props);
    zero_node(&g_sub_vid_pages[1],    node_vptr, g_sub_vid_p2_ptrs,    4,                         &g_subpage_props);

    /* Sub-menu 1 Page 1: LUT selection, packs, SD rescan, Tone/PP mode & live sidebar launch */
    zero_node(&g_sub_lut_p1_nodes[0], node_vptr, g_lut_opt_ptrs,      A7R3_LUT_MAX_TOTAL,  &g_p3_lut_sel_props);
    zero_node(&g_sub_lut_p1_nodes[1], node_vptr, g_lut_pack_ptrs,     A7R3_LUT_MAX_PACKS,  &g_p4_lut_pack_props);
    zero_node(&g_sub_lut_p1_nodes[2], node_vptr, g_lut_scan_opt_ptrs, 2,                   &g_p3_lut_scan_props);
    zero_node(&g_sub_lut_p1_nodes[3], node_vptr, g_lut_mode_ptrs,     A7R3_LUT_MODE_COUNT, &g_sub_lut_mode_props);
    zero_node(&g_sub_lut_p1_nodes[4], node_vptr, NULL,                0,                   &g_p4_lut_open_props);
    zero_node(&g_sub_lut_pages[0], node_vptr, g_sub_lut_p1_ptrs, 5, &g_subpage_props);

    /* Sub-menu 1 Page 2: All 6 LUT tone/color fine-tuning parameters */
    zero_node(&g_sub_lut_p2_nodes[0], node_vptr, g_lut_str_ptrs,  20, &g_p3_lut_str_props);
    zero_node(&g_sub_lut_p2_nodes[1], node_vptr, g_lut_con_ptrs,  7,  &g_p3_lut_con_props);
    zero_node(&g_sub_lut_p2_nodes[2], node_vptr, g_lut_sat_ptrs,  7,  &g_p3_lut_sat_props);
    zero_node(&g_sub_lut_p2_nodes[3], node_vptr, g_lut_hl_ptrs,   7,  &g_p4_lut_hl_props);
    zero_node(&g_sub_lut_p2_nodes[4], node_vptr, g_lut_sh_ptrs,   7,  &g_p4_lut_sh_props);
    zero_node(&g_sub_lut_p2_nodes[5], node_vptr, g_lut_fade_ptrs, 10, &g_p3_lut_fade_props);
    zero_node(&g_sub_lut_pages[1], node_vptr, g_sub_lut_p2_ptrs, 6, &g_subpage_props);

    /* Sub-menu 1 Page 3: Live-view 1/4-screen LUT sidebar settings */
    zero_node(&g_sub_lut_p3_nodes[0], node_vptr, g_lutview_key_ptrs,    A7R3_LUTVIEW_SHORTCUT_COUNT, &g_p4_lut_key_props);
    zero_node(&g_sub_lut_p3_nodes[1], node_vptr, g_lutview_side_ptrs,   A7R3_LUTVIEW_SIDE_COUNT,     &g_p4_lut_side_props);
    zero_node(&g_sub_lut_p3_nodes[2], node_vptr, g_lutview_s1_opt_ptrs, 2,                           &g_p4_lut_s1_props);
    zero_node(&g_sub_lut_pages[2], node_vptr, g_sub_lut_p3_ptrs, 3, &g_subpage_props);

    /* Sub-menu 2: Custom shutter SFX settings */
    zero_node(&g_sub_sfx_nodes[0], node_vptr, g_sfx_mode_ptrs,     4,                  &g_p1_sfx_props);
    zero_node(&g_sub_sfx_nodes[1], node_vptr, g_sfx_opt_ptrs,      A7R3_SFX_MAX_TOTAL, &g_p2_sel_props);
    zero_node(&g_sub_sfx_nodes[2], node_vptr, g_vol_ptrs,          3,                  &g_p1_vol_props);
    zero_node(&g_sub_sfx_nodes[3], node_vptr, NULL,                0,                  &g_p2_prv_props);
    zero_node(&g_sub_sfx_nodes[4], node_vptr, g_scan_opt_ptrs,     2,                  &g_p2_scan_props);
    zero_node(&g_sub_sfx_page, node_vptr, g_sub_sfx_ptrs, 5, &g_subpage_props);

    /* Sub-menu: 相册显示增强（相册焦点 + 波形图，1 个子页 2 项） */
    zero_node(&g_sub_pbe_nodes[0], node_vptr, g_pb_mode_ptrs,     3, &g_p1_pb_props);
    zero_node(&g_sub_pbe_nodes[1], node_vptr, g_pbwave_mode_ptrs, A7R3_PB_WAVE_MODE_COUNT, &g_p4_pbwave_props);
    zero_node(&g_sub_pbe_page, node_vptr, g_sub_pbe_ptrs, 2, &g_subpage_props);

    /* Sub-menu: 曝光补偿波轮（屏蔽物理波轮 + 长按按键+波轮调EV） */
    zero_node(&g_sub_ev_nodes[0], node_vptr, g_ev_opt_ptrs,      2,                  &g_p1_ev_props);
    zero_node(&g_sub_ev_nodes[1], node_vptr, g_ev_hold_opt_ptrs, A7R3_EV_HOLD_COUNT, &g_ev_hold_item_props);
    zero_node(&g_sub_ev_page, node_vptr, g_sub_ev_ptrs, 2, &g_subpage_props);

    /* Sub-menu 3: Focus Bracketing settings (1 sub-page, 6 items) */
    zero_node(&g_sub_fb_p1_nodes[0], node_vptr, NULL,              0,                   &g_fb_start_props);
    zero_node(&g_sub_fb_p1_nodes[1], node_vptr, g_fb_shots_ptrs,   A7R3_FB_SHOTS_COUNT, &g_fb_shots_props);
    zero_node(&g_sub_fb_p1_nodes[2], node_vptr, g_fb_step_ptrs,    A7R3_FB_STEP_COUNT,  &g_fb_step_props);
    zero_node(&g_sub_fb_p1_nodes[3], node_vptr, g_fb_dir_ptrs,     3,                   &g_fb_dir_props);
    zero_node(&g_sub_fb_p1_nodes[4], node_vptr, g_fb_grp_opt_ptrs, 2,                   &g_fb_grp_props);
    zero_node(&g_sub_fb_p1_nodes[5], node_vptr, g_fb_ret_opt_ptrs, 2,                   &g_fb_ret_props);
    zero_node(&g_sub_fb_pages[0], node_vptr, g_sub_fb_p1_ptrs, 6, &g_subpage_props);
    zero_node(&g_sub_fb_p2_nodes[0], node_vptr, g_fb_hud_opt_ptrs, 2,                        &g_fb_hud_props);
    zero_node(&g_sub_fb_p2_nodes[1], node_vptr, g_fb_keyopt_ptrs,     A7R3_FBVIEW_SHORTCUT_COUNT, &g_fb_key_props);
    zero_node(&g_sub_fb_p2_nodes[2], node_vptr, NULL,              0,                        &g_fb_open_props);
    zero_node(&g_sub_fb_pages[1], node_vptr, g_sub_fb_p2_ptrs,    3, &g_subpage_props);

    /* Sub-menu 5: Display calibration (3 sub-pages) */
    zero_node(&g_sub_dcal_p1_nodes[0], node_vptr, NULL,              0,                        &g_dcal_live_props);
    zero_node(&g_sub_dcal_p1_nodes[1], node_vptr, g_dcal_key_ptrs,   A7R3_DCAL_SHORTCUT_COUNT, &g_dcal_key_props);
    zero_node(&g_sub_dcal_p1_nodes[2], node_vptr, g_dcal_side_ptrs,  A7R3_DCAL_SIDE_COUNT,     &g_dcal_side_props);
    zero_node(&g_sub_dcal_p1_nodes[3], node_vptr, g_dcal_s1_opt_ptrs,2,                        &g_dcal_s1_props);
    zero_node(&g_sub_dcal_p1_nodes[4], node_vptr, g_dcal_opt_ptrs,   A7R3_DCAL_PRESET_COUNT,   &g_p3_dcal_props);
    zero_node(&g_sub_dcal_pages[0], node_vptr, g_sub_dcal_p1_ptrs, 5, &g_subpage_props);

    zero_node(&g_sub_dcal_p2_nodes[0], node_vptr, g_dcal_lvl_opt_ptrs[A7R3_DCAL_PARAM_TEMP], A7R3_DCAL_SLIDER_STEPS, &g_dcal_temp_props);
    zero_node(&g_sub_dcal_p2_nodes[1], node_vptr, g_dcal_lvl_opt_ptrs[A7R3_DCAL_PARAM_TINT], A7R3_DCAL_SLIDER_STEPS, &g_dcal_tint_props);
    zero_node(&g_sub_dcal_p2_nodes[2], node_vptr, g_dcal_lvl_opt_ptrs[A7R3_DCAL_PARAM_SAT],  A7R3_DCAL_SLIDER_STEPS, &g_dcal_sat_props);
    zero_node(&g_sub_dcal_p2_nodes[3], node_vptr, g_dcal_lvl_opt_ptrs[A7R3_DCAL_PARAM_HUE],  A7R3_DCAL_SLIDER_STEPS, &g_dcal_hue_props);
    zero_node(&g_sub_dcal_pages[1], node_vptr, g_sub_dcal_p2_ptrs, 4, &g_subpage_props);

    zero_node(&g_sub_dcal_p3_nodes[0], node_vptr, g_dcal_lvl_opt_ptrs[A7R3_DCAL_PARAM_RGAIN], A7R3_DCAL_SLIDER_STEPS, &g_dcal_rgain_props);
    zero_node(&g_sub_dcal_p3_nodes[1], node_vptr, g_dcal_lvl_opt_ptrs[A7R3_DCAL_PARAM_GGAIN], A7R3_DCAL_SLIDER_STEPS, &g_dcal_ggain_props);
    zero_node(&g_sub_dcal_p3_nodes[2], node_vptr, g_dcal_lvl_opt_ptrs[A7R3_DCAL_PARAM_BGAIN], A7R3_DCAL_SLIDER_STEPS, &g_dcal_bgain_props);
    zero_node(&g_sub_dcal_p3_nodes[3], node_vptr, NULL,                                       0,                      &g_dcal_save_props);
    zero_node(&g_sub_dcal_p3_nodes[4], node_vptr, NULL,                                       0,                      &g_dcal_reset_props);
    zero_node(&g_sub_dcal_pages[2], node_vptr, g_sub_dcal_p3_ptrs, 5, &g_subpage_props);

    zero_node(&g_page_nodes[0], node_vptr, g_p1_ptrs, 6, &g_page1_props);
    zero_node(&g_page_nodes[1], node_vptr, g_p2_ptrs, 6, &g_page2_props);
    zero_node(&g_page_nodes[2], node_vptr, g_p3_ptrs, 6, &g_page3_props);
    zero_node(&g_page_nodes[3], node_vptr, g_p4_ptrs, 6, &g_page4_props);
    zero_node(&g_page_nodes[4], node_vptr, g_p5_ptrs, 1, &g_page5_props);

    zero_node(&g_tab7_node, node_vptr, g_tab7_page_ptrs, 5, &g_tab7_props);
}

/* =========================================================================
 * Hook 1: TextSprite::SetString(res_id) -> resolve synthetic UTF-8 strings
 * ========================================================================= */

static unsigned append_cstr(char *dst, unsigned pos, unsigned cap, const char *s)
{
    while (*s && pos + 1u < cap)
        dst[pos++] = *s++;
    dst[pos] = '\0';
    return pos;
}

static unsigned append_uint(char *dst, unsigned pos, unsigned cap, unsigned val)
{
    static const unsigned p10[10] = {
        1000000000u, 100000000u, 10000000u, 1000000u, 100000u,
        10000u, 1000u, 100u, 10u, 1u
    };
    int started = 0;
    unsigned i;
    for (i = 0u; i < 10u; i++) {
        unsigned base = p10[i];
        unsigned d = 0u;
        while (val >= base) {
            val -= base;
            d++;
        }
        if (d > 0u || started || i == 9u) {
            started = 1;
            if (pos + 1u < cap)
                dst[pos++] = (char)('0' + d);
        }
    }
    dst[pos] = '\0';
    return pos;
}

static void format_scan_strings(int cnt)
{
    unsigned ucnt = (cnt < 0) ? 0u : (unsigned)cnt;
    unsigned pos;

    pos = append_uint(g_scan_row_msg, 0u, (unsigned)sizeof(g_scan_row_msg), ucnt);
    append_cstr(g_scan_row_msg, pos, (unsigned)sizeof(g_scan_row_msg), " 个音效");

    if (cnt > 0) {
        pos = append_cstr(g_scan_popup_msg, 0u, (unsigned)sizeof(g_scan_popup_msg), "刷新成功！找到 ");
        pos = append_uint(g_scan_popup_msg, pos, (unsigned)sizeof(g_scan_popup_msg), ucnt);
        append_cstr(g_scan_popup_msg, pos, (unsigned)sizeof(g_scan_popup_msg), " 个音效");
    } else {
        append_cstr(g_scan_popup_msg, 0u, (unsigned)sizeof(g_scan_popup_msg), "刷新成功（未找到WAV）");
    }
}

static void format_lut_scan_strings(int cnt)
{
    unsigned ucnt = (cnt <= 0) ? 0u : (unsigned)cnt;
    unsigned pos;

    if (!a7r3_lut_is_ready()) {
        append_cstr(g_lut_scan_row_msg, 0u, (unsigned)sizeof(g_lut_scan_row_msg), "未就绪");
        append_cstr(g_lut_scan_popup_msg, 0u, (unsigned)sizeof(g_lut_scan_popup_msg), "未加载 a7r3_fl4.ko 内核模块");
        return;
    }

    pos = append_uint(g_lut_scan_row_msg, 0u, (unsigned)sizeof(g_lut_scan_row_msg), ucnt);
    append_cstr(g_lut_scan_row_msg, pos, (unsigned)sizeof(g_lut_scan_row_msg), " 个LUT");

    if (cnt > 0) {
        pos = append_cstr(g_lut_scan_popup_msg, 0u, (unsigned)sizeof(g_lut_scan_popup_msg), "加载成功！共 ");
        pos = append_uint(g_lut_scan_popup_msg, pos, (unsigned)sizeof(g_lut_scan_popup_msg), ucnt);
        append_cstr(g_lut_scan_popup_msg, pos, (unsigned)sizeof(g_lut_scan_popup_msg), " 个 LUT");
    } else {
        append_cstr(g_lut_scan_popup_msg, 0u, (unsigned)sizeof(g_lut_scan_popup_msg), "未找到有效 LUT 包 (/LUT/)");
    }
}

static int any_popup_open(void)
{
    if (g_scan_popup_opening)
        return 1;
    if (g_last_popup &&
        a7r3_pm_readable(g_last_popup, 0x6312u) &&
        *((const uint8_t *)g_last_popup + 0x630eu) == 1u)
        return 1;
    if (g_last_mlt &&
        a7r3_pm_readable(g_last_mlt, VU2_POPUP_OPEN_FLAG_OFF + 4u) &&
        *((const uint8_t *)g_last_mlt + VU2_POPUP_OPEN_FLAG_OFF) == 1u)
        return 1;
    return 0;
}

static const char *lookup_synthetic_utf8(unsigned res_id)
{
    static const char *const lut_str_labels[20] = {
        "10%", "20%", "30%", "40%", "50%", "60%", "70%", "80%", "90%", "100%",
        "110%", "120%", "130%", "140%", "150%", "160%", "170%", "180%", "190%", "200%"
    };
    static const char *const lut_lvl_labels[7] = {
        "-6", "-4", "-2", "0", "+2", "+4", "+6"
    };
    static const char *const lut_fade_labels[10] = {
        "0", "1", "2", "3", "4", "5", "6", "7", "8", "9"
    };
    static const char *const wifi5g_mode_labels[A7R3_WIFI5G_MODE_COUNT] = {
        "关闭", "自动", "信道 36", "信道 44", "信道 149", "信道 161"
    };
    static const char *const fb_shots_labels[A7R3_FB_SHOTS_COUNT] = {
        "5张", "7张", "9张", "11张", "13张", "15张", "17张", "19张", "21张"
    };
    static const char *const fb_step_labels[A7R3_FB_STEP_COUNT] = {
        "1 步", "2 步", "3 步", "4 步", "5 步",
        "6 步", "7 步", "8 步", "9 步", "10 步"
    };
    static const char *const vid_os_labels[A7R3_VID_OS_OPT_COUNT] = {
        "跟随画幅(4K/5K)", "强制全幅 4K", "强制 S35 5K"
    };
    static const char *const vid_gop_labels[A7R3_VID_GOP_OPT_COUNT] = {
        "原厂", "短 GOP (半长)", "超短 GOP (6帧)"
    };
    static const char *const vid_codec_labels[A7R3_VID_CODEC_OPT_COUNT] = {
        "H.264 (原厂)", "H.265 (4K 60M)"
    };
    static const char *const vid_tier_labels[A7R3_VID_TIER_OPT_COUNT] = {
        "标准 (最高200M)", "极限 (最高250M)"
    };
    static const char *const vid_nr_labels[A7R3_VID_NR_OPT_COUNT] = {
        "原厂", "关主降噪", "全关降噪"
    };
    static const char *const vid_dcv_labels[A7R3_VID_DCV_OPT_COUNT] = {
        "关闭", "柔化 50%"
    };
    static const char *const vid_chroma_labels[A7R3_VID_CHROMA_OPT_COUNT] = {
        "原厂 4:2:0 8-bit", "4:2:2 8-bit", "4:2:2 10-bit(伪)"
    };
    static const char *const dcal_opt_labels[A7R3_DCAL_PRESET_COUNT] = {
        "原厂默认", "轻度去绿", "暖白偏移", "冷白偏移", "轻度增艳", "手动自定义"
    };
    static const char *const dcal_lvl_labels[A7R3_DCAL_SLIDER_STEPS] = {
        "-10", "-9", "-8", "-7", "-6", "-5", "-4", "-3", "-2", "-1",
        "0",
        "+1", "+2", "+3", "+4", "+5", "+6", "+7", "+8", "+9", "+10"
    };
    static const char *const lutview_key_labels[A7R3_LUTVIEW_SHORTCUT_COUNT] = {
        "关闭", "长按 Fn", "长按 MENU", "长按 C1", "长按 C2", "长按 C3", "长按 C4"
    };
    static const char *const lutview_side_labels[A7R3_LUTVIEW_SIDE_COUNT] = {
        "左侧", "右侧"
    };
    static const char *const lexp_preset_labels[A7R3_LEXP_PRESET_COUNT] = {
        "关", "实用 (45\"-300\")", "1/3档 (40\"-120\")", "整档 (60\"-480\")"
    };
    static const char *const lut_mode_labels[A7R3_LUT_MODE_COUNT] = {
        "经典(仅创意)", "相对(保DRO)", "叠加常规PP", "全PP+Log直出"
    };
    static const char *const ev_hold_labels[A7R3_EV_HOLD_COUNT] = {
        "关闭", "长按 Fn", "长按 MENU", "长按 C1", "长按 C2", "长按 C3", "长按 C4", "长按 AEL", "长按 录像键"
    };
    static const char *const dexp_en_labels[2] = { "关", "开" };
    static const char *const dexp_blend_labels[A7R3_DEXP_BLEND_COUNT] = {
        "平均 (Average)", "叠加 (Add)", "滤色 (Screen)", "变亮 (Lighten)", "变暗 (Darken)"
    };
    static const char *const dexp_ghost_labels[A7R3_DEXP_GHOST_COUNT] = {
        "关", "25%", "40%", "55%"
    };
    static const char *const dexp_qual_labels[A7R3_DEXP_QUAL_COUNT] = {
        "标准 (85)", "精细 (92)", "超精细 (96)"
    };
    static const char *const dexp_hk_labels[A7R3_DEXP_HKEY_COUNT] = {
        "关", "C1", "C2", "C3", "C4(删)", "AEL"
    };

    if (res_id >= STR_SYN_SFX_ITEM_BASE &&
        res_id < STR_SYN_SFX_ITEM_BASE + A7R3_SFX_MAX_TOTAL) {
        int idx = (int)(res_id - STR_SYN_SFX_ITEM_BASE);
        return a7r3_shutter_sfx_name(idx);
    }
    if (res_id >= STR_SYN_LUT_ITEM_BASE &&
        res_id < STR_SYN_LUT_ITEM_BASE + A7R3_LUT_MAX_TOTAL) {
        int idx = (int)(res_id - STR_SYN_LUT_ITEM_BASE);
        if (idx >= a7r3_lut_count())
            return "未找到LUT(点此重扫)";
        return a7r3_lut_get_name(idx);
    }
    if (res_id >= STR_SYN_LUT_PACK_BASE &&
        res_id < STR_SYN_LUT_PACK_BASE + A7R3_LUT_MAX_PACKS) {
        int idx = (int)(res_id - STR_SYN_LUT_PACK_BASE);
        return a7r3_lut_pack_name(idx);
    }
    if (res_id >= STR_SYN_LUT_STR_BASE && res_id < STR_SYN_LUT_STR_BASE + 20u)
        return lut_str_labels[res_id - STR_SYN_LUT_STR_BASE];
    if (res_id >= STR_SYN_LUT_LVL_BASE && res_id < STR_SYN_LUT_LVL_BASE + 7u)
        return lut_lvl_labels[res_id - STR_SYN_LUT_LVL_BASE];
    if (res_id >= STR_SYN_LUT_FADE_BASE && res_id < STR_SYN_LUT_FADE_BASE + 10u)
        return lut_fade_labels[res_id - STR_SYN_LUT_FADE_BASE];
    if (res_id >= STR_SYN_WIFI5G_OPT_BASE &&
        res_id < STR_SYN_WIFI5G_OPT_BASE + (unsigned)A7R3_WIFI5G_MODE_COUNT)
        return wifi5g_mode_labels[res_id - STR_SYN_WIFI5G_OPT_BASE];
    if (res_id >= STR_SYN_FB_SHOTS_BASE &&
        res_id < STR_SYN_FB_SHOTS_BASE + (unsigned)A7R3_FB_SHOTS_COUNT)
        return fb_shots_labels[res_id - STR_SYN_FB_SHOTS_BASE];
    if (res_id >= STR_SYN_FB_STEP_BASE &&
        res_id < STR_SYN_FB_STEP_BASE + (unsigned)A7R3_FB_STEP_COUNT)
        return fb_step_labels[res_id - STR_SYN_FB_STEP_BASE];
    if (res_id >= STR_SYN_VID_OS_BASE &&
        res_id < STR_SYN_VID_OS_BASE + (unsigned)A7R3_VID_OS_OPT_COUNT)
        return vid_os_labels[res_id - STR_SYN_VID_OS_BASE];
    if (res_id >= STR_SYN_VID_GOP_BASE &&
        res_id < STR_SYN_VID_GOP_BASE + (unsigned)A7R3_VID_GOP_OPT_COUNT)
        return vid_gop_labels[res_id - STR_SYN_VID_GOP_BASE];
    if (res_id >= STR_SYN_VID_TIER_BASE &&
        res_id < STR_SYN_VID_TIER_BASE + (unsigned)A7R3_VID_TIER_OPT_COUNT)
        return vid_tier_labels[res_id - STR_SYN_VID_TIER_BASE];
    if (res_id >= STR_SYN_VID_CODEC_BASE &&
        res_id < STR_SYN_VID_CODEC_BASE + (unsigned)A7R3_VID_CODEC_OPT_COUNT)
        return vid_codec_labels[res_id - STR_SYN_VID_CODEC_BASE];
    if (res_id >= STR_SYN_DCAL_OPT_BASE &&
        res_id < STR_SYN_DCAL_OPT_BASE + (unsigned)A7R3_DCAL_PRESET_COUNT)
        return dcal_opt_labels[res_id - STR_SYN_DCAL_OPT_BASE];
    if (res_id >= STR_SYN_DCAL_LVL_BASE &&
        res_id < STR_SYN_DCAL_LVL_BASE + (unsigned)A7R3_DCAL_SLIDER_STEPS)
        return dcal_lvl_labels[res_id - STR_SYN_DCAL_LVL_BASE];
    if (res_id >= STR_SYN_LUTVIEW_KEY_BASE &&
        res_id < STR_SYN_LUTVIEW_KEY_BASE + (unsigned)A7R3_LUTVIEW_SHORTCUT_COUNT)
        return lutview_key_labels[res_id - STR_SYN_LUTVIEW_KEY_BASE];
    if (res_id >= STR_SYN_LUTVIEW_SIDE_BASE &&
        res_id < STR_SYN_LUTVIEW_SIDE_BASE + (unsigned)A7R3_LUTVIEW_SIDE_COUNT)
        return lutview_side_labels[res_id - STR_SYN_LUTVIEW_SIDE_BASE];
    if (res_id >= STR_SYN_LEXP_OPT_BASE &&
        res_id < STR_SYN_LEXP_OPT_BASE + (unsigned)A7R3_LEXP_PRESET_COUNT)
        return lexp_preset_labels[res_id - STR_SYN_LEXP_OPT_BASE];
    if (res_id >= STR_SYN_LUT_MODE_BASE &&
        res_id < STR_SYN_LUT_MODE_BASE + (unsigned)A7R3_LUT_MODE_COUNT)
        return lut_mode_labels[res_id - STR_SYN_LUT_MODE_BASE];
    if (res_id >= STR_SYN_VID_NR_BASE &&
        res_id < STR_SYN_VID_NR_BASE + (unsigned)A7R3_VID_NR_OPT_COUNT)
        return vid_nr_labels[res_id - STR_SYN_VID_NR_BASE];
    if (res_id >= STR_SYN_VID_DCV_BASE &&
        res_id < STR_SYN_VID_DCV_BASE + (unsigned)A7R3_VID_DCV_OPT_COUNT)
        return vid_dcv_labels[res_id - STR_SYN_VID_DCV_BASE];
    if (res_id >= STR_SYN_VID_CHROMA_BASE &&
        res_id < STR_SYN_VID_CHROMA_BASE + (unsigned)A7R3_VID_CHROMA_OPT_COUNT)
        return vid_chroma_labels[res_id - STR_SYN_VID_CHROMA_BASE];
    if (res_id >= STR_SYN_DEXP_EN_BASE && res_id < STR_SYN_DEXP_EN_BASE + 2u)
        return dexp_en_labels[res_id - STR_SYN_DEXP_EN_BASE];
    if (res_id >= STR_SYN_DEXP_BLEND_BASE &&
        res_id < STR_SYN_DEXP_BLEND_BASE + (unsigned)A7R3_DEXP_BLEND_COUNT)
        return dexp_blend_labels[res_id - STR_SYN_DEXP_BLEND_BASE];
    if (res_id >= STR_SYN_DEXP_GHOST_BASE &&
        res_id < STR_SYN_DEXP_GHOST_BASE + (unsigned)A7R3_DEXP_GHOST_COUNT)
        return dexp_ghost_labels[res_id - STR_SYN_DEXP_GHOST_BASE];
    if (res_id >= STR_SYN_DEXP_QUAL_BASE &&
        res_id < STR_SYN_DEXP_QUAL_BASE + (unsigned)A7R3_DEXP_QUAL_COUNT)
        return dexp_qual_labels[res_id - STR_SYN_DEXP_QUAL_BASE];
    if (res_id >= STR_SYN_DEXP_HK_BASE &&
        res_id < STR_SYN_DEXP_HK_BASE + (unsigned)A7R3_DEXP_HKEY_COUNT)
        return dexp_hk_labels[res_id - STR_SYN_DEXP_HK_BASE];
    if (res_id >= STR_SYN_VID_PRESET_BASE && res_id <= 0x7f0103ffu)
        return a7r3_video_mod_lookup_utf8(res_id);
    if (res_id >= STR_SYN_EV_HOLD_BASE &&
        res_id < STR_SYN_EV_HOLD_BASE + (unsigned)A7R3_EV_HOLD_COUNT)
        return ev_hold_labels[res_id - STR_SYN_EV_HOLD_BASE];

    switch (res_id) {
    case STR_SYN_TAB_TITLE:   return "拓展菜单";
    case STR_SYN_EV_SUB_T:    return "曝光补偿波轮";
    case STR_SYN_EV_SUB_G:    return "进入二级菜单设置屏蔽物理曝光波轮与长按按键+波轮调EV";
    case STR_SYN_EV_SHIELD_T: return "屏蔽物理曝光波轮";
    case STR_SYN_EV_SHIELD_G: return "将物理曝光补偿拨盘输入始终固定为 0";
    case STR_SYN_EV_HOLD_T:   return "长按按键调曝光补偿";
    case STR_SYN_EV_HOLD_G:
        if (!a7r3_ev_dial_is_ready())
            return "未匹配固件曝光补偿接口，当前不可用";
        if (!a7r3_input_get_ev_dial_shield())
            return "请先开启「屏蔽物理曝光波轮」后启用此功能";
        return "长按此键并转动前后波轮或正面转盘调节曝光补偿，松开即恢复";
    case STR_SYN_DUAL_HUD_T:  return "DISP同显增强";
    case STR_SYN_DUAL_HUD_G:
        if (!a7r3_dual_hud_has_payload())
            return "未加载运行期双显载荷，当前为透传模式";
        return a7r3_dual_hud_has_v2()
            ? "水平仪页保留全信息+直方图，直方图页同显水平仪"
            : "在电子水平仪模式下同步显示实时直方图";
    case STR_SYN_PB_FOCUS_T:  return "相册显示焦点位置";
    case STR_SYN_PB_FOCUS_G:  return "回放照片时在画面上叠加标注对焦点位置";
    case STR_SYN_PB_SMALL:    return "小";
    case STR_SYN_PB_LARGE:    return "大";
    case STR_SYN_TOUCH_T:     return "菜单触摸控制";
    case STR_SYN_TOUCH_G:     return "开启后支持菜单触摸、左右滑动翻页与回放双指缩放";
    case STR_SYN_SFX_EN_T:    return "快门自定义音效";
    case STR_SYN_SFX_EN_G:    return "设置自定义快门音在机械快门或电子快门下的触发模式";
    case STR_SYN_SFX_MODE_OFF:   return "关闭";
    case STR_SYN_SFX_MODE_MECH:  return "机械快门启用";
    case STR_SYN_SFX_MODE_ESHUT: return "电子快门启用";
    case STR_SYN_SFX_MODE_BOTH:  return "均启用";
    case STR_SYN_SFX_VOL_T:   return "快门音效音量";
    case STR_SYN_SFX_VOL_G:   return "调节机身扬声器播放自定义快门音的音量";
    case STR_SYN_SFX_PREV_T:  return "试听当前快门音效";
    case STR_SYN_SFX_PREV_G:  return "立即通过机身扬声器试听当前选择的快门音效";
    case STR_SYN_SFX_SEL_T:   return "选择快门音效";
    case STR_SYN_SFX_SEL_G:   return "选择内置或内存卡 /SHUTTER_SFX/ 目录中的 WAV 音效";
    case STR_SYN_SFX_SCAN_T:  return "刷新SD卡音效列表";
    case STR_SYN_SFX_SCAN_G:  return "重新扫描卡1/卡2 /SHUTTER_SFX/ 下的 PCM WAV 文件";
    case STR_SYN_SFX_SCAN_DONE: {
        int in_popup = any_popup_open();
        if (in_popup) {
            if (g_scan_popup_msg[0] == '\0')
                format_scan_strings(a7r3_shutter_sfx_sd_count());
            return g_scan_popup_msg;
        }
        format_scan_strings(a7r3_shutter_sfx_sd_count());
        return g_scan_row_msg;
    }
    case STR_SYN_SFX_SCAN_OK: return "确定";
    case STR_SYN_LUT_SCAN_DONE: {
        int cnt = a7r3_lut_count() - 1;
        int in_popup = any_popup_open();
        format_lut_scan_strings(cnt);
        return in_popup ? g_lut_scan_popup_msg : g_lut_scan_row_msg;
    }
    case STR_SYN_LUT_SCAN_OK: return "确定";
    case STR_SYN_LUT_SEL_T:   return "自定义 LUT 风格";
    case STR_SYN_LUT_SEL_G:
        return a7r3_lut_is_ready()
            ? "在取景与直出JPEG实时应用 SD 卡 /LUT/ 或 /ZVC/ 滤镜包 (.zplook/.bin)"
            : "未加载 a7r3_fl4.ko 内核模块，当前不可用";
    case STR_SYN_LUT_STR_T:   return "LUT 强度";
    case STR_SYN_LUT_STR_G:
        return a7r3_lut_is_ready() ? "调整当前 LUT 与原厂色彩的混合强度 (10%-200%)" : "未加载 a7r3_fl4.ko 内核模块，当前不可用";
    case STR_SYN_LUT_CON_T:   return "LUT 对比度";
    case STR_SYN_LUT_CON_G:
        return a7r3_lut_is_ready() ? "调整 LUT 色调对比度微调 (-6 至 +6)" : "未加载 a7r3_fl4.ko 内核模块，当前不可用";
    case STR_SYN_LUT_SAT_T:   return "LUT 饱和度";
    case STR_SYN_LUT_SAT_G:
        return a7r3_lut_is_ready() ? "调整 LUT 色彩饱和度微调 (-6 至 +6)" : "未加载 a7r3_fl4.ko 内核模块，当前不可用";
    case STR_SYN_LUT_FADE_T:  return "LUT 褪色";
    case STR_SYN_LUT_FADE_G:
        return a7r3_lut_is_ready() ? "提升暗部黑位营造胶片褪色感 (0 至 9)" : "未加载 a7r3_fl4.ko 内核模块，当前不可用";
    case STR_SYN_LUT_SCAN_T:  return "刷新SD卡LUT包";
    case STR_SYN_LUT_SCAN_G:
        return a7r3_lut_is_ready() ? "扫描卡1/卡2 /LUT/ 与 /ZVC/ 下的 .zplook 与 .bin 滤镜包" : "未加载 a7r3_fl4.ko 内核模块，当前不可用";
    case STR_SYN_LUT_HL_T:    return "LUT 高光";
    case STR_SYN_LUT_HL_G:
        return a7r3_lut_is_ready() ? "微调 LUT 曲线高光压缩或提亮 (-6 至 +6)" : "未加载 a7r3_fl4.ko 内核模块，当前不可用";
    case STR_SYN_LUT_SH_T:    return "LUT 阴影";
    case STR_SYN_LUT_SH_G:
        return a7r3_lut_is_ready() ? "微调 LUT 曲线暗部提亮或压暗 (-6 至 +6)" : "未加载 a7r3_fl4.ko 内核模块，当前不可用";
    case STR_SYN_LUT_PACK_T:  return "切换 LUT 包";
    case STR_SYN_LUT_PACK_G:
        return a7r3_lut_is_ready() ? "在 SD 卡 /LUT/、/ZVC/ 或内置多个滤镜包之间即时切换" : "未加载 a7r3_fl4.ko 内核模块，当前不可用";
    case STR_SYN_LUT_SUB_T:   return "自定义 LUT 设置";
    case STR_SYN_LUT_SUB_G:
        return a7r3_lut_is_ready() ? "进入二级菜单选择 LUT 风格与风格包、微调色调参数并配置实时浮窗" : "未加载 a7r3_fl4.ko 内核模块，当前不可用";
    case STR_SYN_SFX_SUB_T:   return "快门音效设置";
    case STR_SYN_SFX_SUB_G:   return "进入二级菜单设置自定义快门音开关、音效选择、音量、试听与扫描";
    case STR_SYN_BULB14_T:    return "B门 14-bit RAW";
    case STR_SYN_BULB14_G:
        return a7r3_bulb14_is_ready()
            ? "纯内存解锁 B 门 14-bit RAW（长曝降噪开自动回落 12-bit）"
            : "未加载 a7r3_fl4.ko 内核模块，当前不可用";
    case STR_SYN_ASPECT43_T:  return "原生 4:3 画幅";
    case STR_SYN_ASPECT43_G:
        return a7r3_aspect43_is_ready()
            ? "纯内存解锁原生 4:3 画幅及 JPEG 尺寸（不含 1:1，断电恢复）"
            : "未加载 a7r3_fl4.ko 内核模块，当前不可用";
    case STR_SYN_WIFI5G_T:    return "5Ghz WiFi";
    case STR_SYN_WIFI5G_G:
        return a7r3_wifi5g_is_ready()
            ? "免重启切 5GHz 热点并解锁 SDIO 聚合加速与高清无线图传（修改后重开传输生效）"
            : "未找到无线服务库，当前不可用";
    case STR_SYN_MASK_T:            return "实时取景画幅遮罩";
    case STR_SYN_MASK_G:            return "在实时取景画面叠加 4:3、1:1 或 2.35:1 构图遮罩";
    case STR_SYN_MASK_43:           return "4:3";
    case STR_SYN_MASK_11:           return "1:1";
    case STR_SYN_MASK_235:          return "2.35:1";
    case STR_SYN_MASK_STYLE_T:      return "遮罩显示样式";
    case STR_SYN_MASK_STYLE_G:      return "设置画幅遮罩的显示风格：半透明黑边、纯黑遮罩或仅显示框线";
    case STR_SYN_MASK_STYLE_SEMI:   return "半透明";
    case STR_SYN_MASK_STYLE_SOLID:  return "纯黑";
    case STR_SYN_MASK_STYLE_LINE:   return "仅框线";
    case STR_SYN_RESET_T:     return "恢复全部默认设置";
    case STR_SYN_RESET_G:     return "将拓展菜单所有增强开关与音效选项恢复为默认关闭";
    case STR_SYN_VOL_LOW:     return "低";
    case STR_SYN_VOL_MID:     return "中";
    case STR_SYN_VOL_HIGH:    return "高";
    case STR_SYN_FB_SUB_T:    return "包围对焦设置";
    case STR_SYN_FB_SUB_G:    return "进入二级菜单设置包围对焦张数、步幅、方向、间隔并启动拍摄";
    case STR_SYN_FB_START_T:
        return a7r3_focus_bracket_is_running() ? "停止包围对焦" : "开始包围对焦";
    case STR_SYN_FB_START_G:
        return "返回取景页并提示等待按快门，对好焦点按快门后自动开始包围对焦";
    case STR_SYN_FB_SHOTS_T:  return "拍摄张数";
    case STR_SYN_FB_SHOTS_G:  return "设置包围对焦序列的最大拍摄张数 (到限位自动停机)";
    case STR_SYN_FB_STEP_T:   return "对焦步幅";
    case STR_SYN_FB_STEP_G:   return "设置每两张照片之间步进马达移动的步数 (1 至 10 步)";
    case STR_SYN_FB_DIR_T:    return "步进方向";
    case STR_SYN_FB_DIR_G:    return "设置对焦点移动方向：由近到远、由远到近，或围绕当前焦点前后等量包围（围绕模式仅奇数张）";
    case STR_SYN_FB_DIR_FAR:  return "近 -> 远";
    case STR_SYN_FB_DIR_NEAR: return "远 -> 近";
    case STR_SYN_FB_DIR_AROUND: return "围绕焦点";
    case STR_SYN_FB_RET_T:    return "拍完回原点";
    case STR_SYN_FB_RET_G:    return "拍摄结束后自动退回起始焦点并恢复原对焦模式";
    case STR_SYN_FB_GRP_T:    return "照片以组显示";
    case STR_SYN_FB_GRP_G:    return "将同一次包围对焦拍摄的照片合并为原生连拍组（需开启相机连拍组显示）";
    case STR_SYN_FB_HUD_T:    return "拍摄时状态常驻";
    case STR_SYN_FB_HUD_G:    return "开始拍摄后自动显示张数计数并保持到拍摄结束（关闭则仅用短暂提示）";
    case STR_SYN_FB_KEY_T:    return "浮窗快捷键";
    case STR_SYN_FB_KEY_G:    return "设置在取景器长按哪个按键打开/关闭包围对焦浮窗（长按切换）";
    case STR_SYN_FB_OPEN_T:   return "打开包围对焦浮窗";
    case STR_SYN_FB_OPEN_G:   return "退出设置菜单并打开包围对焦侧栏（也可用长按快捷键唤出）";
    case STR_SYN_VID_SUB_T:   return "视频增强设置";
    case STR_SYN_VID_SUB_G:
        return (a7r3_video_mod_is_ready() || a7r3_video_mod_nr_is_ready() ||
                a7r3_video_mod_dcv_is_ready() || a7r3_frame_mask_rec_frame_is_ready())
            ? "设置高码率、1080p 超采、关闭录影降噪、DCV 柔和去马赛克与录制红框提示"
            : "未加载 a7r3_fl4.ko 内核模块，当前不可用";
    case STR_SYN_REC_FRAME_T: return "录制红框提示";
    case STR_SYN_REC_FRAME_G:
        return a7r3_frame_mask_rec_frame_is_ready()
            ? "视频录制时在屏幕外圈叠加半透明红色提示框（支持与画幅遮罩同时开启）"
            : "未匹配录像状态接口，当前不可用";
    case STR_SYN_VID_CHROMA_T: return "色度与位深";
    case STR_SYN_VID_CHROMA_G:
        return a7r3_video_mod_is_ready()
            ? "4K / 1080p 均生效：H.264 4:2:2 8-bit 或伪 10-bit 编码（切换后需切一次模式或分辨率生效；需开启视频增强）"
            : "未加载 a7r3_fl4.ko 内核模块，当前不可用";
    case STR_SYN_VID_NR_T:    return "录影降噪控制";
    case STR_SYN_VID_NR_G:
        return a7r3_video_mod_nr_is_ready()
            ? "关闭视频机内时域/空间涂抹降噪（仅影响录影，进入摄像模式即生效）"
            : "未加载新版 a7r3_fl4.ko 内核模块，当前不可用";
    case STR_SYN_VID_DCV_T:   return "DCV 柔和去马赛克";
    case STR_SYN_VID_DCV_G:
        return a7r3_video_mod_dcv_is_ready()
            ? "纯内存挂接减半的 /usr/sabin 锐化表以减轻边缘数码硬边（重进摄像模式生效）"
            : "DCV 表挂载模块未就绪";
    case STR_SYN_RLCD60_T:    return "机背屏 60fps 取景";
    case STR_SYN_RLCD60_G:
        return a7r3_rear_lcd60_is_ready()
            ? "「显示质量=高」时解锁机背 LCD 60fps 实时取景（EVF 仍保持高质量，纯内存）"
            : "未找到 viewUnified2/libObj 备份读取符号，当前不可用";
    case STR_SYN_VID_EN_T:    return "记录设置扩展选项";
    case STR_SYN_VID_EN_G:
        return a7r3_video_mod_is_ready()
            ? "开启后在「记录设置」追加 150M/200M/100M/超采选项，不覆盖原厂选项"
            : "未加载 a7r3_fl4.ko 内核模块，当前不可用";
    case STR_SYN_VID_OS_T:    return "1080p 超采策略";
    case STR_SYN_VID_OS_G:    return "设置选择「超采」选项时使用的传感器读取模式（最高 30p，S35 为 5.2K 超采）";
    case STR_SYN_VID_GOP_T:   return "GOP 关键帧间隔";
    case STR_SYN_VID_GOP_G:   return "缩短 XAVC S 视频 GOP 帧间间隔以增强细节与抗闪烁能力（对原厂选项同样可选）";
    case STR_SYN_VID_TIER_T:  return "高码率上限";
    case STR_SYN_VID_CODEC_T: return "视频编码";
    case STR_SYN_VID_CODEC_G: return "4K XAVC S 录制改为 H.265 (60 Mbps, hvc1 MP4)；机内回放暂不支持，请在电脑播放。需先开启视频增强总开关。";
    case STR_SYN_VID_TIER_G:  return "设置 4K 扩展高码率档位上限（250M 极限档建议使用高速 UHS-II 卡）";
    case STR_SYN_DCAL_SUB_T:  return "机背屏幕校色";
    case STR_SYN_DCAL_SUB_G:
        return a7r3_display_cal_is_ready()
            ? "进入二级菜单调整预设、色温/色调/RGB 手动校色、实时浮窗与 SD 卡保存"
            : "无法映射 VPH 屏幕校色寄存器，当前不可用";
    case STR_SYN_DCAL_T:      return "校色预设方案";
    case STR_SYN_DCAL_G:
        return a7r3_display_cal_is_ready()
            ? "在原厂默认、4 档常用预设或「手动自定义」之间即时切换（EVF 自动跳过）"
            : "无法映射 VPH 屏幕校色寄存器，当前不可用";
    case STR_SYN_DCAL_LIVE_T: return "打开实时校色浮窗";
    case STR_SYN_DCAL_LIVE_G:
        return a7r3_display_cal_is_ready()
            ? "返回画面并打开 1/4 屏侧边校色浮窗（Fn 一键对比原厂，OK 确认，MENU 取消）"
            : "无法映射 VPH 屏幕校色寄存器，当前不可用";
    case STR_SYN_DCAL_TEMP_T:  return "色温 (冷-暖)";
    case STR_SYN_DCAL_TEMP_G:  return "调节机背屏白点冷暖偏移 (-10 偏冷蓝 至 +10 偏暖黄)";
    case STR_SYN_DCAL_TINT_T:  return "色调 (绿-品红)";
    case STR_SYN_DCAL_TINT_G:  return "校正机背屏偏绿/偏品红 (-10 偏绿 至 +10 偏品红)";
    case STR_SYN_DCAL_SAT_T:   return "屏幕饱和度";
    case STR_SYN_DCAL_SAT_G:   return "调节机背屏色彩鲜艳度 (-10 降低 至 +10 增强，不影响灰阶)";
    case STR_SYN_DCAL_HUE_T:   return "屏幕色相";
    case STR_SYN_DCAL_HUE_G:   return "整体旋转色彩角度微调肤色 (-10 至 +10)";
    case STR_SYN_DCAL_RGAIN_T: return "红通道增益 (R)";
    case STR_SYN_DCAL_RGAIN_G: return "独立微调红色通道增益 (-10 至 +10)";
    case STR_SYN_DCAL_GGAIN_T: return "绿通道增益 (G)";
    case STR_SYN_DCAL_GGAIN_G: return "独立微调绿色通道增益 (-10 至 +10)";
    case STR_SYN_DCAL_BGAIN_T: return "蓝通道增益 (B)";
    case STR_SYN_DCAL_BGAIN_G: return "独立微调蓝色通道增益 (-10 至 +10)";
    case STR_SYN_DCAL_SAVE_T:  return "保存到 SD 卡";
    case STR_SYN_DCAL_SAVE_G:  return "将拓展菜单与屏幕校色参数写入 SD 卡 A7R3EXT\\CONFIG.CFG，下次启动自动加载";
    case STR_SYN_DCAL_RESET_T: return "重置屏幕校色";
    case STR_SYN_DCAL_RESET_G: return "将屏幕校色预设与全部手动微调清零并恢复原厂屏幕色彩";
    case STR_SYN_DCAL_KEY_T:   return "实时浮窗快捷键";
    case STR_SYN_DCAL_KEY_G:
        return a7r3_display_cal_is_ready()
            ? "设置取景时按住 Fn/MENU/C1~C4 键 0.45 秒唤出屏幕校色浮窗（短按原功能不变）"
            : "无法映射 VPH 屏幕校色寄存器，当前不可用";
    case STR_SYN_DCAL_SIDE_T:  return "浮窗显示位置";
    case STR_SYN_DCAL_SIDE_G:
        return a7r3_display_cal_is_ready()
            ? "选择实时屏幕校色侧边浮窗停靠在屏幕左侧或右侧"
            : "无法映射 VPH 屏幕校色寄存器，当前不可用";
    case STR_SYN_DCAL_S1_T:    return "半按快门退出浮窗";
    case STR_SYN_DCAL_S1_G:
        return a7r3_display_cal_is_ready()
            ? "开启时半按快门(S1)对焦并确认退出浮窗；关闭时保持浮窗常驻边调边拍"
            : "无法映射 VPH 屏幕校色寄存器，当前不可用";
    case STR_SYN_PERF_T:      return "UI 60fps 加速";
    case STR_SYN_PERF_G:
        return a7r3_perf_fix_is_ready()
            ? "解除菜单 30fps 锁定并缩短过场动画与按键连发延迟，提升操作跟手度"
            : "未找到 libObj UI 帧步长符号，当前不可用";
    case STR_SYN_LUTVIEW_OPEN_T: return "打开实时 LUT 浮窗";
    case STR_SYN_LUTVIEW_OPEN_G:
        return (a7r3_lut_is_ready() && a7r3_lut_view_is_ready())
            ? "返回取景并打开 1/4 屏 LUT 侧边浮窗（竖排显示 6 项微调，OK 确认，MENU 取消）"
            : "需加载 a7r3_fl4.ko 且帧缓冲浮窗就绪后可用";
    case STR_SYN_LUTVIEW_KEY_T: return "实时浮窗快捷键";
    case STR_SYN_LUTVIEW_KEY_G:
        return (a7r3_lut_is_ready() && a7r3_lut_view_is_ready())
            ? "设置取景时按住 Fn/MENU/C1~C4 键 0.45 秒唤出 LUT 浮窗（短按原功能不受影响）"
            : "需加载 a7r3_fl4.ko 且帧缓冲浮窗就绪后可用";
    case STR_SYN_LUTVIEW_SIDE_T: return "浮窗显示位置";
    case STR_SYN_LUTVIEW_SIDE_G:
        return (a7r3_lut_is_ready() && a7r3_lut_view_is_ready())
            ? "选择实时 LUT 侧边浮窗停靠在屏幕左侧或右侧"
            : "需加载 a7r3_fl4.ko 且帧缓冲浮窗就绪后可用";
    case STR_SYN_LUTVIEW_S1_T: return "半按快门退出浮窗";
    case STR_SYN_LUTVIEW_S1_G:
        return (a7r3_lut_is_ready() && a7r3_lut_view_is_ready())
            ? "开启时半按快门(S1)对焦并确认退出浮窗；关闭时保持浮窗常驻边调边拍"
            : "需加载 a7r3_fl4.ko 且帧缓冲浮窗就绪后可用";
    case STR_SYN_STAPLE_T:     return "STAPLE 追踪增强";
    case STR_SYN_STAPLE_G:
        return a7r3_staple_track_is_ready()
            ? "用相关滤波+颜色直方图替换原厂 BT 追踪（提升复杂背景/遮挡防跟丢，纯内存可随时还原）"
            : "未加载支持 STAPLE 的 a7r3_fl4.ko 内核模块，当前不可用";
    case STR_SYN_CFG_AUTO_T:   return "自动保存设置到卡";
    case STR_SYN_CFG_AUTO_G:   return "修改拓展菜单任意参数约 1.5 秒后自动写入 SD 卡 A7R3EXT\\CONFIG.CFG";
    case STR_SYN_CFG_SAVE_T:   return "立即保存全部设置";
    case STR_SYN_CFG_SAVE_G:   return "立刻将拓展菜单全部当前设置保存到 SD 卡 A7R3EXT\\CONFIG.CFG";
    case STR_SYN_PBE_SUB_T:    return "相册显示增强";
    case STR_SYN_PBE_SUB_G:    return "进入二级菜单设置相册对焦点显示与二维亮度波形图";
    case STR_SYN_PBWAVE_T:          return "相册显示波形图";
    case STR_SYN_PBWAVE_G:          return "相册 DISP 循环新增独立示波器页(无文字遮挡)；单击切换模式，双击放大/退出";
    case STR_SYN_PBWAVE_LUMA:       return "亮度波形";
    case STR_SYN_PBWAVE_PARADE:     return "RGB 分量图";
    case STR_SYN_PBWAVE_WAVEVEC:    return "波形 + 矢量图";
    case STR_SYN_PBWAVE_FALSECOLOR: return "伪色曝光图";
    case STR_SYN_LVWAVE_T:          return "实时取景示波器";
    case STR_SYN_LVWAVE_G:          return "取景画面实时叠加示波器/伪色(320x213直读)；单击小窗切换模式，双击放大/退出";
    case STR_SYN_LVWAVE_LUMA:       return "实时亮度波形";
    case STR_SYN_LVWAVE_PARADE:     return "实时 RGB 分量图";
    case STR_SYN_LVWAVE_WAVEVEC:    return "实时波形 + 矢量图";
    case STR_SYN_LVWAVE_FALSECOLOR: return "实时伪色曝光图";
    case STR_SYN_DEXP_SUB_T:        return "机内双重曝光";
    case STR_SYN_DEXP_SUB_G:        return "仅合成 JPEG（保留 RAW）；仅在单拍且开启 JPEG 时允许启用，纯 C 软解软编零重启风险";
    case STR_SYN_DEXP_EN_T:         return "双重曝光开关";
    case STR_SYN_DEXP_EN_G: {
        int reason = 0;
        if (a7r3_dexp_get_state() == A7R3_DEXP_ST_WAIT_SHOT2) return "已拍第1张，正在显示重影，请拍第2张合成";
        if (a7r3_dexp_get_state() == A7R3_DEXP_ST_BUSY)       return "正在软解/合成 JPEG，请稍候...";
        if (!a7r3_dexp_can_enable(&reason)) {
            if (reason == A7R3_DEXP_GATE_DRIVE)   return "不可用：请先切换到单拍模式";
            if (reason == A7R3_DEXP_GATE_NO_JPEG) return "不可用：当前为纯 RAW，请开启 JPEG";
            return "不可用：模块未就绪";
        }
        return "拍第1张后自动叠加重影，拍第2张生成 DXP_XXXX.JPG";
    }
    case STR_SYN_DEXP_BLEND_T:      return "混合模式";
    case STR_SYN_DEXP_BLEND_G:      return "选择两张 JPEG 的 32 位整数 SWAR 混合方式（Add/Screen 自动保持色度中性）";
    case STR_SYN_DEXP_GHOST_T:      return "重影透明度";
    case STR_SYN_DEXP_GHOST_G:      return "拍摄第2张时在取景画面叠加的第1张半透明参考图透明度";
    case STR_SYN_DEXP_QUAL_T:       return "合成 JPEG 画质";
    case STR_SYN_DEXP_QUAL_G:       return "输出 DXP_XXXX.JPG 的压缩质量（保留第1张 EXIF，不覆盖原图与 RAW）";
    case STR_SYN_DEXP_CLR_T:        return "清除第1张";
    case STR_SYN_DEXP_CLR_G:        return "放弃当前缓存的第1张并释放 84 MB 内存，重新开始";
    case STR_SYN_DEXP_BR_T:         return "查看合成图";
    case STR_SYN_DEXP_BR_G:         return "打开微型浏览器查看双重曝光合成的 JPEG（也可点击取景浮窗直接进入）";
    case STR_SYN_DEXP_HK_T:         return "长按隐藏叠影";
    case STR_SYN_DEXP_HK_G:         return "按住此键暂时隐藏第1张重影便于构图，松开恢复显示";
    case STR_SYN_RADIAL_SHORTCUT_T: return "圆盘菜单快捷键";
    case STR_SYN_RADIAL_SHORTCUT_G: return "设置在取景器长按哪个按键呼出圆盘菜单（Fn/MENU/C1~C4，长按 0.45s）";
    case STR_SYN_LIRO_MENU_T:   return "插灯曝光模拟";
    case STR_SYN_LIRO_MENU_G:
        return "开:插TTL灯时取景亮度随快门/光圈/ISO变化，闪光/TTL/HSS正常；关:恢复原厂插灯固定曝光";
    case STR_SYN_LEXP_T:       return "扩展长曝档位";
    case STR_SYN_LEXP_G:
        return a7r3_long_exp_is_ready()
            ? "M档在30\"与BULB间插入定时长曝档位，单按快门自动定时结束B门（再按可取消）"
            : "未找到 viewUnified2 快门控制符号，当前不可用";
    case STR_SYN_LUT_MODE_T:   return "影调模式/PP叠加";
    case STR_SYN_LUT_MODE_G:
        return (a7r3_lut_get_caps() & 4)
            ? "经典:仅创意; 相对:保DRO; 叠加PP:支持Cine/709; 全PP+Log:自动匹配S-Log/HLG包"
            : ((a7r3_lut_get_caps() & 1)
                ? "经典:仅创意风格; 相对:保DRO/底色; 叠加PP:支持Cine等PP(需更新FL4解锁Log)"
                : "需加载新版 a7r3_fl4.ko 后支持相对影调与 PP/Log 叠加");
    default:                  return NULL;
    }
}

__attribute__((noinline))
static int tab7_popup_open_hook(void *popup, void *open_info, void *node)
{
    if (popup)
        g_last_popup = popup;
    a7r3_log_hex("SDK_TAB7_POPUP_HIT=",
                 (unsigned long)(node == NODE_SFX_SCAN ? 2u : (node == NODE_SFX_SEL ? 1u : 0u)));
    if (node == NODE_SFX_SCAN || node == NODE_LUT_SCAN) {
        int rc;
        if (node == NODE_SFX_SCAN) {
            int cnt = a7r3_shutter_sfx_rescan_sd_sync();
            format_scan_strings(cnt);
        } else {
            int cnt = a7r3_lut_rescan_sd_sync();
            format_lut_scan_strings(cnt);
        }
        g_scan_popup_opening = 1;
        a7r3_dsb();
        rc = g_real_popup_open(popup, open_info, node);
        g_scan_popup_opening = 0;
        a7r3_dsb();
        return rc;
    }
    if (node == NODE_SFX_SEL && a7r3_shutter_sfx_sd_count() == 0) {
        int cnt = a7r3_shutter_sfx_rescan_sd_sync();
        format_scan_strings(cnt);
    }
    if (node == NODE_LUT_SEL && a7r3_lut_count() <= 1) {
        int cnt = a7r3_lut_rescan_sd_sync();
        format_lut_scan_strings(cnt);
    }
    a7r3_aspect43_on_popup_open(node);
    a7r3_video_mod_on_popup_open(node);
    return g_real_popup_open(popup, open_info, node);
}

__attribute__((noinline))
static void tab7_text_setstr_hook(void *sprite, unsigned res_id)
{
    if (res_id >= STR_SYN_BASE && res_id <= 0x7f0105ffu && g_real_text_setstr_cstr) {
        const char *utf8 = lookup_synthetic_utf8(res_id);
        if (utf8) {
            g_text_hits++;
            g_real_text_setstr_cstr(sprite, utf8);
            return;
        }
    }
    g_real_text_setstr_id(sprite, res_id);
}

/* =========================================================================
 * Hook 2: PAS_MenuListTab layout update -> place reserved 7th tab widget
 * ========================================================================= */

__attribute__((noinline))
static int tab7_mlt_update_hook(void *self)
{
    int rc = g_real_mlt_update(self);
    if (self)
        g_last_mlt = self;
    if (self && g_mlt_place_wgt) {
        int tab_cnt = *(const int *)((const uint8_t *)self + VU2_MLT_TAB_COUNT_OFF);
        if (g_mlt_get_row_cnt) {
            int cur_cat = *(const int *)((const uint8_t *)self + 0x1d4u);
            int cur_page = *(const int *)((const uint8_t *)self + 0x1d8u);
            int row_cnt = g_mlt_get_row_cnt(self, cur_cat, cur_page);
            a7r3_menu_touch_notify_mlt(self, cur_cat, cur_page, row_cnt);
        }
        if (tab_cnt >= 7) {
            static const int16_t rect_tab6[4] = { 533, 0, 91, 66 };
            int16_t rect_bar6[4] = { 533, 0, 91, 66 };
            void *w_icon = (void *)((uint8_t *)self + VU2_MLT_TAB6_ICON_OFF);
            void *w_bar  = (void *)((uint8_t *)self + VU2_MLT_TAB6_BAR_OFF);
            void *w_bg   = (void *)((uint8_t *)self + VU2_MLT_TAB_BG_OFF);

            if (g_icon_set_scaling)
                g_icon_set_scaling(w_icon, 1);
            if (g_icon_set_filter)
                g_icon_set_filter(w_icon, 1);
            g_mlt_place_wgt(self, w_icon, rect_tab6, 1);

            if (g_tab7_fg_w > 0u && g_tab7_fg_w <= 160u &&
                g_tab7_fg_h > 0u && g_tab7_fg_h <= 100u) {
                rect_bar6[0] = (int16_t)(533 + ((91 - (int)g_tab7_fg_w) / 2));
                rect_bar6[1] = (int16_t)((66 - (int)g_tab7_fg_h) / 2);
                rect_bar6[2] = (int16_t)g_tab7_fg_w;
                rect_bar6[3] = (int16_t)g_tab7_fg_h;
            }
            if (g_icon_set_scaling)
                g_icon_set_scaling(w_bar, 0);
            g_mlt_place_wgt(self, w_bar, rect_bar6, 1);

            if (a7r3_pm_readable(w_bg, 4u)) {
                const unsigned long *vt = (const unsigned long *)(uintptr_t)(*(const unsigned long *)w_bg);
                if (vt && a7r3_pm_readable(vt, (GEN_ICON_SET_IMG_VT_IDX + 1u) * 4u)) {
                    gen_icon_set_img_fn set_img = (gen_icon_set_img_fn)vt[GEN_ICON_SET_IMG_VT_IDX];
                    if (set_img)
                        set_img(w_bg, SONY_TAB_BG_6TAB, 0);
                }
            }
            g_mlt_hits++;
        }
    }
    return rc;
}

/* =========================================================================
 * Hook 3: CmnViewProcessDataMgr vtable -> pure-RAM get/set/disable/exec
 * ========================================================================= */

static int is_ext_proc(int proc_id)
{
    return proc_id >= PROC_ID_EXT_BASE && proc_id <= PROC_ID_EXT_MAX;
}

static int is_lut_proc(int proc_id)
{
    return (proc_id >= PROC_ID_EXT_LUT_SELECT && proc_id <= PROC_ID_EXT_LUT_RESCAN) ||
           (proc_id >= PROC_ID_EXT_LUT_HIGHLIGHTS && proc_id <= PROC_ID_EXT_LUT_PACK) ||
           proc_id == PROC_ID_EXT_LUT_SUBMENU ||
           proc_id == PROC_ID_EXT_LUT_MODE;
}

static int is_fb_proc(int proc_id)
{
    return (proc_id >= PROC_ID_EXT_FB_SUBMENU && proc_id <= PROC_ID_EXT_FB_GROUP) ||
           (proc_id >= PROC_ID_EXT_FB_HUD && proc_id <= PROC_ID_EXT_FB_VIEW_OPEN);
}

static int is_vid_proc_grayout(int proc_id)
{
    if (proc_id == PROC_ID_EXT_VID_SUBMENU) {
        return (!a7r3_video_mod_is_ready() &&
                !a7r3_video_mod_nr_is_ready() &&
                !a7r3_video_mod_dcv_is_ready() &&
                !a7r3_frame_mask_rec_frame_is_ready()) ? 1 : 0;
    }
    if (proc_id == PROC_ID_EXT_VID_NR_MODE)
        return a7r3_video_mod_nr_is_ready() ? 0 : 1;
    if (proc_id == PROC_ID_EXT_VID_DCV)
        return a7r3_video_mod_dcv_is_ready() ? 0 : 1;
    if (proc_id == PROC_ID_EXT_REC_FRAME)
        return a7r3_frame_mask_rec_frame_is_ready() ? 0 : 1;
    if ((proc_id >= PROC_ID_EXT_VID_ENABLE && proc_id <= PROC_ID_EXT_VID_CODEC) ||
        proc_id == PROC_ID_EXT_VID_CHROMA)
        return a7r3_video_mod_is_ready() ? 0 : 1;
    return 0;
}

__attribute__((noinline))
static int mgr_get_value_hook(void *mgr, int proc_id, int *out_val)
{
    g_last_native_mgr = mgr;
    if (proc_id == PROC_ID_MOVIE_RECORDING_SETTING && a7r3_video_mod_get_enabled())
        return a7r3_video_mod_mgr_get_value(mgr, g_real_get_value, g_real_is_disable_val, out_val);
    if (is_ext_proc(proc_id)) {
        g_mgr_hits++;
        if (!out_val)
            return 0;
        switch (proc_id) {
        case PROC_ID_EXT_EV_SHIELD:
            *out_val = a7r3_input_get_ev_dial_shield() ? 0 : 1;
            return 1;
        case PROC_ID_EXT_DUAL_HUD:
            *out_val = a7r3_dual_hud_get_enabled() ? 0 : 1;
            return 1;
        case PROC_ID_EXT_PB_FOCUS:
            *out_val = a7r3_pb_focus_get_mode();
            return 1;
        case PROC_ID_EXT_PB_WAVE:
            *out_val = a7r3_pb_wave_get_mode();
            return 1;
        case PROC_ID_EXT_LV_WAVE:
            *out_val = a7r3_lv_wave_get_mode();
            return 1;
        case PROC_ID_EXT_DEXP_ENABLE:
            *out_val = a7r3_dexp_get_enabled() ? 1 : 0;
            return 1;
        case PROC_ID_EXT_DEXP_BLEND:
            *out_val = a7r3_dexp_get_blend_mode();
            return 1;
        case PROC_ID_EXT_DEXP_GHOST:
            *out_val = a7r3_dexp_get_ghost_idx();
            return 1;
        case PROC_ID_EXT_DEXP_QUALITY:
            *out_val = a7r3_dexp_get_quality_idx();
            return 1;
        case PROC_ID_EXT_DEXP_HIDEKEY:
            *out_val = a7r3_dexp_get_hide_key();
            return 1;
        case PROC_ID_EXT_RADIAL_SHORTCUT:
            *out_val = a7r3_radial_menu_get_shortcut();
            return 1;
        case PROC_ID_EXT_MENU_TOUCH:
            *out_val = a7r3_menu_touch_get_enabled() ? 0 : 1;
            return 1;
        case PROC_ID_EXT_SFX_ENABLE:
            *out_val = a7r3_shutter_sfx_get_mode();
            return 1;
        case PROC_ID_EXT_SFX_VOL:
            *out_val = a7r3_shutter_sfx_get_volume();
            return 1;
        case PROC_ID_EXT_SFX_SELECT:
            *out_val = a7r3_shutter_sfx_get_selected();
            return 1;
        case PROC_ID_EXT_SFX_RESCAN:
            *out_val = 0;
            return 1;
        case PROC_ID_EXT_FRAME_MASK:
            *out_val = a7r3_frame_mask_get_ratio();
            return 1;
        case PROC_ID_EXT_FRAME_MASK_STYLE:
            *out_val = a7r3_frame_mask_get_style();
            return 1;
        case PROC_ID_EXT_LUT_SELECT:
            *out_val = a7r3_lut_get_selected();
            return 1;
        case PROC_ID_EXT_LUT_STRENGTH:
            *out_val = a7r3_lut_get_strength();
            return 1;
        case PROC_ID_EXT_LUT_CONTRAST:
            *out_val = a7r3_lut_get_contrast();
            return 1;
        case PROC_ID_EXT_LUT_SAT:
            *out_val = a7r3_lut_get_sat();
            return 1;
        case PROC_ID_EXT_LUT_FADE:
            *out_val = a7r3_lut_get_fade();
            return 1;
        case PROC_ID_EXT_LUT_RESCAN:
            *out_val = 0;
            return 1;
        case PROC_ID_EXT_BULB14:
            *out_val = a7r3_bulb14_get_enabled() ? 0 : 1;
            return 1;
        case PROC_ID_EXT_ASPECT43:
            *out_val = a7r3_aspect43_get_enabled() ? 0 : 1;
            return 1;
        case PROC_ID_EXT_WIFI5G:
            *out_val = a7r3_wifi5g_get_mode();
            return 1;
        case PROC_ID_EXT_LUT_HIGHLIGHTS:
            *out_val = a7r3_lut_get_highlights();
            return 1;
        case PROC_ID_EXT_LUT_SHADOWS:
            *out_val = a7r3_lut_get_shadows();
            return 1;
        case PROC_ID_EXT_LUT_PACK:
            *out_val = a7r3_lut_pack_selected();
            return 1;
        case PROC_ID_EXT_FB_SHOTS:
            *out_val = a7r3_focus_bracket_get_shots_idx();
            return 1;
        case PROC_ID_EXT_FB_STEP:
            *out_val = a7r3_focus_bracket_get_step_idx();
            return 1;
        case PROC_ID_EXT_FB_DIR:
            *out_val = a7r3_focus_bracket_get_dir();
            return 1;
        case PROC_ID_EXT_FB_RETURN:
            *out_val = a7r3_focus_bracket_get_auto_return() ? 0 : 1;
            return 1;
        case PROC_ID_EXT_FB_GROUP:
            *out_val = a7r3_focus_bracket_get_group_photos() ? 0 : 1;
            return 1;
        case PROC_ID_EXT_FB_HUD:
            *out_val = a7r3_focus_bracket_get_hud_sticky() ? 0 : 1;
            return 1;
        case PROC_ID_EXT_FB_SHORTCUT:
            *out_val = a7r3_focus_bracket_view_get_shortcut();
            return 1;
        case PROC_ID_EXT_VID_ENABLE:
            *out_val = a7r3_video_mod_get_enabled() ? 0 : 1;
            return 1;
        case PROC_ID_EXT_VID_OS_MODE:
            *out_val = a7r3_video_mod_get_os_mode();
            return 1;
        case PROC_ID_EXT_VID_GOP_MODE:
            *out_val = a7r3_video_mod_get_gop_mode();
            return 1;
        case PROC_ID_EXT_VID_MAX_TIER:
            *out_val = a7r3_video_mod_get_max_tier();
            return 1;
        case PROC_ID_EXT_VID_CODEC:
            *out_val = a7r3_video_mod_get_codec();
            return 1;
        case PROC_ID_EXT_VID_CHROMA:
            *out_val = a7r3_video_mod_get_chroma();
            return 1;
        case PROC_ID_EXT_VID_NR_MODE:
            *out_val = a7r3_video_mod_get_nr_mode();
            return 1;
        case PROC_ID_EXT_VID_DCV:
            *out_val = a7r3_video_mod_get_dcv_mode();
            return 1;
        case PROC_ID_EXT_REAR_LCD60:
            *out_val = a7r3_rear_lcd60_get_enabled() ? 0 : 1;
            return 1;
        case PROC_ID_EXT_DISPLAY_CAL:
            *out_val = a7r3_display_cal_get_preset();
            return 1;
        case PROC_ID_EXT_PERF_FIX:
            *out_val = a7r3_perf_fix_get_enabled() ? 0 : 1;
            return 1;
        case PROC_ID_EXT_LUT_SHORTCUT:
            *out_val = a7r3_lut_view_get_shortcut();
            return 1;
        case PROC_ID_EXT_LUT_SIDE:
            *out_val = a7r3_lut_view_get_side();
            return 1;
        case PROC_ID_EXT_LUT_S1_EXIT:
            *out_val = a7r3_lut_view_get_s1_exit() ? 0 : 1;
            return 1;
        case PROC_ID_EXT_DCAL_SHORTCUT:
            *out_val = a7r3_display_cal_get_shortcut();
            return 1;
        case PROC_ID_EXT_DCAL_SIDE:
            *out_val = a7r3_display_cal_get_side();
            return 1;
        case PROC_ID_EXT_DCAL_S1_EXIT:
            *out_val = a7r3_display_cal_get_s1_exit() ? 0 : 1;
            return 1;
        case PROC_ID_EXT_STAPLE:
            *out_val = a7r3_staple_track_get_enabled() ? 0 : 1;
            return 1;
        case PROC_ID_EXT_CFG_AUTOSAVE:
            *out_val = a7r3_config_get_auto_save() ? 0 : 1;
            return 1;
        case PROC_ID_EXT_LONG_EXP:
            *out_val = a7r3_long_exp_get_preset();
            return 1;
        case PROC_ID_EXT_LUT_MODE:
            *out_val = a7r3_lut_get_mode();
            return 1;
        case PROC_ID_EXT_EV_HOLD_KEY:
            *out_val = a7r3_ev_dial_get_hold_key();
            return 1;
        case PROC_ID_EXT_REC_FRAME:
            *out_val = a7r3_frame_mask_get_rec_frame() ? 0 : 1;
            return 1;
        case PROC_ID_EXT_LIRO_MENU:
            *out_val = a7r3_liro_menu_enabled() ? 0 : 1;
            return 1;
        default:
            if (proc_id >= PROC_ID_EXT_DCAL_TEMP && proc_id <= PROC_ID_EXT_DCAL_BGAIN) {
                *out_val = a7r3_display_cal_get_param(proc_id - PROC_ID_EXT_DCAL_TEMP) + 10;
                return 1;
            }
            *out_val = 0;
            return 1;
        }
    }
    return g_real_get_value(mgr, proc_id, out_val);
}

__attribute__((noinline))
static int mgr_set_value_hook(void *mgr, int proc_id, int val)
{
    g_last_native_mgr = mgr;
    if (proc_id == PROC_ID_MOVIE_RECORDING_SETTING && a7r3_video_mod_get_enabled())
        return a7r3_video_mod_mgr_set_value(mgr, g_real_set_value, val);
    if (is_ext_proc(proc_id)) {
        g_mgr_hits++;
        a7r3_log_hex("SDK_TAB7_SET=", ((unsigned long)(unsigned)proc_id << 16) | ((unsigned)val & 0xffffu));
        switch (proc_id) {
        case PROC_ID_EXT_EV_SHIELD:
            a7r3_input_set_ev_dial_shield(val == 0 ? 1 : 0);
            break;
        case PROC_ID_EXT_DUAL_HUD:
            a7r3_dual_hud_set_enabled(val == 0 ? 1 : 0);
            break;
        case PROC_ID_EXT_PB_FOCUS:
            a7r3_pb_focus_set_mode(val);
            break;
        case PROC_ID_EXT_PB_WAVE:
            a7r3_pb_wave_set_mode(val);
            break;
        case PROC_ID_EXT_RADIAL_SHORTCUT:
            if (val != 0 && a7r3_lut_view_get_shortcut() == val)
                a7r3_lut_view_set_shortcut(A7R3_LUTVIEW_SHORTCUT_OFF);
            if (val != 0 && a7r3_display_cal_get_shortcut() == val)
                a7r3_display_cal_set_shortcut(A7R3_DCAL_SHORTCUT_OFF);
            if (val != 0 && a7r3_ev_dial_get_hold_key() == val)
                a7r3_ev_dial_set_hold_key(A7R3_EV_HOLD_OFF);
            if (val != 0 && a7r3_focus_bracket_view_get_shortcut() == val)
                a7r3_focus_bracket_view_set_shortcut(A7R3_FBVIEW_SHORTCUT_OFF);
            a7r3_radial_menu_set_shortcut(val);
            break;
        case PROC_ID_EXT_LV_WAVE:
            a7r3_lv_wave_set_mode(val);
            break;
        case PROC_ID_EXT_LIRO_MENU:
            a7r3_liro_menu_set_enabled(val == 0 ? 1 : 0);
            a7r3_config_mark_dirty_force();
            break;
        case PROC_ID_EXT_DEXP_ENABLE:
            a7r3_dexp_set_enabled(val == 1 ? 1 : 0);
            break;
        case PROC_ID_EXT_DEXP_BLEND:
            a7r3_dexp_set_blend_mode(val);
            break;
        case PROC_ID_EXT_DEXP_GHOST:
            a7r3_dexp_set_ghost_idx(val);
            break;
        case PROC_ID_EXT_DEXP_QUALITY:
            a7r3_dexp_set_quality_idx(val);
            break;
        case PROC_ID_EXT_DEXP_HIDEKEY:
            a7r3_dexp_set_hide_key(val);
            break;
        case PROC_ID_EXT_MENU_TOUCH:
            a7r3_menu_touch_set_enabled(val == 0 ? 1 : 0);
            break;
        case PROC_ID_EXT_SFX_ENABLE:
            a7r3_shutter_sfx_set_mode(val);
            break;
        case PROC_ID_EXT_SFX_VOL:
            a7r3_shutter_sfx_set_volume(val);
            break;
        case PROC_ID_EXT_SFX_SELECT:
            if (val >= a7r3_shutter_sfx_count()) {
                int cnt = a7r3_shutter_sfx_rescan_sd_sync();
                format_scan_strings(cnt);
                a7r3_shutter_sfx_select(0);
            } else {
                a7r3_shutter_sfx_select(val);
            }
            break;
        case PROC_ID_EXT_SFX_RESCAN:
            return 1;
        case PROC_ID_EXT_FRAME_MASK:
            a7r3_frame_mask_set_ratio(val);
            break;
        case PROC_ID_EXT_FRAME_MASK_STYLE:
            a7r3_frame_mask_set_style(val);
            break;
        case PROC_ID_EXT_LUT_SELECT:
            if (val >= a7r3_lut_count()) {
                int cnt = a7r3_lut_rescan_sd_sync();
                format_lut_scan_strings(cnt);
                a7r3_lut_select(0);
            } else {
                a7r3_lut_select(val);
            }
            break;
        case PROC_ID_EXT_LUT_STRENGTH:
            a7r3_lut_set_strength(val);
            break;
        case PROC_ID_EXT_LUT_CONTRAST:
            a7r3_lut_set_contrast(val);
            break;
        case PROC_ID_EXT_LUT_SAT:
            a7r3_lut_set_sat(val);
            break;
        case PROC_ID_EXT_LUT_FADE:
            a7r3_lut_set_fade(val);
            break;
        case PROC_ID_EXT_LUT_RESCAN:
            return 1;
        case PROC_ID_EXT_BULB14:
            a7r3_bulb14_set_enabled(val == 0 ? 1 : 0);
            break;
        case PROC_ID_EXT_ASPECT43:
            a7r3_aspect43_set_enabled(val == 0 ? 1 : 0);
            break;
        case PROC_ID_EXT_WIFI5G:
            a7r3_wifi5g_set_mode(val);
            break;
        case PROC_ID_EXT_LUT_HIGHLIGHTS:
            a7r3_lut_set_highlights(val);
            break;
        case PROC_ID_EXT_LUT_SHADOWS:
            a7r3_lut_set_shadows(val);
            break;
        case PROC_ID_EXT_LUT_PACK:
            a7r3_lut_pack_select(val);
            break;
        case PROC_ID_EXT_FB_SHOTS:
            a7r3_focus_bracket_set_shots_idx(val);
            break;
        case PROC_ID_EXT_FB_STEP:
            a7r3_focus_bracket_set_step_idx(val);
            break;
        case PROC_ID_EXT_FB_DIR:
            a7r3_focus_bracket_set_dir(val);
            break;
        case PROC_ID_EXT_FB_RETURN:
            a7r3_focus_bracket_set_auto_return(val == 0 ? 1 : 0);
            break;
        case PROC_ID_EXT_FB_GROUP:
            a7r3_focus_bracket_set_group_photos(val == 0 ? 1 : 0);
            break;
        case PROC_ID_EXT_FB_HUD:
            a7r3_focus_bracket_set_hud_sticky(val == 0 ? 1 : 0);
            break;
        case PROC_ID_EXT_FB_SHORTCUT:
            if (val != 0 && a7r3_lut_view_get_shortcut() == val)
                a7r3_lut_view_set_shortcut(A7R3_LUTVIEW_SHORTCUT_OFF);
            if (val != 0 && a7r3_display_cal_get_shortcut() == val)
                a7r3_display_cal_set_shortcut(A7R3_DCAL_SHORTCUT_OFF);
            if (val != 0 && a7r3_ev_dial_get_hold_key() == val)
                a7r3_ev_dial_set_hold_key(A7R3_EV_HOLD_OFF);
            if (val != 0 && a7r3_radial_menu_get_shortcut() == val)
                a7r3_radial_menu_set_shortcut(A7R3_RADIAL_SHORTCUT_OFF);
            a7r3_focus_bracket_view_set_shortcut(val);
            break;
        case PROC_ID_EXT_VID_ENABLE:
            a7r3_video_mod_set_enabled(val == 0 ? 1 : 0);
            break;
        case PROC_ID_EXT_VID_OS_MODE:
            a7r3_video_mod_set_os_mode(val);
            break;
        case PROC_ID_EXT_VID_GOP_MODE:
            a7r3_video_mod_set_gop_mode(val);
            break;
        case PROC_ID_EXT_VID_MAX_TIER:
            a7r3_video_mod_set_max_tier(val);
            break;
        case PROC_ID_EXT_VID_CODEC:
            a7r3_video_mod_set_codec(val);
            break;
        case PROC_ID_EXT_VID_CHROMA:
            a7r3_video_mod_set_chroma(val);
            break;
        case PROC_ID_EXT_VID_NR_MODE:
            a7r3_video_mod_set_nr_mode(val);
            break;
        case PROC_ID_EXT_VID_DCV:
            a7r3_video_mod_set_dcv_mode(val);
            break;
        case PROC_ID_EXT_REC_FRAME:
            a7r3_frame_mask_set_rec_frame(val == 0 ? 1 : 0);
            break;
        case PROC_ID_EXT_REAR_LCD60:
            a7r3_rear_lcd60_set_enabled(val == 0 ? 1 : 0, 1);
            break;
        case PROC_ID_EXT_DISPLAY_CAL:
            a7r3_display_cal_set_preset(val);
            break;
        case PROC_ID_EXT_PERF_FIX:
            a7r3_perf_fix_set_enabled(val == 0 ? 1 : 0);
            break;
        case PROC_ID_EXT_LUT_SHORTCUT:
            if (val != 0 && a7r3_display_cal_get_shortcut() == val)
                a7r3_display_cal_set_shortcut(A7R3_DCAL_SHORTCUT_OFF);
            if (val != 0 && a7r3_ev_dial_get_hold_key() == val)
                a7r3_ev_dial_set_hold_key(A7R3_EV_HOLD_OFF);
            if (val != 0 && a7r3_focus_bracket_view_get_shortcut() == val)
                a7r3_focus_bracket_view_set_shortcut(A7R3_FBVIEW_SHORTCUT_OFF);
            if (val != 0 && a7r3_radial_menu_get_shortcut() == val)
                a7r3_radial_menu_set_shortcut(A7R3_RADIAL_SHORTCUT_OFF);
            a7r3_lut_view_set_shortcut(val);
            break;
        case PROC_ID_EXT_LUT_SIDE:
            a7r3_lut_view_set_side(val);
            break;
        case PROC_ID_EXT_LUT_S1_EXIT:
            a7r3_lut_view_set_s1_exit(val == 0 ? 1 : 0);
            break;
        case PROC_ID_EXT_DCAL_SHORTCUT:
            if (val != 0 && a7r3_lut_view_get_shortcut() == val)
                a7r3_lut_view_set_shortcut(A7R3_LUTVIEW_SHORTCUT_OFF);
            if (val != 0 && a7r3_ev_dial_get_hold_key() == val)
                a7r3_ev_dial_set_hold_key(A7R3_EV_HOLD_OFF);
            if (val != 0 && a7r3_focus_bracket_view_get_shortcut() == val)
                a7r3_focus_bracket_view_set_shortcut(A7R3_FBVIEW_SHORTCUT_OFF);
            if (val != 0 && a7r3_radial_menu_get_shortcut() == val)
                a7r3_radial_menu_set_shortcut(A7R3_RADIAL_SHORTCUT_OFF);
            a7r3_display_cal_set_shortcut(val);
            break;
        case PROC_ID_EXT_EV_HOLD_KEY:
            if (val >= 1 && val <= 6) {
                if (a7r3_lut_view_get_shortcut() == val)
                    a7r3_lut_view_set_shortcut(A7R3_LUTVIEW_SHORTCUT_OFF);
                if (a7r3_display_cal_get_shortcut() == val)
                    a7r3_display_cal_set_shortcut(A7R3_DCAL_SHORTCUT_OFF);
                if (a7r3_focus_bracket_view_get_shortcut() == val)
                    a7r3_focus_bracket_view_set_shortcut(A7R3_FBVIEW_SHORTCUT_OFF);
                if (a7r3_radial_menu_get_shortcut() == val)
                    a7r3_radial_menu_set_shortcut(A7R3_RADIAL_SHORTCUT_OFF);
            }
            a7r3_ev_dial_set_hold_key(val);
            break;
        case PROC_ID_EXT_DCAL_SIDE:
            a7r3_display_cal_set_side(val);
            break;
        case PROC_ID_EXT_DCAL_S1_EXIT:
            a7r3_display_cal_set_s1_exit(val == 0 ? 1 : 0);
            break;
        case PROC_ID_EXT_STAPLE:
            a7r3_staple_track_set_enabled(val == 0 ? 1 : 0);
            break;
        case PROC_ID_EXT_CFG_AUTOSAVE:
            a7r3_config_set_auto_save(val == 0 ? 1 : 0);
            a7r3_config_mark_dirty_force();
            return 1;
        case PROC_ID_EXT_LONG_EXP:
            a7r3_long_exp_set_preset(val);
            break;
        case PROC_ID_EXT_LUT_MODE:
            a7r3_lut_set_mode(val);
            break;
        default:
            if (proc_id >= PROC_ID_EXT_DCAL_TEMP && proc_id <= PROC_ID_EXT_DCAL_BGAIN) {
                a7r3_display_cal_set_param(proc_id - PROC_ID_EXT_DCAL_TEMP, val - 10);
                break;
            }
            return 1;
        }
        a7r3_config_mark_dirty();
        return 1;
    }
    a7r3_log_hex("SDK_NATIVE_SET=",
                 ((unsigned long)((unsigned)proc_id & 0xffffu) << 16) |
                 ((unsigned)val & 0xffffu));
    return g_real_set_value(mgr, proc_id, val);
}

static int is_dcal_proc(int proc_id)
{
    return (proc_id == PROC_ID_EXT_DISPLAY_CAL ||
            (proc_id >= PROC_ID_EXT_DCAL_SUBMENU && proc_id <= PROC_ID_EXT_DCAL_S1_EXIT));
}

static int is_lutview_proc(int proc_id)
{
    return (proc_id == PROC_ID_EXT_LUT_LIVE_PICK ||
            proc_id == PROC_ID_EXT_LUT_SHORTCUT ||
            proc_id == PROC_ID_EXT_LUT_SIDE ||
            proc_id == PROC_ID_EXT_LUT_S1_EXIT);
}

__attribute__((noinline))
static int mgr_is_grayout_hook(void *mgr, int proc_id)
{
    if (proc_id == PROC_ID_EXT_DUAL_HUD && !a7r3_dual_hud_has_payload())
        return 1;
    if (is_lut_proc(proc_id) && !a7r3_lut_is_ready())
        return 1;
    if (proc_id == PROC_ID_EXT_BULB14 && !a7r3_bulb14_is_ready())
        return 1;
    if (proc_id == PROC_ID_EXT_ASPECT43 && !a7r3_aspect43_is_ready())
        return 1;
    if (proc_id == PROC_ID_EXT_STAPLE && !a7r3_staple_track_is_ready())
        return 1;
    if (proc_id == PROC_ID_EXT_WIFI5G && !a7r3_wifi5g_is_ready())
        return 1;
    if (is_fb_proc(proc_id) && !a7r3_focus_bracket_is_ready())
        return 1;
    if (proc_id == PROC_ID_EXT_RADIAL_SHORTCUT && !a7r3_radial_menu_is_ready())
        return 1;
    if (is_vid_proc_grayout(proc_id))
        return 1;
    if (proc_id == PROC_ID_EXT_REAR_LCD60 && !a7r3_rear_lcd60_is_ready())
        return 1;
    if (is_dcal_proc(proc_id) && !a7r3_display_cal_is_ready())
        return 1;
    if (proc_id == PROC_ID_EXT_PERF_FIX && !a7r3_perf_fix_is_ready())
        return 1;
    if (proc_id == PROC_ID_EXT_LONG_EXP && !a7r3_long_exp_is_ready())
        return 1;
    if (proc_id == PROC_ID_EXT_LIRO_MENU && !a7r3_liro_menu_ready())
        return 1;
    if (proc_id == PROC_ID_EXT_EV_HOLD_KEY &&
        (!a7r3_ev_dial_is_ready() || !a7r3_input_get_ev_dial_shield()))
        return 1;
    if (is_lutview_proc(proc_id) &&
        (!a7r3_lut_is_ready() || !a7r3_lut_view_is_ready()))
        return 1;
    if (is_ext_proc(proc_id))
        return 0;
    return g_real_is_grayout(mgr, proc_id);
}

__attribute__((noinline))
static int mgr_is_grayout_val_hook(void *mgr, int proc_id, int val)
{
    if (proc_id == PROC_ID_MOVIE_RECORDING_SETTING && a7r3_video_mod_get_enabled())
        return a7r3_video_mod_mgr_is_grayout_val(mgr, g_real_is_grayout_val, val);
    if (proc_id == PROC_ID_EXT_DUAL_HUD && !a7r3_dual_hud_has_payload())
        return 1;
    if (is_lut_proc(proc_id) && !a7r3_lut_is_ready())
        return 1;
    if (proc_id == PROC_ID_EXT_BULB14 && !a7r3_bulb14_is_ready())
        return 1;
    if (proc_id == PROC_ID_EXT_ASPECT43 && !a7r3_aspect43_is_ready())
        return 1;
    if (proc_id == PROC_ID_EXT_STAPLE && !a7r3_staple_track_is_ready())
        return 1;
    if (proc_id == PROC_ID_EXT_WIFI5G && !a7r3_wifi5g_is_ready())
        return 1;
    if (is_fb_proc(proc_id) && !a7r3_focus_bracket_is_ready())
        return 1;
    if (proc_id == PROC_ID_EXT_RADIAL_SHORTCUT && !a7r3_radial_menu_is_ready())
        return 1;
    if (is_vid_proc_grayout(proc_id))
        return 1;
    if (proc_id == PROC_ID_EXT_REAR_LCD60 && !a7r3_rear_lcd60_is_ready())
        return 1;
    if (is_dcal_proc(proc_id) && !a7r3_display_cal_is_ready())
        return 1;
    if (proc_id == PROC_ID_EXT_PERF_FIX && !a7r3_perf_fix_is_ready())
        return 1;
    if (proc_id == PROC_ID_EXT_LONG_EXP && !a7r3_long_exp_is_ready())
        return 1;
    if (proc_id == PROC_ID_EXT_LIRO_MENU && !a7r3_liro_menu_ready())
        return 1;
    if (proc_id == PROC_ID_EXT_EV_HOLD_KEY &&
        (!a7r3_ev_dial_is_ready() || !a7r3_input_get_ev_dial_shield()))
        return 1;
    if (is_lutview_proc(proc_id) &&
        (!a7r3_lut_is_ready() || !a7r3_lut_view_is_ready()))
        return 1;
    if (is_ext_proc(proc_id))
        return 0;
    return g_real_is_grayout_val(mgr, proc_id, val);
}

__attribute__((noinline))
static int mgr_is_disable_hook(void *mgr, int proc_id)
{
    if (is_ext_proc(proc_id))
        return 0;
    return g_real_is_disable(mgr, proc_id);
}

__attribute__((noinline))
static int mgr_is_disable_val_hook(void *mgr, int proc_id, int val)
{
    if (proc_id == PROC_ID_MOVIE_RECORDING_SETTING && a7r3_video_mod_get_enabled())
        return a7r3_video_mod_mgr_is_disable_val(mgr, g_real_is_disable_val, val);
    if (proc_id == PROC_ID_EXT_SFX_SELECT) {
        int cnt = a7r3_shutter_sfx_count();
        int vis = (cnt < 2) ? 2 : cnt;
        return (val >= 0 && val < vis) ? 0 : 1;
    }
    if (proc_id == PROC_ID_EXT_LUT_SELECT) {
        int cnt = a7r3_lut_count();
        int vis = (cnt < 2) ? 2 : cnt;
        return (val >= 0 && val < vis) ? 0 : 1;
    }
    if (proc_id == PROC_ID_EXT_LUT_STRENGTH) {
        int max_cnt = (a7r3_lut_get_abi() == 1) ? 10 : 20;
        return (val >= 0 && val < max_cnt) ? 0 : 1;
    }
    if (proc_id == PROC_ID_EXT_LUT_PACK) {
        int cnt = a7r3_lut_pack_count();
        int vis = cnt + 1; /* extra trailing slot = 刷新LUT包 */
        if (vis > A7R3_LUT_MAX_PACKS)
            vis = A7R3_LUT_MAX_PACKS;
        return (val >= 0 && val < vis) ? 0 : 1;
    }
    if (proc_id == PROC_ID_EXT_LUT_MODE) {
        int caps = a7r3_lut_get_caps();
        if (val > 0 && !(caps & 1))
            return 1;
        if (val == A7R3_LUT_MODE_PP_LOG && !(caps & 4))
            return 1;
        return (val >= 0 && val < A7R3_LUT_MODE_COUNT) ? 0 : 1;
    }
    if (is_ext_proc(proc_id))
        return 0;
    return g_real_is_disable_val(mgr, proc_id, val);
}

__attribute__((noinline))
static int mgr_exec_hook(void *mgr, int proc_id)
{
    if (is_ext_proc(proc_id)) {
        g_mgr_hits++;
        a7r3_log_hex("SDK_TAB7_EXEC=", (unsigned long)(unsigned)proc_id);
        switch (proc_id) {
        case PROC_ID_EXT_SFX_PREVIEW:
            a7r3_shutter_sfx_preview();
            return 1;
        case PROC_ID_EXT_SFX_RESCAN:
            a7r3_shutter_sfx_rescan_sd();
            return 1;
        case PROC_ID_EXT_FB_START:
            a7r3_focus_bracket_start_or_stop();
            return 1;
        case PROC_ID_EXT_FB_VIEW_OPEN:
            a7r3_focus_bracket_view_request_open_from_menu();
            return 1;
        case PROC_ID_EXT_LUT_LIVE_PICK:
            a7r3_lut_view_request_open_from_menu();
            return 1;
        case PROC_ID_EXT_DCAL_LIVE:
            a7r3_display_cal_request_open_from_menu();
            return 1;
        case PROC_ID_EXT_DEXP_CLEAR:
            a7r3_dexp_cancel_shot1();
            return 1;
        case PROC_ID_EXT_DEXP_BROWSE:
            a7r3_dexp_request_open_browser();
            return 1;
        case PROC_ID_EXT_CFG_SAVE:
            a7r3_config_request_save_now();
            return 1;
        case PROC_ID_EXT_DCAL_SAVE_SD:
            a7r3_config_request_save_now();
            return 1;
        case PROC_ID_EXT_DCAL_RESET:
            a7r3_display_cal_reset();
            a7r3_config_mark_dirty();
            return 1;
        case PROC_ID_EXT_RESET_ALL:
            a7r3_input_set_ev_dial_shield(0);
            a7r3_ev_dial_reset();
            a7r3_dual_hud_set_enabled(0);
            a7r3_pb_focus_set_mode(0);
            a7r3_pb_wave_set_mode(0);
            a7r3_lv_wave_set_mode(0);
            a7r3_dexp_set_enabled(0);
            a7r3_menu_touch_set_enabled(0);
            a7r3_frame_mask_set_ratio(0);
            a7r3_frame_mask_set_style(0);
            a7r3_frame_mask_set_rec_frame(0);
            a7r3_wifi5g_reset();
            a7r3_aspect43_reset();
            a7r3_bulb14_reset();
            a7r3_lut_reset();
            a7r3_lut_view_reset();
            a7r3_shutter_sfx_reset();
            a7r3_focus_bracket_reset();
            a7r3_focus_bracket_view_reset();
            a7r3_radial_menu_reset();
            a7r3_video_mod_reset();
            a7r3_display_cal_reset();
            a7r3_display_cal_set_shortcut(A7R3_DCAL_SHORTCUT_OFF);
            a7r3_display_cal_set_side(A7R3_DCAL_SIDE_LEFT);
            a7r3_display_cal_set_s1_exit(1);
            a7r3_perf_fix_reset();
            a7r3_rear_lcd60_reset();
            a7r3_staple_track_reset();
            a7r3_long_exp_reset();
            a7r3_config_mark_dirty();
            return 1;
        default:
            return 1;
        }
    }
    return g_real_exec(mgr, proc_id);
}

/* =========================================================================
 * Public Install / Remove / Diagnostics
 * ========================================================================= */

int a7r3_native_tab7_install(void)
{
    unsigned long vu2_base, obj_base;
    struct cmn_setting_node *root;
    volatile unsigned char *mgr_guard;
    volatile unsigned long *mgr_inst;
    volatile unsigned long *mlt_slot;
    volatile unsigned long *text_slot;
    const unsigned long *orig_mgr_vt;
    unsigned i;

    if (g_tab7_installed)
        return 0;

    vu2_base = a7r3_mod_base("/viewUnified2.so");
    obj_base = a7r3_mod_base("/libObj.so");
    if (!vu2_base || !obj_base) {
        a7r3_log_str("SDK_TAB7_NO_MOD\n");
        return -1;
    }
    g_vu2_base = vu2_base;
    g_obj_base = obj_base;
    g_icon_set_scaling = (gen_icon_set_bool_fn)(obj_base + LIBOBJ_ICON_SET_SCALING);
    g_icon_set_filter  = (gen_icon_set_bool_fn)(obj_base + LIBOBJ_ICON_SET_FILTER);

    {
        res_get_img_size_fn get_sz = (res_get_img_size_fn)(obj_base + LIBOBJ_RES_GET_IMG_SIZE);
        uint16_t bg_w = 0u, bg_h = 0u, ref_w = 0u, ref_h = 0u;
        g_tab7_fg_w = 0u;
        g_tab7_fg_h = 0u;
        get_sz(SONY_TAB7_BG_NORM, &bg_w, &bg_h);
        get_sz(SONY_TAB7_FG_ICON, &g_tab7_fg_w, &g_tab7_fg_h);
        get_sz(0x020cc117u, &ref_w, &ref_h);
        a7r3_log_hex("SDK_TAB7_BG_SZ=", ((unsigned long)bg_w << 16) | bg_h);
        a7r3_log_hex("SDK_TAB7_FG_SZ=", ((unsigned long)g_tab7_fg_w << 16) | g_tab7_fg_h);
        a7r3_log_hex("SDK_TAB7_REF_SZ=", ((unsigned long)ref_w << 16) | ref_h);
    }

    /* 1. Verify CmnViewSettingNode menu root */
    root = (struct cmn_setting_node *)(vu2_base + VU2_MENU_ROOT_OFF);
    if (!a7r3_pm_writable(root, sizeof(*root)) ||
        root->count != 6 || !root->children ||
        !a7r3_pm_readable(root->children, 6u * sizeof(void *))) {
        a7r3_log_str("SDK_TAB7_BAD_ROOT\n");
        return -2;
    }

    /* 2. Hook TextSprite::SetString(res_id) GOT in libObj.so */
    text_slot = (volatile unsigned long *)(obj_base + LIBOBJ_TEXT_SETSTR_ID_GOT);
    if (!a7r3_pm_writable((const void *)text_slot, 4u)) {
        a7r3_log_str("SDK_TAB7_BAD_TEXT_GOT\n");
        return -3;
    }
    g_orig_text_setstr_got = *text_slot;
    /* Chain prior TextSprite::SetString hook (e.g. A7R3PRE.SO renaming CertificationLogo). */
    if (g_orig_text_setstr_got != 0UL &&
        g_orig_text_setstr_got != (unsigned long)(uintptr_t)&tab7_text_setstr_hook)
        g_real_text_setstr_id = (text_setstr_id_fn)g_orig_text_setstr_got;
    else
        g_real_text_setstr_id = (text_setstr_id_fn)(obj_base + LIBOBJ_TEXT_SETSTR_ID_REAL);
    g_real_text_setstr_cstr = (text_setstr_cstr_fn)(obj_base + LIBOBJ_TEXT_SETSTR_CSTR_REAL);
    a7r3_dsb();
    *text_slot = (unsigned long)(uintptr_t)&tab7_text_setstr_hook;
    a7r3_dsb();
    g_text_setstr_got = text_slot;
    a7r3_log_hex("SDK_TAB7_TEXT_HOOK=", 1UL);

    /* 3. Hook CmnViewProcessDataMgr singleton vptr in viewUnified2.so */
    mgr_guard = (volatile unsigned char *)(vu2_base + VU2_PROC_MGR_GUARD);
    mgr_inst  = (volatile unsigned long *)(vu2_base + VU2_PROC_MGR_INST);
    if (!a7r3_pm_readable((const void *)mgr_guard, 8u) ||
        (*mgr_guard & 1u) == 0u ||
        !a7r3_pm_writable((const void *)mgr_inst, 4u) ||
        *mgr_inst != (vu2_base + VU2_PROC_MGR_VPTR)) {
        a7r3_log_hex("SDK_TAB7_MGR_ERR=", a7r3_pm_readable((const void *)mgr_inst, 4u) ? *mgr_inst : 0UL);
        a7r3_native_tab7_remove();
        return -4;
    }
    orig_mgr_vt = (const unsigned long *)(vu2_base + VU2_PROC_MGR_VPTR - 8UL);
    if (!a7r3_pm_readable(orig_mgr_vt, PROC_MGR_VT_COPY_WORDS * 4u)) {
        a7r3_native_tab7_remove();
        return -4;
    }
    for (i = 0u; i < PROC_MGR_VT_COPY_WORDS; i++)
        g_mgr_vt_raw[i] = orig_mgr_vt[i];

    g_real_get_value      = (mgr_get_value_fn)orig_mgr_vt[2u + 3u];
    g_real_is_grayout     = (mgr_query_fn)    orig_mgr_vt[2u + 9u];
    g_real_is_grayout_val = (mgr_query_val_fn)orig_mgr_vt[2u + 11u];
    g_real_is_disable     = (mgr_query_fn)    orig_mgr_vt[2u + 13u];
    g_real_is_disable_val = (mgr_query_val_fn)orig_mgr_vt[2u + 14u];
    g_real_set_value      = (mgr_set_value_fn)orig_mgr_vt[2u + 17u];
    g_real_exec           = (mgr_exec_fn)     orig_mgr_vt[2u + 21u];

    g_mgr_vt_raw[2u + 3u]  = (unsigned long)(uintptr_t)&mgr_get_value_hook;
    g_mgr_vt_raw[2u + 9u]  = (unsigned long)(uintptr_t)&mgr_is_grayout_hook;
    g_mgr_vt_raw[2u + 11u] = (unsigned long)(uintptr_t)&mgr_is_grayout_val_hook;
    g_mgr_vt_raw[2u + 13u] = (unsigned long)(uintptr_t)&mgr_is_disable_hook;
    g_mgr_vt_raw[2u + 14u] = (unsigned long)(uintptr_t)&mgr_is_disable_val_hook;
    g_mgr_vt_raw[2u + 17u] = (unsigned long)(uintptr_t)&mgr_set_value_hook;
    g_mgr_vt_raw[2u + 21u] = (unsigned long)(uintptr_t)&mgr_exec_hook;

    g_orig_mgr_vptr = *mgr_inst;
    g_mgr_vptr_slot = mgr_inst;
    a7r3_dsb();
    *mgr_inst = (unsigned long)(uintptr_t)&g_mgr_vt_raw[2];
    a7r3_dsb();
    a7r3_log_hex("SDK_TAB7_MGR_HOOK=", 1UL);

    /* 4. Hook PAS_MenuListTab layout updater vtable slot */
    mlt_slot = (volatile unsigned long *)(vu2_base + VU2_MLT_UPDATE_SLOT);
    if (!a7r3_pm_writable((const void *)mlt_slot, 4u) ||
        *mlt_slot != (vu2_base + VU2_MLT_UPDATE_REAL)) {
        a7r3_log_hex("SDK_TAB7_MLT_MISMATCH=", a7r3_pm_readable((const void *)mlt_slot, 4u) ? *mlt_slot : 0UL);
        a7r3_native_tab7_remove();
        return -5;
    }
    g_orig_mlt_update = *mlt_slot;
    g_real_mlt_update = (mlt_update_fn)(vu2_base + VU2_MLT_UPDATE_REAL);
    g_mlt_place_wgt = (mlt_place_wgt_fn)(vu2_base + VU2_MLT_PLACE_WGT_REAL);
    g_mlt_get_row_cnt = (mlt_get_row_cnt_fn)(vu2_base + VU2_MLT_GET_ROW_CNT_REAL);
    a7r3_dsb();
    *mlt_slot = (unsigned long)(uintptr_t)&tab7_mlt_update_hook;
    a7r3_dsb();
    g_mlt_update_slot = mlt_slot;
    a7r3_log_hex("SDK_TAB7_MLT_HOOK=", 1UL);

    /* 4b. Hook PAS_MenuListPopup::openMenuPopup GOT in viewUnified2.so */
    {
        volatile unsigned long *pop_slot =
            (volatile unsigned long *)(vu2_base + VU2_POPUP_OPEN_GOT);
        unsigned long cur_pop = 0UL;
        if (!a7r3_pm_writable((const void *)pop_slot, 4u)) {
            a7r3_log_hex("SDK_TAB7_POPUP_MISMATCH=", 0UL);
            a7r3_native_tab7_remove();
            return -6;
        }
        cur_pop = *pop_slot;
        /* R_ARM_JUMP_SLOT may still point to .plt[0] before first popup open on cold boot. */
        if (cur_pop != (vu2_base + VU2_POPUP_OPEN_REAL) &&
            cur_pop != (vu2_base + VU2_POPUP_OPEN_PLT0)) {
            a7r3_log_hex("SDK_TAB7_POPUP_MISMATCH=", cur_pop);
            a7r3_native_tab7_remove();
            return -6;
        }
        g_orig_popup_open_got = cur_pop;
        g_real_popup_open = (popup_open_fn)(uintptr_t)(vu2_base + VU2_POPUP_OPEN_REAL);
        a7r3_dsb();
        *pop_slot = (unsigned long)(uintptr_t)&tab7_popup_open_hook;
        a7r3_dsb();
        g_popup_open_got = pop_slot;
        a7r3_log_hex("SDK_TAB7_POPUP_HOOK=", 1UL);
    }

    /* 5. Build native sub-tree & extend menu root from 6 to 7 tabs */
    build_native_tree_nodes(root->vptr);
    for (i = 0u; i < 6u; i++)
        g_root_children7[i] = root->children[i];
    g_root_children7[6] = &g_tab7_node;

    g_orig_root_children = root->children;
    g_orig_root_count = root->count;
    g_root_node = root;

    a7r3_dsb();
    root->children = g_root_children7;
    a7r3_dsb();
    root->count = 7;
    a7r3_dsb();

    g_tab7_installed = 1;
    a7r3_aspect43_on_menu_root(root);
    a7r3_video_mod_on_menu_root(root);
    a7r3_log_hex("SDK_TAB7_INSTALLED=", 1UL);
    return 0;
}

void a7r3_native_tab7_remove(void)
{
    if (g_root_node && g_orig_root_children) {
        if (g_root_node->selected >= 6)
            g_root_node->selected = 0;
        g_root_node->count = g_orig_root_count;
        a7r3_dsb();
        g_root_node->children = g_orig_root_children;
        a7r3_dsb();
        g_root_node = NULL;
        g_orig_root_children = NULL;
    }

    if (g_popup_open_got) {
        *g_popup_open_got = g_orig_popup_open_got;
        g_popup_open_got = NULL;
    }
    g_last_mlt = NULL;
    g_last_popup = NULL;
    g_scan_popup_opening = 0;

    if (g_mlt_update_slot) {
        *g_mlt_update_slot = g_orig_mlt_update;
        g_mlt_update_slot = NULL;
    }
    if (g_mgr_vptr_slot) {
        *g_mgr_vptr_slot = g_orig_mgr_vptr;
        g_mgr_vptr_slot = NULL;
    }
    if (g_text_setstr_got) {
        *g_text_setstr_got = g_orig_text_setstr_got;
        g_text_setstr_got = NULL;
    }

    a7r3_dsb();
    a7r3_nanosleep_ms(30u);

    if (g_tab7_installed) {
        a7r3_log_hex("SDK_TAB7_RESTORED=", 1UL);
        g_tab7_installed = 0;
    }
}

int a7r3_native_tab7_take_stats(unsigned *out_mlt_hits, unsigned *out_mgr_hits,
                                unsigned *out_text_hits)
{
    unsigned m = g_mlt_hits;
    unsigned g = g_mgr_hits;
    unsigned t = g_text_hits;
    if (m == g_last_mlt_hits && g == g_last_mgr_hits && t == g_last_text_hits)
        return 0;
    g_last_mlt_hits = m;
    g_last_mgr_hits = g;
    g_last_text_hits = t;
    if (out_mlt_hits)
        *out_mlt_hits = m;
    if (out_mgr_hits)
        *out_mgr_hits = g;
    if (out_text_hits)
        *out_text_hits = t;
    return 1;
}

/* Directly read/write a native camera setting value through the hooked
 * CmnViewProcessDataMgr (same path the native settings menu uses).
 * Returns the original manager function's result (non-zero on success). */
int a7r3_native_tab7_get_native_value(int proc_id, int *out_val)
{
    if (!g_real_get_value || !g_last_native_mgr || !out_val)
        return 0;
    return g_real_get_value(g_last_native_mgr, proc_id, out_val);
}

int a7r3_native_tab7_set_native_value(int proc_id, int val)
{
    if (!g_real_set_value || !g_last_native_mgr)
        return 0;
    return g_real_set_value(g_last_native_mgr, proc_id, val);
}
