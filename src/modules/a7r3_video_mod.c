#include "a7r3_video_mod.h"
#include "a7r3_hevc_mux.h"
#include "a7r3_sys.h"
#include "../kmod/a7r3_fl4_abi.h"

/* Verified A7R3 v3.10 CautionConfig.so offsets */
#define CC_GETSUB_REAL                  0x00673997UL /* CmnViewSettingNode::getSubNode (Thumb) */
#define CC_MOVREC_VTABLE_GETSUB_SLOT    0x009079d0UL /* _ZTV39CmnViewSettingNodeMovieRecordingSetting + 0xf8 */
#define CC_MOVREC_ROOT_PROPS_OFF        0x00a1ab28UL /* cmnViewSettingPropertiesMovieRecordingSettingRoot */

/* Verified CautionConfig.so icon resource IDs for MovieRecordingSetting */
#define ICON_30P_100M                   0x020ce37du
#define ICON_24P_100M                   0x020ce379u
#define ICON_25P_100M                   0x020ce37bu
#define ICON_60P_50M                    0x0205d648u
#define ICON_30P_50M                    0x0205d646u
#define ICON_24P_50M                    0x0205d644u
#define ICON_120P_100M                  0x020ce1bdu
#define ICON_50P_50M                    0x0205d647u
#define ICON_25P_50M                    0x0205d645u
#define ICON_100P_100M                  0x020ce1bbu

#define STR_SYN_VID_PRESET_BASE         0x7f010300u
#define VID_VIRT_VAL_BASE               0x80u
#define VID_PRESET_COUNT                19u
#define MOVREC_PATCH_MAX                16u
#define MOVREC_MAX_STOCK                28u
#define MOVREC_MAX_CHILDREN             (MOVREC_MAX_STOCK + VID_PRESET_COUNT)

struct vid_prop_rec {
    int32_t key;
    int32_t kind;
    uint32_t value;
};

struct vid_props {
    const struct vid_prop_rec *recs;
    int count;
};

/* Exact 40-byte A7R3 CmnViewSettingNode layout */
struct vid_cmn_node {
    unsigned vptr;
    void **children;
    int count;
    const struct vid_props *properties;
    void *parent;
    int depth;
    int selected;
    int selectable;
    int physical;
    unsigned state;
};

struct vid_preset_desc {
    uint8_t virt_val;
    uint8_t base_stock_val;
    uint16_t bitrate_mbps;
    uint8_t want_oversample;
    uint8_t pad[3];
    uint32_t icon_resid;
    const char *title;
    const char *title_250m;
    const char *guide;
    const char *guide_250m;
};

struct movrec_slot {
    struct vid_cmn_node *node;
    void **orig_children;
    int orig_count;
    void *children[MOVREC_MAX_CHILDREN];
    struct vid_cmn_node extra[VID_PRESET_COUNT];
};

typedef int (*vid_getsub_fn)(struct vid_cmn_node *self, void ***out_children, int *out_count);

