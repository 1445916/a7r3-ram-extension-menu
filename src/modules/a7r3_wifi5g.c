#include "a7r3_wifi5g.h"
#include "a7r3_sys.h"

/* Verified A7R3 v3.10 libbackup.so exports (Thumb) */
#define LIBBKP_READ_REAL      0x00001205UL /* int Backup_read(uint32_t id, void *out_buf) */
#define LIBBKP_READ_4B_REAL   0x00001235UL /* uint32_t Backup_read_4Byte(uint32_t id) */
#define LIBBKP_WRITE_REAL     0x00001359UL /* int Backup_write(uint32_t subsys, uint32_t id, const void *buf) */
#define LIBBKP_NREAD_REAL     0x0000169dUL /* int Backup_nread(uint32_t id, void *out_buf, unsigned int max_len) */

/* Verified A7R3 v3.10 GOT slots for 5GHz NVRAM/band/channel Backup lookups */
#define WLR_BACKUP_READ_GOT   0x00008210UL /* libWlanResource.so */
#define WLR_BACKUP_READ4B_GOT 0x00008384UL /* libWlanResource.so */
#define NS_BACKUP_READ_GOT    0x000a7228UL /* libNetService.so */
#define NS_BACKUP_WRITE_GOT   0x000a7fb0UL /* libNetService.so */
#define NFC_BACKUP_NREAD_GOT  0x0000e360UL /* libInfraNfc.so */
#define ISS_BACKUP_READ_GOT   0x00023388UL /* libInfraStreamingServer.so */

/* Verified A7R3 v3.10 libInfraStreamingServer.so .bss override slots */
#define ISS_BSS_COMPRESSRATE  0x000237b0UL /* u8:  stock 11, boosted 8 */
#define ISS_BSS_FRAMERATE     0x00023896UL /* u16: stock 0x1e00 (30fps) */
#define ISS_BSS_FORCE_BACKUP  0x000238a0UL /* u8:  stock 0, boosted 1 */
#define ISS_BSS_JPEG_SIZEMAX  0x000238a4UL /* u32: stock 50 KiB, boosted 110 KiB */
#define ISS_BSS_WIDTH         0x000238b4UL /* u16: stock 640, boosted 1024 */

/* Verified A7R3 v3.10 libNetService.so NsP2PStartGroupOwner band sites */
#define NS_GO_FN_OFF          0x0005da10UL /* anchor: d3 4a 00 23 */
#define NS_GO_SITE_SETBAND    0x0005dc70UL /* 01 20 <-> 02 20 (NsMiscSetGOBand) */
#define NS_GO_SITE_SUPPCH     0x0005dcc2UL /* 01 20 <-> 02 20 (NsMiscIsSupportChannel) */
#define NS_GO_SITE_RANDSEL    0x0005dcd2UL /* 01 21 <-> 02 21 (NsMiscRandomSelectFreq) */

/* Backup IDs virtualized in Pure RAM (zero Flash writes) */
#define BKP_ID_NVRAM_PWR_DIR  0x01071563u /* 00=low, 01=high */
#define BKP_ID_NVRAM_TBL_IDX  0x00a50006u /* 02 -> bcm4339_H_02.txt (XR/76, 5GHz ch 36-64/149-165) */
#define BKP_ID_GO_BAND_CH     0x013e0022u /* { 0x02 (5GHz), 0x95 (ch149 = 5745MHz) } */
#define BKP_ID_WIFI_PWR_SAVE  0x013e0032u /* 01=p2p_noa 50% sleep, 00=disabled */
#define BKP_ID_ISS_FORCE      0x01710000u /* 00=stock App req, 01=force EE params */
#define BKP_ID_ISS_COMPRESS   0x01710001u /* compression ratio (5..40) */
#define BKP_ID_ISS_WIDTH      0x01710002u /* JPEG width (640 / 1024) */
#define BKP_ID_ISS_FPS        0x01710003u /* framerate 8.8 fixed (0x1e00 = 30fps) */
#define BKP_ID_ISS_SIZEMAX    0x01710004u /* JPEG max KiB (50..300) */

#define WIFI5G_LV_WIDTH       1024u
#define WIFI5G_LV_FPS         0x1e00u
#define WIFI5G_LV_COMPRESS    8u
#define WIFI5G_LV_SIZEMAX     110u

#define A7R3_SYS_MPROTECT     125L
#define A7R3_SYS_CACHEFLUSH   0xF0002L

#define WIFI5G_GOT_MAX        6u

typedef int (*w5g_backup_read_fn)(uint32_t id, void *out_buf);
typedef uint32_t (*w5g_backup_read_4b_fn)(uint32_t id);
typedef int (*w5g_backup_write_fn)(uint32_t subsys, uint32_t id, const void *buf);
typedef int (*w5g_backup_nread_fn)(uint32_t id, void *out_buf, unsigned int max_len);

static int g_wifi5g_installed;
static int g_wifi5g_ready;
static volatile int g_wifi5g_enabled;
static volatile int g_wifi5g_mode;
static volatile unsigned char g_active_ch = 149u;
static volatile unsigned g_auto_seq;
static volatile unsigned long g_bk_hits;
static volatile unsigned long g_noa_hits;
static volatile unsigned long g_lv_hits;
static volatile unsigned long g_wr_absorbed;
static unsigned long g_ns_base;
static unsigned long g_iss_base;
static int g_tcp_tuned;
static int g_lv_tuned;
static int g_glom_mounted;

