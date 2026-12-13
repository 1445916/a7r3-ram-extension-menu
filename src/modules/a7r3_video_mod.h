#ifndef A7R3_VIDEO_MOD_H
#define A7R3_VIDEO_MOD_H

#define A7R3_VID_OS_OPT_COUNT   3u /* 0=跟随画幅, 1=强制全幅4K, 2=强制S35 5K */
#define A7R3_VID_GOP_OPT_COUNT  3u /* 0=原厂, 1=短GOP, 2=超短GOP(6帧) */
#define A7R3_VID_TIER_OPT_COUNT 2u /* 0=标准(200M), 1=极限(250M) */
#define A7R3_VID_CODEC_OPT_COUNT 2u /* 0=H.264 原厂, 1=H.265 (4K 60M) */
#define A7R3_VID_NR_OPT_COUNT     3u /* 0=原厂, 1=关主降噪(CAMNRMOV), 2=全关降噪(含CAMNRSTL) */
#define A7R3_VID_DCV_OPT_COUNT    2u /* 0=关闭, 1=柔化 50% */
#define A7R3_VID_CHROMA_OPT_COUNT 3u /* 0=原厂 4:2:0 8-bit, 1=4:2:2 8-bit, 2=4:2:2 10-bit(伪) */

int  a7r3_video_mod_install(void);
void a7r3_video_mod_remove(void);

int  a7r3_video_mod_is_ready(void);
int  a7r3_video_mod_nr_is_ready(void);
int  a7r3_video_mod_dcv_is_ready(void);

int  a7r3_video_mod_get_enabled(void);
void a7r3_video_mod_set_enabled(int on);

int  a7r3_video_mod_get_os_mode(void);
void a7r3_video_mod_set_os_mode(int mode);

int  a7r3_video_mod_get_gop_mode(void);
void a7r3_video_mod_set_gop_mode(int mode);

int  a7r3_video_mod_get_max_tier(void);
void a7r3_video_mod_set_max_tier(int tier);

int  a7r3_video_mod_get_codec(void);
void a7r3_video_mod_set_codec(int mode);

int  a7r3_video_mod_get_nr_mode(void);
void a7r3_video_mod_set_nr_mode(int mode);

int  a7r3_video_mod_get_dcv_mode(void);
void a7r3_video_mod_set_dcv_mode(int mode);

int  a7r3_video_mod_get_chroma(void);
void a7r3_video_mod_set_chroma(int mode);

void a7r3_video_mod_reset(void);
void a7r3_video_mod_on_menu_root(void *menu_root);
void a7r3_video_mod_on_popup_open(void *node);

const char *a7r3_video_mod_lookup_utf8(unsigned res_id);

typedef int (*a7r3_vid_mgr_get_fn)(void *mgr, int proc_id, int *out_val);
typedef int (*a7r3_vid_mgr_set_fn)(void *mgr, int proc_id, int val);
typedef int (*a7r3_vid_mgr_qval_fn)(void *mgr, int proc_id, int val);

int a7r3_video_mod_mgr_get_value(void *mgr, a7r3_vid_mgr_get_fn real_get,
                                 a7r3_vid_mgr_qval_fn real_dis_val, int *out_val);
int a7r3_video_mod_mgr_set_value(void *mgr, a7r3_vid_mgr_set_fn real_set, int val);
int a7r3_video_mod_mgr_is_disable_val(void *mgr, a7r3_vid_mgr_qval_fn real_dis_val, int val);
int a7r3_video_mod_mgr_is_grayout_val(void *mgr, a7r3_vid_mgr_qval_fn real_gray_val, int val);

#endif /* A7R3_VIDEO_MOD_H */