static const struct vid_preset_desc g_vid_presets[VID_PRESET_COUNT] = {
    /* XAVC S 4K NTSC */
    { 0x80u, 0x17u, 150u, 0u, {0}, ICON_30P_100M,  "30p 150M",      NULL,        "4K 30p 高码率扩展 (150 Mbps)",             NULL },
    { 0x81u, 0x17u, 200u, 0u, {0}, ICON_30P_100M,  "30p 200M",      "30p 250M",  "4K 30p 极高码率扩展 (200 Mbps)",           "4K 30p 极限码率扩展 (250 Mbps)" },
    { 0x82u, 0x11u, 150u, 0u, {0}, ICON_24P_100M,  "24p 150M",      NULL,        "4K 24p 高码率扩展 (150 Mbps)",             NULL },
    { 0x83u, 0x11u, 200u, 0u, {0}, ICON_24P_100M,  "24p 200M",      "24p 250M",  "4K 24p 极高码率扩展 (200 Mbps)",           "4K 24p 极限码率扩展 (250 Mbps)" },
    /* XAVC S 4K PAL */
    { 0x84u, 0x14u, 150u, 0u, {0}, ICON_25P_100M,  "25p 150M",      NULL,        "4K 25p 高码率扩展 (150 Mbps)",             NULL },
    { 0x85u, 0x14u, 200u, 0u, {0}, ICON_25P_100M,  "25p 200M",      "25p 250M",  "4K 25p 极高码率扩展 (200 Mbps)",           "4K 25p 极限码率扩展 (250 Mbps)" },
    /* XAVC S HD NTSC */
    { 0x86u, 0x19u, 100u, 0u, {0}, ICON_60P_50M,   "60p 100M",      NULL,        "1080p 60p 高码率扩展 (100 Mbps)",          NULL },
    { 0x87u, 0x15u, 100u, 0u, {0}, ICON_30P_50M,   "30p 100M",      NULL,        "1080p 30p 高码率扩展 (100 Mbps)",          NULL },
    { 0x88u, 0x0fu, 100u, 0u, {0}, ICON_24P_50M,   "24p 100M",      NULL,        "1080p 24p 高码率扩展 (100 Mbps)",          NULL },
    { 0x89u, 0x1cu, 150u, 0u, {0}, ICON_120P_100M, "120p 150M",     NULL,        "1080p 120p 高码率扩展 (150 Mbps)",         NULL },
    { 0x8au, 0x15u, 0u,   1u, {0}, ICON_30P_50M,   "30p 50M 超采",  NULL,        "1080p 30p 50M + 4K/5K 传感器超采模式",     NULL },
    { 0x8bu, 0x15u, 100u, 1u, {0}, ICON_30P_50M,   "30p 100M 超采", NULL,        "1080p 30p 100M + 4K/5K 传感器超采模式",    NULL },
    { 0x8cu, 0x0fu, 0u,   1u, {0}, ICON_24P_50M,   "24p 50M 超采",  NULL,        "1080p 24p 50M + 4K/5K 传感器超采模式",     NULL },
    { 0x8du, 0x0fu, 100u, 1u, {0}, ICON_24P_50M,   "24p 100M 超采", NULL,        "1080p 24p 100M + 4K/5K 传感器超采模式",    NULL },
    /* XAVC S HD PAL */
    { 0x8eu, 0x18u, 100u, 0u, {0}, ICON_50P_50M,   "50p 100M",      NULL,        "1080p 50p 高码率扩展 (100 Mbps)",          NULL },
    { 0x8fu, 0x12u, 100u, 0u, {0}, ICON_25P_50M,   "25p 100M",      NULL,        "1080p 25p 高码率扩展 (100 Mbps)",          NULL },
    { 0x90u, 0x1eu, 150u, 0u, {0}, ICON_100P_100M, "100p 150M",     NULL,        "1080p 100p 高码率扩展 (150 Mbps)",         NULL },
    { 0x91u, 0x12u, 0u,   1u, {0}, ICON_25P_50M,   "25p 50M 超采",  NULL,        "1080p 25p 50M + 4K/5K 传感器超采模式",     NULL },
    { 0x92u, 0x12u, 100u, 1u, {0}, ICON_25P_50M,   "25p 100M 超采", NULL,        "1080p 25p 100M + 4K/5K 传感器超采模式",    NULL },
};

static struct vid_prop_rec g_preset_prop_recs[VID_PRESET_COUNT][7];
static struct vid_props g_preset_props[VID_PRESET_COUNT];

static int g_vid_installed;
static int g_vid_ready;
static int g_nr_ready;
static int g_dcv_ready;
static volatile int g_vid_enabled;
static int g_os_mode;     /* 0=auto, 1=FF4K, 2=S35 5K */
static int g_gop_mode;    /* 0=stock, 1=half, 2=6-frame */
static int g_max_tier;    /* 0=200M, 1=250M */
static int g_codec_mode;  /* 0=H.264 stock, 1=H.265 */
static int g_nr_mode;     /* 0=stock, 1=CAMNRMOV off, 2=CAMNRMOV+CAMNRSTL off */
static int g_dcv_mode;    /* 0=stock, 1=DCV Soft 50% */
static int g_chroma_mode; /* 0=stock 4:2:0 8-bit, 1=4:2:2 8-bit, 2=4:2:2 10-bit(pseudo) */
static unsigned g_active_virt_val;

/* DCV Soft 50%: verified A7R3 v3.10 /usr/sabin movie deconvolution tables */
#define DCV_TBL_COUNT       2u
#define DCV_TBL_BYTES       10728u
#define DCV_DATA_OFF        144u
#define DCV_ZONES           63u
#define DCV_TAPS            84u
#define DCV_CENTRE_TAP      40u
#define DCV_STAGE_DIR       "/tmp_bt/dcv_soft"
#define DCV_S_IFMT          0170000u
#define DCV_S_IFREG         0100000u
#define DCV_S_IFDIR         0040000u

struct dcv_table_spec {
    const char *dst_path;
    const char *src_path;
    uint32_t    stock_fnv;
    uint32_t    soft50_fnv;
};

static const struct dcv_table_spec g_dcv_specs[DCV_TBL_COUNT] = {
    { "/usr/sabin/dcv_psf_table_movie.bin",
      "/tmp_bt/dcv_soft/dcv_psf_table_movie.bin",
      0xc895f1e0u, 0x6d9baa01u },
    { "/usr/sabin/dcv_psf_table_movie_4k.bin",
      "/tmp_bt/dcv_soft/dcv_psf_table_movie_4k.bin",
      0xf7a5de6eu, 0x3c2f6e07u },
};

static uint8_t g_dcv_buf[DCV_TBL_BYTES];

static uint32_t dcv_fnv1a(const uint8_t *p, uint32_t n)
{
    uint32_t h = 0x811c9dc5u;
    uint32_t i;
    for (i = 0u; i < n; i++)
        h = (h ^ p[i]) * 0x01000193u;
    return h;
}