/* Pure-RAM SDIO TXGLOM + RXCHAIN v3 kmod micro-patcher */
#define GLOM_STAGE_DIR       "/tmp_bt/wifi_glom"
#define GLOM_MMAP_BYTES      524288u
#define GLOM_MMAP_PRIV_ANON  0x22 /* MAP_PRIVATE | MAP_ANONYMOUS */
#define GLOM_MS_REMOUNT      32L
#define GLOM_S_IFMT          0170000u
#define GLOM_S_IFREG         0100000u
#define GLOM_S_IFDIR         0040000u

#define MMCIO_DST_PATH       "/usr/kmod/mmcioWrapper.ko"
#define MMCIO_SRC_PATH       "/tmp_bt/wifi_glom/mmcioWrapper.ko"
#define MMCIO_SIZE_BYTES     6760u
#define MMCIO_STOCK_FNV      0x9704024fu
#define MMCIO_GLOM_FNV       0xfed621aau

#define BCMDHD_DST_PATH      "/usr/kmod/bcmdhd.ko"
#define BCMDHD_SRC_PATH      "/tmp_bt/wifi_glom/bcmdhd.ko"
#define BCMDHD_SIZE_BYTES    492476u
#define BCMDHD_STOCK_FNV     0xe7c49b99u
#define BCMDHD_GLOM_FNV      0x0552e4fdu

static w5g_backup_read_fn g_real_backup_read;
static w5g_backup_read_4b_fn g_real_backup_read_4b;
static w5g_backup_write_fn g_real_backup_write;
static w5g_backup_nread_fn g_real_backup_nread;

static volatile unsigned long *g_got_slots[WIFI5G_GOT_MAX];
static unsigned long g_got_orig[WIFI5G_GOT_MAX];

static int verify_ns_band_sites(unsigned long ns_base)
{
    static const struct {
        unsigned long off;
        unsigned char op;
    } sites[3] = {
        { NS_GO_SITE_SETBAND, 0x20u },
        { NS_GO_SITE_SUPPCH,  0x20u },
        { NS_GO_SITE_RANDSEL, 0x21u },
    };
    const volatile unsigned char *anchor =
        (const volatile unsigned char *)(ns_base + NS_GO_FN_OFF);
    int i;

    if (!a7r3_pm_readable((const void *)anchor, 4u))
        return 0;
    if (anchor[0] != 0xd3u || anchor[1] != 0x4au ||
        anchor[2] != 0x00u || anchor[3] != 0x23u)
        return 0;

    for (i = 0; i < 3; i++) {
        const volatile unsigned char *p =
            (const volatile unsigned char *)(ns_base + sites[i].off);
        if (!a7r3_pm_readable((const void *)p, 2u))
            return 0;
        if (p[1] != sites[i].op || (p[0] != 0x01u && p[0] != 0x02u))
            return 0;
    }
    return 1;
}

static int patch_ns_band(unsigned char val)
{
    static const unsigned long sites[3] = {
        NS_GO_SITE_SETBAND,
        NS_GO_SITE_SUPPCH,
        NS_GO_SITE_RANDSEL,
    };
    unsigned long page;
    int i;

    if (!g_ns_base)
        return -1;

    page = (g_ns_base + NS_GO_SITE_SETBAND) & ~0xFFFUL;
    if (a7r3_sys3(A7R3_SYS_MPROTECT, (long)page, 0x2000L, 7L) != 0L) {
        a7r3_log_str("SDK_WIFI5G_MPROT=FAIL\n");
        return -1;
    }

    for (i = 0; i < 3; i++) {
        volatile unsigned char *p = (volatile unsigned char *)(g_ns_base + sites[i]);
        p[0] = val;
    }

    a7r3_dsb();
    (void)a7r3_sys3(A7R3_SYS_CACHEFLUSH, (long)page, (long)(page + 0x2000UL), 0L);
    (void)a7r3_sys3(A7R3_SYS_MPROTECT, (long)page, 0x2000L, 5L);
    return 0;
}

static unsigned char pick_auto_channel(void)
{
    static const unsigned char non_dfs_chs[8] = {
        36u, 40u, 44u, 48u, 149u, 153u, 157u, 161u
    };
    unsigned idx = (a7r3_now_ms() ^ g_auto_seq++) & 7u;
    return non_dfs_chs[idx];
}

static unsigned char mode_to_channel(int mode)
{
    switch (mode) {
    case A7R3_WIFI5G_MODE_CH36:  return 36u;
    case A7R3_WIFI5G_MODE_CH44:  return 44u;
    case A7R3_WIFI5G_MODE_CH149: return 149u;
    case A7R3_WIFI5G_MODE_CH161: return 161u;
    case A7R3_WIFI5G_MODE_AUTO:  return pick_auto_channel();
    default:                     return 149u;
    }
}