static int dcv_read_exact(const char *path, uint8_t *buf, uint32_t want)
{
    int fd = a7r3_open(path, A7R3_O_RDONLY, 0);
    uint32_t pos = 0u;
    uint8_t extra;
    long r;
    if (fd < 0)
        return -1;
    while (pos < want) {
        r = a7r3_read(fd, buf + pos, want - pos);
        if (r <= 0L)
            break;
        pos += (uint32_t)r;
    }
    if (pos == want) {
        r = a7r3_read(fd, &extra, 1u);
        if (r != 0L)
            pos = 0u;
    }
    a7r3_close(fd);
    return (pos == want) ? 0 : -1;
}

static int dcv_stat_of(long sys_nr, long arg, uint32_t *out_mode, uint32_t out_id[4])
{
    uint32_t st[26];
    if (a7r3_sys3(sys_nr, arg, (long)(uintptr_t)st, 0L) < 0L)
        return -1;
    if (out_mode)
        *out_mode = st[4];
    if (out_id) {
        out_id[0] = st[0];
        out_id[1] = st[1];
        out_id[2] = st[24];
        out_id[3] = st[25];
    }
    return 0;
}

static int dcv_own_mount(unsigned idx)
{
    uint32_t a[4], b[4];
    if (dcv_stat_of(A7R3_SYS_STAT64, (long)(uintptr_t)g_dcv_specs[idx].src_path, NULL, a) != 0)
        return 0;
    if (dcv_stat_of(A7R3_SYS_STAT64, (long)(uintptr_t)g_dcv_specs[idx].dst_path, NULL, b) != 0)
        return 0;
    return a[0] == b[0] && a[1] == b[1] && a[2] == b[2] && a[3] == b[3];
}

static int dcv_staging_dir_ok(void)
{
    long rc = a7r3_sys3(A7R3_SYS_MKDIR, (long)(uintptr_t)DCV_STAGE_DIR, 0755L, 0L);
    uint32_t mode = 0u;
    if (rc < 0L && rc != -17L /* EEXIST */)
        return 0;
    if (dcv_stat_of(A7R3_SYS_LSTAT64, (long)(uintptr_t)DCV_STAGE_DIR, &mode, NULL) != 0)
        return 0;
    return (mode & DCV_S_IFMT) == DCV_S_IFDIR;
}

static int dcv_write_file(const char *path, const uint8_t *buf, uint32_t len)
{
    uint32_t mode = 0u;
    uint32_t pos = 0u;
    int fd;

    if (dcv_stat_of(A7R3_SYS_LSTAT64, (long)(uintptr_t)path, &mode, NULL) == 0 &&
        (mode & DCV_S_IFMT) != DCV_S_IFREG)
        return -1;
    fd = a7r3_open(path, A7R3_O_WRONLY | A7R3_O_CREAT | A7R3_O_TRUNC | A7R3_O_NOFOLLOW, 0644);
    if (fd < 0)
        return -1;
    if (dcv_stat_of(A7R3_SYS_FSTAT64, (long)fd, &mode, NULL) != 0 ||
        (mode & DCV_S_IFMT) != DCV_S_IFREG) {
        a7r3_close(fd);
        return -1;
    }
    while (pos < len) {
        long w = a7r3_write(fd, buf + pos, len - pos);
        if (w <= 0L) {
            a7r3_close(fd);
            return -1;
        }
        pos += (uint32_t)w;
    }
    a7r3_close(fd);
    return 0;
}

static int32_t dcv_half_round(int32_t v)
{
    uint32_t a = (uint32_t)(v < 0 ? -v : v);
    int32_t q = (int32_t)((a + 1u) >> 1);
    return (v < 0) ? -q : q;
}