__attribute__((noinline))
static int wifi5g_backup_read_hook(uint32_t id, void *out_buf)
{
    if (g_wifi5g_enabled && out_buf) {
        unsigned char *dst = (unsigned char *)out_buf;
        if (id == BKP_ID_NVRAM_PWR_DIR) {
            if (g_wifi5g_mode == A7R3_WIFI5G_MODE_AUTO)
                g_active_ch = pick_auto_channel();
            dst[0] = 0x01u;
            g_bk_hits++;
            return 1;
        }
        if (id == BKP_ID_NVRAM_TBL_IDX) {
            dst[0] = 0x02u;
            g_bk_hits++;
            return 1;
        }
        if (id == BKP_ID_GO_BAND_CH) {
            unsigned char ch = g_active_ch ? g_active_ch : 149u;
            dst[0] = 0x02u;
            dst[1] = ch;
            g_bk_hits++;
            return 2;
        }
        if (id == BKP_ID_WIFI_PWR_SAVE) {
            dst[0] = 0x00u;
            g_noa_hits++;
            g_bk_hits++;
            return 1;
        }
        if (id == BKP_ID_ISS_FORCE) {
            dst[0] = 1u;
            g_lv_hits++;
            g_bk_hits++;
            return 1;
        }
        if (id == BKP_ID_ISS_COMPRESS) {
            dst[0] = (unsigned char)WIFI5G_LV_COMPRESS;
            g_lv_hits++;
            g_bk_hits++;
            return 1;
        }
        if (id == BKP_ID_ISS_WIDTH) {
            dst[0] = (unsigned char)(WIFI5G_LV_WIDTH & 0xffu);
            dst[1] = (unsigned char)(WIFI5G_LV_WIDTH >> 8);
            g_lv_hits++;
            g_bk_hits++;
            return 2;
        }
        if (id == BKP_ID_ISS_FPS) {
            dst[0] = (unsigned char)(WIFI5G_LV_FPS & 0xffu);
            dst[1] = (unsigned char)(WIFI5G_LV_FPS >> 8);
            g_lv_hits++;
            g_bk_hits++;
            return 2;
        }
        if (id == BKP_ID_ISS_SIZEMAX) {
            uint32_t v = WIFI5G_LV_SIZEMAX;
            dst[0] = (unsigned char)(v & 0xffu);
            dst[1] = (unsigned char)((v >> 8) & 0xffu);
            dst[2] = (unsigned char)((v >> 16) & 0xffu);
            dst[3] = (unsigned char)((v >> 24) & 0xffu);
            g_lv_hits++;
            g_bk_hits++;
            return 4;
        }
    }
    return g_real_backup_read ? g_real_backup_read(id, out_buf) : -1;
}

__attribute__((noinline))
static uint32_t wifi5g_backup_read_4b_hook(uint32_t id)
{
    if (g_wifi5g_enabled) {
        if (id == BKP_ID_NVRAM_PWR_DIR) {
            if (g_wifi5g_mode == A7R3_WIFI5G_MODE_AUTO)
                g_active_ch = pick_auto_channel();
            g_bk_hits++;
            return 1u;
        }
        if (id == BKP_ID_NVRAM_TBL_IDX) {
            g_bk_hits++;
            return 2u;
        }
        if (id == BKP_ID_GO_BAND_CH) {
            unsigned char ch = g_active_ch ? g_active_ch : 149u;
            g_bk_hits++;
            return 0x00000002u | ((uint32_t)ch << 8);
        }
        if (id == BKP_ID_WIFI_PWR_SAVE) {
            g_noa_hits++;
            g_bk_hits++;
            return 0u;
        }
    }
    return g_real_backup_read_4b ? g_real_backup_read_4b(id) : 0u;
}

static int write_sysctl_str(const char *path, const char *val)
{
    int fd;
    size_t len = 0u;
    long wr;

    while (val[len] != '\0')
        len++;

    fd = a7r3_open(path, A7R3_O_WRONLY, 0);
    if (fd < 0)
        return -1;
    wr = a7r3_write(fd, val, len);
    (void)a7r3_close(fd);
    return (wr == (long)len) ? 0 : -1;
}

static void apply_tcp_tuning(int boosted)
{
    static const struct {
        const char *path;
        const char *boosted_val;
        const char *stock_val;
    } sysctls[7] = {
        { "/proc/sys/net/core/wmem_max",                 "2097152\n",           "108544\n" },
        { "/proc/sys/net/core/rmem_max",                 "2097152\n",           "108544\n" },
        { "/proc/sys/net/core/wmem_default",             "262144\n",            "108544\n" },
        { "/proc/sys/net/core/rmem_default",             "262144\n",            "108544\n" },
        { "/proc/sys/net/ipv4/tcp_wmem",                 "4096 262144 2097152\n", "4096 16384 119456\n" },
        { "/proc/sys/net/ipv4/tcp_rmem",                 "4096 262144 2097152\n", "4096 87380 119456\n" },
        { "/proc/sys/net/ipv4/tcp_slow_start_after_idle","0\n",                 "1\n" },
    };
    unsigned long mask = 0UL;
    unsigned i;

    if (boosted) {
        for (i = 0u; i < 7u; i++) {
            if (write_sysctl_str(sysctls[i].path, sysctls[i].boosted_val) == 0)
                mask |= (1UL << i);
        }
        g_tcp_tuned = 1;
        a7r3_log_hex("SDK_WIFI5G_TCP=", mask);
    } else if (g_tcp_tuned) {
        for (i = 0u; i < 7u; i++) {
            if (write_sysctl_str(sysctls[i].path, sysctls[i].stock_val) == 0)
                mask |= (1UL << i);
        }
        g_tcp_tuned = 0;
        a7r3_log_hex("SDK_WIFI5G_TCP_RESTORE=", mask);
    }
}

static void apply_iss_lv_params(int boosted)
{
    if (!g_iss_base)
        return;
    if (!a7r3_pm_writable((const void *)(g_iss_base + ISS_BSS_COMPRESSRATE), 0x110u))
        return;

    if (boosted) {
        *(volatile uint8_t *)(g_iss_base + ISS_BSS_COMPRESSRATE) = (uint8_t)WIFI5G_LV_COMPRESS;
        *(volatile uint16_t *)(g_iss_base + ISS_BSS_FRAMERATE)   = (uint16_t)WIFI5G_LV_FPS;
        *(volatile uint16_t *)(g_iss_base + ISS_BSS_WIDTH)       = (uint16_t)WIFI5G_LV_WIDTH;
        *(volatile uint32_t *)(g_iss_base + ISS_BSS_JPEG_SIZEMAX)= (uint32_t)WIFI5G_LV_SIZEMAX;
        a7r3_dsb();
        *(volatile uint8_t *)(g_iss_base + ISS_BSS_FORCE_BACKUP) = 1u;
        a7r3_dsb();
        g_lv_tuned = 1;
        a7r3_log_hex("SDK_WIFI5G_LV=",
                     ((unsigned long)WIFI5G_LV_WIDTH << 16) |
                     ((unsigned long)WIFI5G_LV_COMPRESS << 8) |
                     (unsigned long)WIFI5G_LV_SIZEMAX);
    } else if (g_lv_tuned) {
        *(volatile uint8_t *)(g_iss_base + ISS_BSS_FORCE_BACKUP) = 0u;
        a7r3_dsb();
        *(volatile uint8_t *)(g_iss_base + ISS_BSS_COMPRESSRATE) = 11u;
        *(volatile uint16_t *)(g_iss_base + ISS_BSS_FRAMERATE)   = 0x1e00u;
        *(volatile uint16_t *)(g_iss_base + ISS_BSS_WIDTH)       = 640u;
        *(volatile uint32_t *)(g_iss_base + ISS_BSS_JPEG_SIZEMAX)= 50u;
        a7r3_dsb();
        g_lv_tuned = 0;
        a7r3_log_hex("SDK_WIFI5G_LV=", 0UL);
    }
}

static uint32_t glom_fnv1a(const uint8_t *p, uint32_t n)
{
    uint32_t h = 0x811c9dc5u;
    uint32_t i;
    for (i = 0u; i < n; i++)
        h = (h ^ p[i]) * 0x01000193u;
    return h;
}

static uint32_t glom_rd32(const uint8_t *p)
{
    return (uint32_t)p[0] |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static void glom_wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
    p[2] = (uint8_t)((v >> 16) & 0xffu);
    p[3] = (uint8_t)((v >> 24) & 0xffu);
}

static int glom_read_exact(const char *path, uint8_t *buf, uint32_t want)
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
    (void)a7r3_close(fd);
    return (pos == want) ? 0 : -1;
}

static int glom_stat_of(long sys_nr, long arg, uint32_t *out_mode, uint32_t out_id[4])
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

static int glom_own_mount(const char *src_path, const char *dst_path)
{
    uint32_t a[4], b[4];
    if (glom_stat_of(A7R3_SYS_STAT64, (long)(uintptr_t)src_path, NULL, a) != 0)
        return 0;
    if (glom_stat_of(A7R3_SYS_STAT64, (long)(uintptr_t)dst_path, NULL, b) != 0)
        return 0;
    return a[0] == b[0] && a[1] == b[1] && a[2] == b[2] && a[3] == b[3];
}

static int glom_ensure_tmpbt(void)
{
    char mbuf[4096];
    uint32_t pos = 0u;
    uint32_t mode = 0u;
    int fd = a7r3_open("/proc/mounts", A7R3_O_RDONLY, 0);

    if (fd < 0)
        return 0;
    while (pos + 1u < sizeof(mbuf)) {
        long r = a7r3_read(fd, mbuf + pos, sizeof(mbuf) - 1u - pos);
        if (r <= 0L)
            break;
        pos += (uint32_t)r;
    }
    (void)a7r3_close(fd);
    mbuf[pos] = '\0';

    if (a7r3_str_has(mbuf, " /tmp_bt tmpfs ")) {
        (void)a7r3_sys4(A7R3_SYS_MOUNT, 0L, (long)(uintptr_t)"/tmp_bt",
                        0L, GLOM_MS_REMOUNT, (long)(uintptr_t)"size=16M", 0L);
        return 1;
    }
    if (a7r3_str_has(mbuf, " /tmp_bt "))
        return 0;

    if (glom_stat_of(A7R3_SYS_LSTAT64, (long)(uintptr_t)"/tmp_bt", &mode, NULL) != 0 ||
        (mode & GLOM_S_IFMT) != GLOM_S_IFDIR)
        return 0;

    return a7r3_sys4(A7R3_SYS_MOUNT, (long)(uintptr_t)"none", (long)(uintptr_t)"/tmp_bt",
                     (long)(uintptr_t)"tmpfs", 0L, (long)(uintptr_t)"size=16M", 0L) == 0L;
}