static int16_t dcv_rd16(const uint8_t *p)
{
    return (int16_t)(uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static void dcv_wr16(uint8_t *p, int32_t v)
{
    p[0] = (uint8_t)(v & 0xff);
    p[1] = (uint8_t)((v >> 8) & 0xff);
}

static int dcv_scale_50(uint8_t *buf)
{
    uint32_t z, k;
    for (z = 0u; z < DCV_ZONES; z++) {
        uint8_t *rec = buf + DCV_DATA_OFF + z * (DCV_TAPS * 2u);
        int32_t sum = 0;
        int32_t out_sum = 0;
        int32_t c;
        for (k = 0u; k < DCV_TAPS; k++) {
            int32_t v = (int32_t)dcv_rd16(rec + 2u * k);
            int32_t s = dcv_half_round(v);
            sum += v;
            out_sum += s;
            dcv_wr16(rec + 2u * k, s);
        }
        c = (int32_t)dcv_rd16(rec + 2u * DCV_CENTRE_TAP) + dcv_half_round(sum) - out_sum;
        if (c < -32768 || c > 32767)
            return -1;
        dcv_wr16(rec + 2u * DCV_CENTRE_TAP, c);
    }
    return 0;
}

static unsigned dcv_apply(int on)
{
    unsigned i;
    unsigned active_mask = 0u;
    int dir_ok = on ? dcv_staging_dir_ok() : 0;

    for (i = 0u; i < DCV_TBL_COUNT; i++) {
        uint32_t h;
        if (dcv_read_exact(g_dcv_specs[i].dst_path, g_dcv_buf, DCV_TBL_BYTES) != 0)
            continue;
        h = dcv_fnv1a(g_dcv_buf, DCV_TBL_BYTES);

        if (on) {
            if (h == g_dcv_specs[i].soft50_fnv) {
                if (dcv_own_mount(i))
                    active_mask |= (1u << i);
                continue;
            }
            if (h != g_dcv_specs[i].stock_fnv || !dir_ok)
                continue;
            if (dcv_scale_50(g_dcv_buf) != 0 ||
                dcv_fnv1a(g_dcv_buf, DCV_TBL_BYTES) != g_dcv_specs[i].soft50_fnv)
                continue;
            if (dcv_write_file(g_dcv_specs[i].src_path, g_dcv_buf, DCV_TBL_BYTES) != 0)
                continue;
            if (a7r3_sys4(A7R3_SYS_MOUNT,
                          (long)(uintptr_t)g_dcv_specs[i].src_path,
                          (long)(uintptr_t)g_dcv_specs[i].dst_path,
                          0L, A7R3_MS_BIND, 0L, 0L) < 0L)
                continue;
            if (dcv_read_exact(g_dcv_specs[i].dst_path, g_dcv_buf, DCV_TBL_BYTES) != 0 ||
                dcv_fnv1a(g_dcv_buf, DCV_TBL_BYTES) != g_dcv_specs[i].soft50_fnv ||
                !dcv_own_mount(i)) {
                a7r3_sys2(A7R3_SYS_UMOUNT2,
                          (long)(uintptr_t)g_dcv_specs[i].dst_path,
                          A7R3_MNT_DETACH);
                continue;
            }
            active_mask |= (1u << i);
        } else {
            if (h == g_dcv_specs[i].stock_fnv || !dcv_own_mount(i))
                continue;
            a7r3_sys2(A7R3_SYS_UMOUNT2,
                      (long)(uintptr_t)g_dcv_specs[i].dst_path,
                      A7R3_MNT_DETACH);
            if (dcv_read_exact(g_dcv_specs[i].dst_path, g_dcv_buf, DCV_TBL_BYTES) != 0 ||
                dcv_fnv1a(g_dcv_buf, DCV_TBL_BYTES) != g_dcv_specs[i].stock_fnv)
                active_mask |= (1u << i);
        }
    }
    return active_mask;
}

static unsigned long g_cc_base;
static volatile unsigned long *g_movrec_vt_slot;
static unsigned long g_orig_movrec_getsub;
static vid_getsub_fn g_real_movrec_getsub;

static volatile unsigned g_slot_lock;
static struct movrec_slot g_slots[MOVREC_PATCH_MAX];
static unsigned g_slot_cnt;

static void slot_lock_acquire(void)
{
    while (__sync_lock_test_and_set(&g_slot_lock, 1u) != 0u)
        ;
}

static void slot_lock_release(void)
{
    __sync_lock_release(&g_slot_lock);
}

static long video_kcmd_query(void)
{
    return a7r3_sys3(A7R3_SYS_WRITE, (long)A7R3_LUT_FD_VIDEO, 0L, (long)A7R3_VID_CMD_QUERY);
}

static long video_kcmd_nr_query(void)
{
    return a7r3_sys3(A7R3_SYS_WRITE, (long)A7R3_LUT_FD_VIDEO, 0L, (long)A7R3_VID_CMD_NR_QUERY);
}

static long video_kcmd_unhook(void)
{
    return a7r3_sys3(A7R3_SYS_WRITE, (long)A7R3_LUT_FD_VIDEO, 0L, (long)A7R3_VID_CMD_UNHOOK);
}

static const struct vid_preset_desc *find_preset(unsigned val)
{
    unsigned i;
    for (i = 0u; i < VID_PRESET_COUNT; i++) {
        if (g_vid_presets[i].virt_val == val)
            return &g_vid_presets[i];
    }
    return NULL;
}

static uint16_t effective_mbps(const struct vid_preset_desc *p)
{
    if (!p || p->bitrate_mbps == 0u)
        return 0u;
    if (p->bitrate_mbps == 200u && g_max_tier == 1)
        return 250u;
    return p->bitrate_mbps;
}

static uint8_t effective_oversample(const struct vid_preset_desc *p)
{
    if (!p || !p->want_oversample)
        return A7R3_VID_OS_OFF;
    if (g_os_mode == 1)
        return A7R3_VID_OS_FF4K;
    if (g_os_mode == 2)
        return A7R3_VID_OS_S35_5K;
    return A7R3_VID_OS_AUTO;
}

/* Arm the MP4 muxer hooks before the kernel switches the encoder to HEVC,
   otherwise the file stays labelled AVC. Arming failure falls back to H.264. */
static void sync_hevc_mux(void)
{
    if (g_vid_enabled && g_codec_mode == 1) {
        if (!a7r3_hevc_mux_install()) {
            g_codec_mode = 0;
            a7r3_log_str("SDK_VID_HEVC_MUX_FAIL=1\n");
        }
    } else {
        a7r3_hevc_mux_remove();
    }
}

static void push_kernel_config(void)
{
    A7r3VideoConfig cfg;
    const struct vid_preset_desc *p = g_active_virt_val ? find_preset(g_active_virt_val) : NULL;
    long rc;

    if (!g_vid_ready && !g_nr_ready)
        return;

    if (g_vid_ready)
        sync_hevc_mux();

    cfg.magic = A7R3_VID_MAGIC;
    cfg.flags = (g_vid_ready && g_vid_enabled) ? A7R3_VID_FLAG_ENABLED : 0u;
    if (g_vid_ready && g_vid_enabled && g_codec_mode == 1)
        cfg.flags |= A7R3_VID_FLAG_HEVC;
    if (g_nr_ready && g_nr_mode >= 1)
        cfg.flags |= A7R3_VID_FLAG_NR_MOV;
    if (g_nr_ready && g_nr_mode >= 2)
        cfg.flags |= A7R3_VID_FLAG_NR_STL;
    if (g_vid_ready && g_vid_enabled && g_chroma_mode >= 1)
        cfg.flags |= A7R3_VID_FLAG_CHROMA422;
    if (g_vid_ready && g_vid_enabled && g_chroma_mode >= 2)
        cfg.flags |= A7R3_VID_FLAG_BIT10;
    cfg.bitrate_mbps = (g_vid_ready && g_vid_enabled && p) ? effective_mbps(p) : 0u;
    cfg.oversample = (g_vid_ready && g_vid_enabled && p) ? effective_oversample(p) : A7R3_VID_OS_OFF;
    cfg.gop_mode = (g_vid_ready && g_vid_enabled) ? (uint8_t)g_gop_mode : (uint8_t)A7R3_VID_GOP_STOCK;
    cfg.reserved = 0u;

    rc = a7r3_sys3(A7R3_SYS_WRITE, (long)A7R3_LUT_FD_VIDEO,
                   (long)(uintptr_t)&cfg, (long)sizeof(cfg));
    if (rc < 0L)
        a7r3_log_hex("SDK_VID_KERR=", (unsigned long)(-rc));
}

static void init_preset_props(void)
{
    unsigned i;
    for (i = 0u; i < VID_PRESET_COUNT; i++) {
        uint32_t title_id = STR_SYN_VID_PRESET_BASE + i * 2u;
        uint32_t guide_id = STR_SYN_VID_PRESET_BASE + i * 2u + 1u;
        uint32_t val = (uint32_t)g_vid_presets[i].virt_val;

        g_preset_prop_recs[i][0] = (struct vid_prop_rec){ 0x00, 0, title_id };
        g_preset_prop_recs[i][1] = (struct vid_prop_rec){ 0x02, 0, g_vid_presets[i].icon_resid };
        g_preset_prop_recs[i][2] = (struct vid_prop_rec){ 0x06, 0, guide_id };
        g_preset_prop_recs[i][3] = (struct vid_prop_rec){ 0x0b, 1, 3u };
        g_preset_prop_recs[i][4] = (struct vid_prop_rec){ 0x0c, 1, 2u };
        g_preset_prop_recs[i][5] = (struct vid_prop_rec){ 0x0f, 1, val };
        g_preset_prop_recs[i][6] = (struct vid_prop_rec){ 0x10, 1, val };
        g_preset_props[i].recs = g_preset_prop_recs[i];
        g_preset_props[i].count = 7;
    }
}

static int node_get_val_id(const struct vid_cmn_node *n, uint32_t *out_val)
{
    const struct vid_props *p;
    int i;
    if (!n || !a7r3_pm_readable(n, sizeof(*n)))
        return 0;
    p = n->properties;
    if (!p || !a7r3_pm_readable(p, sizeof(*p)))
        return 0;
    if (p->count <= 0 || p->count > 32 || !p->recs ||
        !a7r3_pm_readable(p->recs, (unsigned)p->count * sizeof(struct vid_prop_rec)))
        return 0;
    for (i = 0; i < p->count; i++) {
        if (p->recs[i].key == 0x0f) {
            *out_val = p->recs[i].value;
            return 1;
        }
    }
    return 0;
}

static void movrec_upgrade_node(struct vid_cmn_node *node)
{
    const void *root_props;
    const struct vid_cmn_node *c0;
    struct movrec_slot *slot = NULL;
    uint32_t stock_vals[MOVREC_MAX_STOCK];
    int stock_cnt;
    unsigned i, k, p_idx;
    int extra_cnt = 0;
    int child_depth;

    if (!g_vid_enabled || !g_cc_base || !node || !a7r3_pm_writable(node, sizeof(*node)))
        return;

    root_props = (const void *)(g_cc_base + CC_MOVREC_ROOT_PROPS_OFF);
    if (node->properties != root_props || node->count <= 0 || node->count > (int)MOVREC_MAX_STOCK ||
        !node->children || !a7r3_pm_readable(node->children, (unsigned)node->count * sizeof(void *)))
        return;

    c0 = (const struct vid_cmn_node *)node->children[0];
    if (!c0 || !a7r3_pm_readable(c0, sizeof(*c0)))
        return;

    slot_lock_acquire();
    for (i = 0u; i < g_slot_cnt; i++) {
        if (g_slots[i].node == node) {
            if (node->children == g_slots[i].children) {
                slot_lock_release();
                return;
            }
            slot = &g_slots[i];
            break;
        }
    }
    if (!slot) {
        if (g_slot_cnt >= MOVREC_PATCH_MAX) {
            slot_lock_release();
            return;
        }
        slot = &g_slots[g_slot_cnt++];
    }

    stock_cnt = node->count;
    for (k = 0u; k < (unsigned)stock_cnt; k++) {
        uint32_t v = 0xffffffffu;
        const struct vid_cmn_node *ch = (const struct vid_cmn_node *)node->children[k];
        if (node_get_val_id(ch, &v) && v >= VID_VIRT_VAL_BASE) {
            slot_lock_release();
            return;
        }
        stock_vals[k] = v;
        slot->children[k] = node->children[k];
    }

    child_depth = (c0->depth > 0) ? c0->depth : (node->depth + 1);
    for (p_idx = 0u; p_idx < VID_PRESET_COUNT; p_idx++) {
        int matched = 0;
        for (k = 0u; k < (unsigned)stock_cnt; k++) {
            if (stock_vals[k] == g_vid_presets[p_idx].base_stock_val) {
                matched = 1;
                break;
            }
        }
        if (matched) {
            struct vid_cmn_node *dst = &slot->extra[extra_cnt];
            dst->vptr = c0->vptr;
            dst->children = NULL;
            dst->count = 0;
            dst->properties = &g_preset_props[p_idx];
            dst->parent = node;
            dst->depth = child_depth;
            dst->selected = -1;
            dst->selectable = (c0->selectable > 0) ? (stock_cnt + 1 + extra_cnt) : c0->selectable;
            dst->physical = (c0->physical > 0) ? (stock_cnt + 1 + extra_cnt) : c0->physical;
            dst->state = c0->state ? c0->state : 1u;
            slot->children[stock_cnt + extra_cnt] = dst;
            extra_cnt++;
        }
    }

    if (extra_cnt == 0) {
        if (slot == &g_slots[g_slot_cnt - 1u])
            g_slot_cnt--;
        slot_lock_release();
        return;
    }

    slot->node = node;
    slot->orig_children = node->children;
    slot->orig_count = stock_cnt;

    a7r3_dsb();
    node->children = slot->children;
    a7r3_dsb();
    node->count = stock_cnt + extra_cnt;
    a7r3_dsb();

    slot_lock_release();
}

static void restore_all_movrec_nodes(void)
{
    unsigned i;
    slot_lock_acquire();
    for (i = 0u; i < g_slot_cnt; i++) {
        struct movrec_slot *slot = &g_slots[i];
        struct vid_cmn_node *node = slot->node;
        if (node && a7r3_pm_writable(node, sizeof(*node)) &&
            node->children == slot->children && slot->orig_children) {
            if (node->selected >= slot->orig_count)
                node->selected = -1;
            node->count = slot->orig_count;
            a7r3_dsb();
            node->children = slot->orig_children;
            a7r3_dsb();
        }
    }
    g_slot_cnt = 0u;
    slot_lock_release();
}

__attribute__((noinline))
static int movrec_getsub_hook(struct vid_cmn_node *self, void ***out_children, int *out_count)
{
    if (g_vid_enabled && self && g_cc_base &&
        self->properties == (const void *)(g_cc_base + CC_MOVREC_ROOT_PROPS_OFF)) {
        movrec_upgrade_node(self);
    }
    return g_real_movrec_getsub(self, out_children, out_count);
}

int a7r3_video_mod_install(void)
{
    unsigned long cc_base;
    long rc, nr_rc;

    if (g_vid_installed)
        return 0;

    g_dcv_ready = 1;
    g_dcv_mode = (dcv_own_mount(0u) || dcv_own_mount(1u)) ? 1 : 0;
    nr_rc = video_kcmd_nr_query();
    g_nr_ready = (nr_rc >= 0L) ? 1 : 0;
    g_nr_mode = 0;

    cc_base = a7r3_mod_base("/CautionConfig.so");
    rc = cc_base ? video_kcmd_query() : -1L;
    if (cc_base && rc >= 0L) {
        volatile unsigned long *vt_slot;
        init_preset_props();
        g_cc_base = cc_base;

        vt_slot = (volatile unsigned long *)(cc_base + CC_MOVREC_VTABLE_GETSUB_SLOT);
        if (a7r3_pm_writable((const void *)vt_slot, 4u) &&
            *vt_slot == (cc_base + CC_GETSUB_REAL)) {
            g_orig_movrec_getsub = *vt_slot;
            g_real_movrec_getsub = (vid_getsub_fn)(uintptr_t)(*vt_slot);
            a7r3_dsb();
            *vt_slot = (unsigned long)(uintptr_t)&movrec_getsub_hook;
            a7r3_dsb();
            g_movrec_vt_slot = vt_slot;
            a7r3_log_hex("SDK_VID_CC_HOOK=", 1UL);
        } else {
            a7r3_log_hex("SDK_VID_CC_HOOK=", 0UL);
        }

        g_vid_ready = 1;
        g_vid_enabled = (rc > 0L) ? 1 : 0;
        g_os_mode = 0;
        g_gop_mode = 0;
        g_max_tier = 0;
        g_codec_mode = 0;
        g_chroma_mode = 0;
        g_active_virt_val = 0u;
    } else {
        g_vid_ready = 0;
    }

    g_vid_installed = 1;
    a7r3_log_hex("SDK_VID_READY=",
                 ((unsigned long)g_dcv_ready << 20) |
                 ((unsigned long)g_nr_ready << 16) |
                 ((unsigned long)g_vid_ready << 8) |
                 (unsigned long)g_vid_enabled);
    return 0;
}

void a7r3_video_mod_remove(void)
{
    if (!g_vid_installed)
        return;

    g_vid_enabled = 0;
    g_nr_mode = 0;
    g_chroma_mode = 0;
    g_active_virt_val = 0u;
    if (g_dcv_ready && g_dcv_mode)
        (void)dcv_apply(0);
    g_dcv_mode = 0;
    a7r3_hevc_mux_remove();
    restore_all_movrec_nodes();
    if (g_vid_ready || g_nr_ready)
        video_kcmd_unhook();

    if (g_movrec_vt_slot) {
        *g_movrec_vt_slot = g_orig_movrec_getsub;
        g_movrec_vt_slot = NULL;
        a7r3_dsb();
    }

    g_cc_base = 0UL;
    g_vid_ready = 0;
    g_nr_ready = 0;
    g_dcv_ready = 0;
    g_vid_installed = 0;
    a7r3_log_hex("SDK_VID_RESTORED=", 1UL);
}

int a7r3_video_mod_is_ready(void)
{
    return g_vid_installed && g_vid_ready;
}

int a7r3_video_mod_nr_is_ready(void)
{
    return g_vid_installed && g_nr_ready;
}

int a7r3_video_mod_dcv_is_ready(void)
{
    return g_vid_installed && g_dcv_ready;
}

int a7r3_video_mod_get_enabled(void)
{
    return g_vid_enabled ? 1 : 0;
}

void a7r3_video_mod_set_enabled(int on)
{
    int want = on ? 1 : 0;
    if (!a7r3_video_mod_is_ready())
        return;
    if (!want) {
        g_vid_enabled = 0;
        g_active_virt_val = 0u;
        a7r3_hevc_mux_remove();
        restore_all_movrec_nodes();
        push_kernel_config();
        a7r3_log_hex("SDK_VID_SET=", 0UL);
        return;
    }
    g_vid_enabled = 1;
    push_kernel_config();
    a7r3_log_hex("SDK_VID_SET=", 1UL);
}

int a7r3_video_mod_get_os_mode(void)
{
    return g_os_mode;
}

void a7r3_video_mod_set_os_mode(int mode)
{
    if (mode < 0 || mode >= (int)A7R3_VID_OS_OPT_COUNT)
        mode = 0;
    g_os_mode = mode;
    if (g_vid_enabled)
        push_kernel_config();
}

int a7r3_video_mod_get_gop_mode(void)
{
    return g_gop_mode;
}

void a7r3_video_mod_set_gop_mode(int mode)
{
    if (mode < 0 || mode >= (int)A7R3_VID_GOP_OPT_COUNT)
        mode = 0;
    g_gop_mode = mode;
    if (g_vid_enabled)
        push_kernel_config();
}

int a7r3_video_mod_get_max_tier(void)
{
    return g_max_tier;
}

void a7r3_video_mod_set_max_tier(int tier)
{
    if (tier < 0 || tier >= (int)A7R3_VID_TIER_OPT_COUNT)
        tier = 0;
    g_max_tier = tier;
    if (g_vid_enabled)
        push_kernel_config();
}

int a7r3_video_mod_get_codec(void)
{
    return g_codec_mode;
}

void a7r3_video_mod_set_codec(int mode)
{
    if (mode < 0 || mode >= (int)A7R3_VID_CODEC_OPT_COUNT)
        mode = 0;
    g_codec_mode = mode;
    if (g_vid_enabled)
        push_kernel_config();
}

int a7r3_video_mod_get_nr_mode(void)
{
    return g_nr_mode;
}

void a7r3_video_mod_set_nr_mode(int mode)
{
    if (mode < 0 || mode >= (int)A7R3_VID_NR_OPT_COUNT)
        mode = 0;
    if (!a7r3_video_mod_nr_is_ready()) {
        g_nr_mode = 0;
        return;
    }
    g_nr_mode = mode;
    push_kernel_config();
    a7r3_log_hex("SDK_VID_NR=", (unsigned long)g_nr_mode);
}

int a7r3_video_mod_get_dcv_mode(void)
{
    return g_dcv_mode;
}

void a7r3_video_mod_set_dcv_mode(int mode)
{
    unsigned mask;
    int want = mode ? 1 : 0;
    if (!a7r3_video_mod_dcv_is_ready()) {
        g_dcv_mode = 0;
        return;
    }
    mask = dcv_apply(want);
    g_dcv_mode = want ? ((mask != 0u) ? 1 : 0) : 0;
    a7r3_log_hex("SDK_VID_DCV=", ((unsigned long)want << 8) | (unsigned long)mask);
}

int a7r3_video_mod_get_chroma(void)
{
    return g_chroma_mode;
}

void a7r3_video_mod_set_chroma(int mode)
{
    if (mode < 0 || mode >= (int)A7R3_VID_CHROMA_OPT_COUNT)
        mode = 0;
    if (!a7r3_video_mod_is_ready()) {
        g_chroma_mode = 0;
        return;
    }
    g_chroma_mode = mode;
    if (g_vid_enabled)
        push_kernel_config();
    a7r3_log_hex("SDK_VID_CHROMA=", (unsigned long)g_chroma_mode);
}

void a7r3_video_mod_reset(void)
{
    g_os_mode = 0;
    g_gop_mode = 0;
    g_max_tier = 0;
    g_codec_mode = 0;
    g_nr_mode = 0;
    g_chroma_mode = 0;
    g_active_virt_val = 0u;
    if (a7r3_video_mod_dcv_is_ready())
        a7r3_video_mod_set_dcv_mode(0);
    if (a7r3_video_mod_is_ready())
        a7r3_video_mod_set_enabled(0);
    else if (a7r3_video_mod_nr_is_ready())
        push_kernel_config();
}

void a7r3_video_mod_on_menu_root(void *menu_root)
{
    (void)menu_root;
}

void a7r3_video_mod_on_popup_open(void *node)
{
    struct vid_cmn_node *n = (struct vid_cmn_node *)node;
    if (!g_vid_enabled || !n || !g_cc_base || !a7r3_pm_readable(n, sizeof(*n)))
        return;
    if (n->properties == (const void *)(g_cc_base + CC_MOVREC_ROOT_PROPS_OFF))
        movrec_upgrade_node(n);
}

const char *a7r3_video_mod_lookup_utf8(unsigned res_id)
{
    unsigned rel;
    unsigned idx;
    const struct vid_preset_desc *p;

    if (res_id < STR_SYN_VID_PRESET_BASE)
        return NULL;
    rel = res_id - STR_SYN_VID_PRESET_BASE;
    idx = rel >> 1;
    if (idx >= VID_PRESET_COUNT)
        return NULL;
    p = &g_vid_presets[idx];
    if ((rel & 1u) == 0u)
        return (g_max_tier == 1 && p->title_250m) ? p->title_250m : p->title;
    return (g_max_tier == 1 && p->guide_250m) ? p->guide_250m : p->guide;
}

int a7r3_video_mod_mgr_get_value(void *mgr, a7r3_vid_mgr_get_fn real_get,
                                 a7r3_vid_mgr_qval_fn real_dis_val, int *out_val)
{
    int rc = real_get(mgr, 8, out_val);
    if (!g_vid_enabled || rc == 0 || !out_val)
        return rc;
    if (g_active_virt_val != 0u) {
        const struct vid_preset_desc *p = find_preset(g_active_virt_val);
        if (p && *out_val == (int)p->base_stock_val &&
            (!real_dis_val || real_dis_val(mgr, 8, (int)p->base_stock_val) == 0)) {
            *out_val = (int)p->virt_val;
        } else {
            g_active_virt_val = 0u;
            push_kernel_config();
        }
    }
    return rc;
}

int a7r3_video_mod_mgr_set_value(void *mgr, a7r3_vid_mgr_set_fn real_set, int val)
{
    if (g_vid_enabled && val >= (int)VID_VIRT_VAL_BASE) {
        const struct vid_preset_desc *p = find_preset((unsigned)val);
        if (p) {
            int rc;
            g_active_virt_val = (unsigned)val;
            rc = real_set(mgr, 8, (int)p->base_stock_val);
            push_kernel_config();
            return rc;
        }
    }
    g_active_virt_val = 0u;
    {
        int rc = real_set(mgr, 8, val);
        if (g_vid_enabled)
            push_kernel_config();
        return rc;
    }
}

int a7r3_video_mod_mgr_is_disable_val(void *mgr, a7r3_vid_mgr_qval_fn real_dis_val, int val)
{
    if (g_vid_enabled && val >= (int)VID_VIRT_VAL_BASE) {
        const struct vid_preset_desc *p = find_preset((unsigned)val);
        if (p)
            return real_dis_val(mgr, 8, (int)p->base_stock_val);
    }
    return real_dis_val(mgr, 8, val);
}

int a7r3_video_mod_mgr_is_grayout_val(void *mgr, a7r3_vid_mgr_qval_fn real_gray_val, int val)
{
    if (g_vid_enabled && val >= (int)VID_VIRT_VAL_BASE) {
        const struct vid_preset_desc *p = find_preset((unsigned)val);
        if (p)
            return real_gray_val(mgr, 8, (int)p->base_stock_val);
    }
    return real_gray_val(mgr, 8, val);
}