static int glom_staging_dir_ok(void)
{
    long rc;
    uint32_t mode = 0u;
    if (!glom_ensure_tmpbt())
        return 0;
    rc = a7r3_sys3(A7R3_SYS_MKDIR, (long)(uintptr_t)GLOM_STAGE_DIR, 0755L, 0L);
    if (rc < 0L && rc != -17L /* EEXIST */)
        return 0;
    if (glom_stat_of(A7R3_SYS_LSTAT64, (long)(uintptr_t)GLOM_STAGE_DIR, &mode, NULL) != 0)
        return 0;
    return (mode & GLOM_S_IFMT) == GLOM_S_IFDIR;
}

static int glom_write_file(const char *path, const uint8_t *buf, uint32_t len)
{
    uint32_t mode = 0u;
    uint32_t pos = 0u;
    int fd;

    if (glom_stat_of(A7R3_SYS_LSTAT64, (long)(uintptr_t)path, &mode, NULL) == 0 &&
        (mode & GLOM_S_IFMT) != GLOM_S_IFREG)
        return -1;
    fd = a7r3_open(path, A7R3_O_WRONLY | A7R3_O_CREAT | A7R3_O_TRUNC | A7R3_O_NOFOLLOW, 0644);
    if (fd < 0)
        return -1;
    if (glom_stat_of(A7R3_SYS_FSTAT64, (long)fd, &mode, NULL) != 0 ||
        (mode & GLOM_S_IFMT) != GLOM_S_IFREG) {
        (void)a7r3_close(fd);
        return -1;
    }
    while (pos < len) {
        long w = a7r3_write(fd, buf + pos, len - pos);
        if (w <= 0L) {
            (void)a7r3_close(fd);
            return -1;
        }
        pos += (uint32_t)w;
    }
    (void)a7r3_close(fd);
    return 0;
}

struct glom_word_patch {
    uint32_t off;
    uint32_t expect;
    uint32_t patch;
};

static int glom_apply_word_patches(uint8_t *buf, uint32_t size,
                                   const struct glom_word_patch *patches, unsigned count)
{
    unsigned i;
    for (i = 0u; i < count; i++) {
        uint32_t off = patches[i].off;
        if (off + 4u > size || glom_rd32(buf + off) != patches[i].expect)
            return -1;
        glom_wr32(buf + off, patches[i].patch);
    }
    return 0;
}

static int glom_patch_bcmdhd_cave(uint8_t *buf, uint32_t size)
{
    static const uint32_t cave_words[34] = {
        0xe92d4010u, 0xe24dd028u, 0xe1a04000u, 0xe3a01001u,
        0xe3a02000u, 0xe58d1000u, 0xe58d2004u, 0xe28f0054u,
        0xe890100au, 0xe28d0008u, 0xe880100au, 0xe58d2014u,
        0xe58d2018u, 0xe58d201cu, 0xe58d2020u, 0xe58d2024u,
        0xe1a00004u, 0xe3001107u, 0xe28d2008u, 0xe3a0301cu,
        0xebff993fu, 0xe3500000u, 0xa5943004u, 0xa3a01014u,
        0xa583130cu, 0xa3a01001u, 0xb3a01000u, 0xe1a00004u,
        0xe28dd028u, 0xe8bd8010u, 0x3a737562u, 0x6c677872u,
        0x01006d6fu, 0x00000000u,
    };
    const uint32_t cave_off = 0x23fe0u;
    unsigned i;

    if (cave_off + sizeof(cave_words) > size)
        return -1;
    if (glom_rd32(buf + cave_off) != 0xe1a0c00du ||
        glom_rd32(buf + cave_off + 4u) != 0xe92dd8f0u)
        return -1;
    for (i = 0u; i < 34u; i++)
        glom_wr32(buf + cave_off + i * 4u, cave_words[i]);
    return 0;
}

static int glom_stage_mmcio(uint8_t *buf, int *already_mounted)
{
    static const struct glom_word_patch mmcio_patches[6] = {
        { 0x0258u, 0xe3a01001u, 0xe5921024u },
        { 0x0264u, 0xe5903008u, 0xe1a03007u },
        { 0x0278u, 0xe1500003u, 0xe1500007u },
        { 0x0398u, 0xe3a01001u, 0xe5931024u },
        { 0x03acu, 0xe5903008u, 0xe1a03007u },
        { 0x03c0u, 0xe1500003u, 0xe1500007u },
    };
    uint32_t h;

    *already_mounted = 0;
    if (glom_read_exact(MMCIO_DST_PATH, buf, MMCIO_SIZE_BYTES) != 0)
        return -1;
    h = glom_fnv1a(buf, MMCIO_SIZE_BYTES);
    if (h == MMCIO_GLOM_FNV && glom_own_mount(MMCIO_SRC_PATH, MMCIO_DST_PATH)) {
        *already_mounted = 1;
        return 0;
    }
    if (h != MMCIO_STOCK_FNV)
        return -1;
    if (glom_apply_word_patches(buf, MMCIO_SIZE_BYTES, mmcio_patches, 6u) != 0)
        return -1;
    if (glom_fnv1a(buf, MMCIO_SIZE_BYTES) != MMCIO_GLOM_FNV)
        return -1;
    return glom_write_file(MMCIO_SRC_PATH, buf, MMCIO_SIZE_BYTES);
}

static int glom_stage_bcmdhd(uint8_t *buf, int *already_mounted)
{
    static const struct glom_word_patch bcm_patches[3] = {
        { 0x0658cu, 0xe3a01001u, 0xeb007693u },
        { 0x1c8e4u, 0xe3a02000u, 0xe1a02001u },
        { 0x1f6b0u, 0xe5c42064u, 0xe5c41064u },
    };
    uint32_t h;

    *already_mounted = 0;
    if (glom_read_exact(BCMDHD_DST_PATH, buf, BCMDHD_SIZE_BYTES) != 0)
        return -1;
    h = glom_fnv1a(buf, BCMDHD_SIZE_BYTES);
    if (h == BCMDHD_GLOM_FNV && glom_own_mount(BCMDHD_SRC_PATH, BCMDHD_DST_PATH)) {
        *already_mounted = 1;
        return 0;
    }
    if (h != BCMDHD_STOCK_FNV)
        return -1;
    if (glom_apply_word_patches(buf, BCMDHD_SIZE_BYTES, bcm_patches, 3u) != 0)
        return -1;
    if (glom_patch_bcmdhd_cave(buf, BCMDHD_SIZE_BYTES) != 0)
        return -1;
    if (glom_fnv1a(buf, BCMDHD_SIZE_BYTES) != BCMDHD_GLOM_FNV)
        return -1;
    return glom_write_file(BCMDHD_SRC_PATH, buf, BCMDHD_SIZE_BYTES);
}

static void apply_wifi_glom_kmods(int on)
{
    uint8_t *buf;
    int mmcio_mounted = 0;
    int bcm_mounted = 0;
    int mounted_mmcio_now = 0;

    if (!on) {
        if (glom_own_mount(BCMDHD_SRC_PATH, BCMDHD_DST_PATH))
            (void)a7r3_sys2(A7R3_SYS_UMOUNT2, (long)(uintptr_t)BCMDHD_DST_PATH, A7R3_MNT_DETACH);
        if (glom_own_mount(MMCIO_SRC_PATH, MMCIO_DST_PATH))
            (void)a7r3_sys2(A7R3_SYS_UMOUNT2, (long)(uintptr_t)MMCIO_DST_PATH, A7R3_MNT_DETACH);
        a7r3_unlink(BCMDHD_SRC_PATH);
        a7r3_unlink(MMCIO_SRC_PATH);
        g_glom_mounted = 0;
        a7r3_log_hex("SDK_WIFI5G_GLOM=", 0UL);
        return;
    }

    if (!glom_staging_dir_ok()) {
        a7r3_log_hex("SDK_WIFI5G_GLOM=", 0UL);
        return;
    }

    buf = (uint8_t *)a7r3_mmap2(NULL, GLOM_MMAP_BYTES,
                                A7R3_PROT_READ | A7R3_PROT_WRITE,
                                GLOM_MMAP_PRIV_ANON, -1, 0UL);
    if (!buf) {
        a7r3_log_hex("SDK_WIFI5G_GLOM=", 0UL);
        return;
    }

    if (glom_stage_mmcio(buf, &mmcio_mounted) != 0 ||
        glom_stage_bcmdhd(buf, &bcm_mounted) != 0) {
        a7r3_unlink(BCMDHD_SRC_PATH);
        a7r3_unlink(MMCIO_SRC_PATH);
        (void)a7r3_munmap(buf, GLOM_MMAP_BYTES);
        a7r3_log_hex("SDK_WIFI5G_GLOM=", 0UL);
        return;
    }

    if (mmcio_mounted && bcm_mounted) {
        (void)a7r3_munmap(buf, GLOM_MMAP_BYTES);
        g_glom_mounted = 1;
        a7r3_log_hex("SDK_WIFI5G_GLOM=", 3UL);
        return;
    }

    if (!mmcio_mounted) {
        if (a7r3_sys4(A7R3_SYS_MOUNT, (long)(uintptr_t)MMCIO_SRC_PATH,
                      (long)(uintptr_t)MMCIO_DST_PATH, 0L, A7R3_MS_BIND, 0L, 0L) < 0L)
            goto fail_mount;
        mounted_mmcio_now = 1;
    }

    if (!bcm_mounted) {
        if (a7r3_sys4(A7R3_SYS_MOUNT, (long)(uintptr_t)BCMDHD_SRC_PATH,
                      (long)(uintptr_t)BCMDHD_DST_PATH, 0L, A7R3_MS_BIND, 0L, 0L) < 0L)
            goto fail_mount;
    }

    if (!glom_own_mount(MMCIO_SRC_PATH, MMCIO_DST_PATH) ||
        glom_read_exact(MMCIO_DST_PATH, buf, MMCIO_SIZE_BYTES) != 0 ||
        glom_fnv1a(buf, MMCIO_SIZE_BYTES) != MMCIO_GLOM_FNV ||
        !glom_own_mount(BCMDHD_SRC_PATH, BCMDHD_DST_PATH) ||
        glom_read_exact(BCMDHD_DST_PATH, buf, BCMDHD_SIZE_BYTES) != 0 ||
        glom_fnv1a(buf, BCMDHD_SIZE_BYTES) != BCMDHD_GLOM_FNV) {
        if (!bcm_mounted && glom_own_mount(BCMDHD_SRC_PATH, BCMDHD_DST_PATH))
            (void)a7r3_sys2(A7R3_SYS_UMOUNT2, (long)(uintptr_t)BCMDHD_DST_PATH, A7R3_MNT_DETACH);
        goto fail_mount;
    }

    (void)a7r3_munmap(buf, GLOM_MMAP_BYTES);
    g_glom_mounted = 1;
    a7r3_log_hex("SDK_WIFI5G_GLOM=", 3UL);
    return;

fail_mount:
    if (mounted_mmcio_now && glom_own_mount(MMCIO_SRC_PATH, MMCIO_DST_PATH))
        (void)a7r3_sys2(A7R3_SYS_UMOUNT2, (long)(uintptr_t)MMCIO_DST_PATH, A7R3_MNT_DETACH);
    a7r3_unlink(BCMDHD_SRC_PATH);
    a7r3_unlink(MMCIO_SRC_PATH);
    (void)a7r3_munmap(buf, GLOM_MMAP_BYTES);
    g_glom_mounted = 0;
    a7r3_log_hex("SDK_WIFI5G_GLOM=", 0UL);
}

__attribute__((noinline))
static int wifi5g_backup_nread_hook(uint32_t id, void *out_buf, unsigned int max_len)
{
    if (g_wifi5g_enabled && out_buf && id == BKP_ID_GO_BAND_CH && max_len >= 2u) {
        unsigned char *dst = (unsigned char *)out_buf;
        unsigned char ch = g_active_ch ? g_active_ch : 149u;
        dst[0] = 0x02u;
        dst[1] = ch;
        g_bk_hits++;
        return 2;
    }
    return g_real_backup_nread ? g_real_backup_nread(id, out_buf, max_len) : -1;
}

__attribute__((noinline))
static int wifi5g_backup_write_hook(uint32_t subsys, uint32_t id, const void *buf)
{
    if (g_wifi5g_enabled && id == BKP_ID_GO_BAND_CH) {
        g_wr_absorbed++;
        return 2;
    }
    return g_real_backup_write ? g_real_backup_write(subsys, id, buf) : -1;
}

static int install_got_slot(unsigned idx, unsigned long addr, unsigned long hook_fn)
{
    volatile unsigned long *slot = (volatile unsigned long *)addr;
    if (!a7r3_pm_writable((const void *)slot, 4u))
        return -1;
    g_got_orig[idx] = *slot;
    g_got_slots[idx] = slot;
    a7r3_dsb();
    *slot = hook_fn;
    a7r3_dsb();
    return 0;
}

static void restore_got_slots(void)
{
    unsigned i;
    for (i = 0u; i < WIFI5G_GOT_MAX; i++) {
        if (g_got_slots[i]) {
            *g_got_slots[i] = g_got_orig[i];
            g_got_slots[i] = NULL;
        }
    }
    a7r3_dsb();
}

int a7r3_wifi5g_install(void)
{
    unsigned long bkp_base, wlr_base, ns_base, nfc_base, iss_base;

    if (g_wifi5g_installed)
        return 0;

    bkp_base = a7r3_mod_base("/libbackup.so");
    wlr_base = a7r3_mod_base("/libWlanResource.so");
    ns_base  = a7r3_mod_base("/libNetService.so");
    nfc_base = a7r3_mod_base("/libInfraNfc.so");
    iss_base = a7r3_mod_base("/libInfraStreamingServer.so");

    if (!bkp_base || !wlr_base || !ns_base || !verify_ns_band_sites(ns_base)) {
        a7r3_log_hex("SDK_WIFI5G_READY=", 0UL);
        g_wifi5g_ready = 0;
        g_wifi5g_installed = 1;
        return 0;
    }

    g_ns_base = ns_base;
    g_iss_base = iss_base;
    g_real_backup_read    = (w5g_backup_read_fn)(uintptr_t)(bkp_base + LIBBKP_READ_REAL);
    g_real_backup_read_4b = (w5g_backup_read_4b_fn)(uintptr_t)(bkp_base + LIBBKP_READ_4B_REAL);
    g_real_backup_write   = (w5g_backup_write_fn)(uintptr_t)(bkp_base + LIBBKP_WRITE_REAL);
    g_real_backup_nread   = (w5g_backup_nread_fn)(uintptr_t)(bkp_base + LIBBKP_NREAD_REAL);

    if (install_got_slot(0u, wlr_base + WLR_BACKUP_READ_GOT,
                         (unsigned long)(uintptr_t)&wifi5g_backup_read_hook) != 0 ||
        install_got_slot(1u, wlr_base + WLR_BACKUP_READ4B_GOT,
                         (unsigned long)(uintptr_t)&wifi5g_backup_read_4b_hook) != 0 ||
        install_got_slot(2u, ns_base + NS_BACKUP_READ_GOT,
                         (unsigned long)(uintptr_t)&wifi5g_backup_read_hook) != 0 ||
        install_got_slot(3u, ns_base + NS_BACKUP_WRITE_GOT,
                         (unsigned long)(uintptr_t)&wifi5g_backup_write_hook) != 0) {
        restore_got_slots();
        g_ns_base = 0UL;
        g_iss_base = 0UL;
        a7r3_log_hex("SDK_WIFI5G_READY=", 0UL);
        g_wifi5g_ready = 0;
        g_wifi5g_installed = 1;
        return 0;
    }

    if (nfc_base) {
        (void)install_got_slot(4u, nfc_base + NFC_BACKUP_NREAD_GOT,
                               (unsigned long)(uintptr_t)&wifi5g_backup_nread_hook);
    }
    if (iss_base) {
        (void)install_got_slot(5u, iss_base + ISS_BACKUP_READ_GOT,
                               (unsigned long)(uintptr_t)&wifi5g_backup_read_hook);
    }

    g_wifi5g_enabled = 0;
    g_wifi5g_mode = A7R3_WIFI5G_MODE_OFF;
    g_active_ch = 149u;
    g_noa_hits = 0UL;
    g_lv_hits = 0UL;
    g_tcp_tuned = 0;
    g_lv_tuned = 0;
    g_glom_mounted = 0;
    g_wifi5g_ready = 1;
    g_wifi5g_installed = 1;
    a7r3_log_hex("SDK_WIFI5G_READY=", 0x10000UL);
    return 0;
}

void a7r3_wifi5g_remove(void)
{
    if (!g_wifi5g_installed)
        return;

    if (g_wifi5g_ready && g_wifi5g_enabled)
        a7r3_wifi5g_set_mode(A7R3_WIFI5G_MODE_OFF);
    if (g_tcp_tuned)
        apply_tcp_tuning(0);
    if (g_lv_tuned)
        apply_iss_lv_params(0);
    if (g_glom_mounted)
        apply_wifi_glom_kmods(0);

    restore_got_slots();
    a7r3_nanosleep_ms(15u);

    g_ns_base = 0UL;
    g_iss_base = 0UL;
    g_wifi5g_enabled = 0;
    g_wifi5g_mode = A7R3_WIFI5G_MODE_OFF;
    g_active_ch = 149u;
    g_noa_hits = 0UL;
    g_lv_hits = 0UL;
    g_tcp_tuned = 0;
    g_lv_tuned = 0;
    g_glom_mounted = 0;
    g_wifi5g_ready = 0;
    g_wifi5g_installed = 0;
    a7r3_log_hex("SDK_WIFI5G_RESTORED=", 1UL);
}

int a7r3_wifi5g_is_ready(void)
{
    return g_wifi5g_installed ? g_wifi5g_ready : 0;
}

int a7r3_wifi5g_get_mode(void)
{
    return g_wifi5g_mode;
}

unsigned a7r3_wifi5g_get_channel(void)
{
    return g_wifi5g_enabled ? (unsigned)g_active_ch : 0u;
}

void a7r3_wifi5g_set_mode(int mode)
{
    if (!a7r3_wifi5g_is_ready())
        return;

    if (mode < 0 || mode >= A7R3_WIFI5G_MODE_COUNT)
        mode = A7R3_WIFI5G_MODE_OFF;

    if (mode == A7R3_WIFI5G_MODE_OFF) {
        g_wifi5g_enabled = 0;
        g_wifi5g_mode = A7R3_WIFI5G_MODE_OFF;
        a7r3_dsb();
        (void)patch_ns_band(0x01u);
        apply_tcp_tuning(0);
        apply_iss_lv_params(0);
        if (g_glom_mounted)
            apply_wifi_glom_kmods(0);
        a7r3_log_hex("SDK_WIFI5G_MODE=", 0UL);
        a7r3_log_hex("SDK_WIFI5G_HITS=", g_bk_hits);
        if (g_noa_hits)
            a7r3_log_hex("SDK_WIFI5G_NOA=", g_noa_hits);
        if (g_lv_hits)
            a7r3_log_hex("SDK_WIFI5G_LV_HITS=", g_lv_hits);
        if (g_wr_absorbed)
            a7r3_log_hex("SDK_WIFI5G_WR_ABS=", g_wr_absorbed);
    } else {
        if (!g_wifi5g_enabled && patch_ns_band(0x02u) != 0)
            return;
        g_active_ch = mode_to_channel(mode);
        g_wifi5g_mode = mode;
        g_wifi5g_enabled = 1;
        a7r3_dsb();
        if (!g_tcp_tuned)
            apply_tcp_tuning(1);
        if (!g_lv_tuned)
            apply_iss_lv_params(1);
        if (!g_glom_mounted)
            apply_wifi_glom_kmods(1);
        a7r3_log_hex("SDK_WIFI5G_MODE=",
                     ((unsigned long)(unsigned)mode << 8) | (unsigned long)g_active_ch);
    }
}

int a7r3_wifi5g_get_enabled(void)
{
    return g_wifi5g_enabled ? 1 : 0;
}

void a7r3_wifi5g_set_enabled(int on)
{
    a7r3_wifi5g_set_mode(on ? A7R3_WIFI5G_MODE_CH149 : A7R3_WIFI5G_MODE_OFF);
}

void a7r3_wifi5g_reset(void)
{
    if (a7r3_wifi5g_is_ready())
        a7r3_wifi5g_set_mode(A7R3_WIFI5G_MODE_OFF);
}
