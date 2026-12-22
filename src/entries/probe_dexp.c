#include "a7r3_sys.h"

/* libBizFw.so DmmCh & AvbbcPhycMem offsets (verified A7R3 v3.10) */
#define BIZ_DMMCH_CTOR       0x00035ba9UL
#define BIZ_DMMCH_DTOR       0x00035b55UL
#define BIZ_DMMCH_ALLOC_NEW  0x00035c19UL
#define BIZ_DMMCH_OPEN       0x00035f31UL
#define BIZ_DMMCH_CLOSE      0x00036039UL
#define BIZ_DMMCH_FREE       0x00036131UL
#define BIZ_PHYCMEM_CTOR     0x0003179dUL
#define BIZ_PHYCMEM_GETLOG   0x000315f5UL
#define BIZ_PHYCMEM_DTOR     0x00031715UL
#define DMM_CLIENT_UNIT_ID   0x2bu

/* libInfraFsys.so + libInfraMediaCommon.so offsets (same as a7r3_lut.c) */
#define FSYS_GET_DRV_FROM_PATH 0x00016af1UL
#define FSYS_GET_DEV_MUTEX_ID  0x00016a11UL
#define FSYS_UNLOCK_DEVICE     0x00024f09UL
#define FSYS_GET_MOUNT_DRIVES  0x00017d71UL
#define FSYS_SET_CONTEXT       0x0002501dUL
#define FSYS_PRFILE_FSFIRST    0x0002033dUL
#define FSYS_PRFILE_FSNEXT     0x00020531UL
#define FSYS_PF2_FOPEN         0x0002cb85UL
#define FSYS_PF2_FREAD         0x0002cc31UL
#define FSYS_PF2_FCLOSE        0x0002c9f9UL
#define MC_TNTFS_OPENDIR       0x0001a2b1UL
#define MC_TNTFS_CLOSEDIR      0x0001a3b5UL
#define MC_TNTFS_READDIR       0x0001a471UL
#define MC_TNTFS_FOPEN         0x0001aa89UL
#define MC_TNTFS_FCLOSE        0x0001abb1UL
#define MC_TNTFS_FREAD         0x0001ac6dUL

/* libmpr.so official MprIf / FeaCore offsets (verified A7R3 v3.10) */
#define MPR_IF_PTR_OFF          0x00cbbfbcUL
#define MPR_FEACORE_PTR_OFF     0x00874b4cUL
#define MPR_FEACORE_VPTR_OFF    0x00a0af20UL
#define MPR_FEACORE_SENDCB_REAL 0x0050c675UL
#define MPR_SET_REGION_INFO     0x00885495UL
#define MPR_CLEAR_REGION_INFO   0x00885375UL
#define MPR_PLAY_BY_ADDR        0x00881845UL
#define CB_ID_PLAY_BY_ADDR      0x40000023u

struct still_dec_ctrl_by_addr {
    uint16_t src_unit_handle;
    uint16_t pad0;
    uint32_t src_unit_type;
    uint32_t src_phys_addr;
    uint32_t src_offset;
    uint32_t src_size_bytes;
    uint32_t size_x;
    uint32_t size_y;
};

typedef int (*mpr_set_region_fn)(void *mpr_if, void *rinfo, unsigned long *out_id);
typedef int (*mpr_clr_region_fn)(void *mpr_if, unsigned long region_id);
typedef int (*mpr_play_by_addr_fn)(void *mpr_if, unsigned long region_id,
                                   struct still_dec_ctrl_by_addr *ctrl,
                                   uint32_t rotate, uint32_t in_cs, uint32_t out_cs);
typedef int (*feacore_send_cb_fn)(void *self, unsigned cb_id, void *cb_data, unsigned cb_len);

static unsigned long g_fc_vt_raw[16];
static volatile unsigned long *g_fc_vptr_slot;
static unsigned long g_orig_fc_vptr;
static feacore_send_cb_fn g_real_send_cb;
static volatile unsigned g_cb_seq;
static volatile unsigned long g_cb_last_id;
static volatile unsigned long g_cb_last_err;

static int hook_feacore_send_cb(void *self, unsigned cb_id, void *cb_data, unsigned cb_len)
{
    if (cb_id == CB_ID_PLAY_BY_ADDR) {
        g_cb_last_id = cb_id;
        g_cb_last_err = (cb_data && cb_len >= 4u) ? *(const unsigned long *)cb_data : 0xeeeeeeeeUL;
        g_cb_seq++;
        a7r3_dsb();
        a7r3_futex_wake(&g_cb_seq);
    }
    return g_real_send_cb ? g_real_send_cb(self, cb_id, cb_data, cb_len) : 0;
}

struct dmm_alc_unit {
    uint16_t flag;
    int16_t  ret_code;
    uint16_t unit_handle;
    uint16_t rsv0;
    uint32_t phy_addr_hi;
    uint32_t rsv1;
    uint32_t phy_addr;
    uint32_t size;
};

struct mpr_rect_layout {
    uint16_t left;
    uint16_t top;
    uint16_t width;
    uint16_t height;
};

struct mpr_region_info {
    uint32_t dec_unit_type;     /* +0x00 */
    uint16_t dec_unit_handle;   /* +0x04 */
    uint16_t dec_pad0;          /* +0x06 */
    uint32_t dec_phy_addr;      /* +0x08 */
    uint32_t dec_offset;        /* +0x0c */
    uint32_t dec_size;          /* +0x10 */
    uint8_t  bg_y;              /* +0x14 */
    uint8_t  bg_cb;             /* +0x15 */
    uint8_t  bg_cr;             /* +0x16 */
    uint8_t  enable_layout;     /* +0x17 */
    uint16_t canvas_w;          /* +0x18 */
    uint16_t canvas_h;          /* +0x1a */
    uint16_t layout_l;          /* +0x1c */
    uint16_t layout_t;          /* +0x1e */
    uint16_t layout_w;          /* +0x20 */
    uint16_t layout_h;          /* +0x22 */
    uint32_t yc_unit_type;      /* +0x24 */
    uint16_t yc_unit_handle;    /* +0x28 */
    uint16_t yc_pad0;           /* +0x2a */
    uint32_t yc_phy_addr;       /* +0x2c */
    uint32_t yc_offset;         /* +0x30 */
    uint32_t yc_size;           /* +0x34 */
    uint32_t yc_rsv[2];         /* +0x38..+0x3f */
};

struct mpr_dec_to_region_param {
    uint16_t src_unit_handle;   /* +0x00 */
    uint16_t src_pad0;          /* +0x02 */
    uint32_t src_unit_type;     /* +0x04 */
    uint32_t src_phys_addr;     /* +0x08 */
    uint32_t src_offset;        /* +0x0c */
    uint32_t src_size_bytes;    /* +0x10 */
    uint32_t size_x;            /* +0x14 */
    uint32_t size_y;            /* +0x18 */
    struct mpr_region_info dst; /* +0x1c..+0x5b */
    uint8_t  b_use_raw;         /* +0x5c */
    uint8_t  pad1[0x33];        /* +0x5d..+0x8f */
    uint8_t  bg_y;              /* +0x90 */
    uint8_t  bg_cb;             /* +0x91 */
    uint8_t  bg_cr;             /* +0x92 */
    uint8_t  pad2;              /* +0x93 */
    uint32_t rotate_deg;        /* +0x94 */
    uint32_t color_space;       /* +0x98 */
    uint32_t out_color_space;   /* +0x9c */
    uint8_t  decode_full;       /* +0xa0 */
    uint8_t  out_aspect_valid;  /* +0xa1 */
    uint16_t pad3;              /* +0xa2 */
    uint32_t out_aspect_x;      /* +0xa4 */
    uint32_t out_aspect_y;      /* +0xa8 */
};

typedef void (*dmm_ctor_fn)(void *self, uint16_t unit);
typedef void (*dmm_dtor_fn)(void *self);
typedef int  (*dmm_alloc_new_fn)(void *self, void *out_alc, uint32_t unit_type,
                                 uint16_t num, uint32_t flags);
typedef int  (*dmm_open_fn)(void *self, void *out_resp, uint16_t unit_handle, uint16_t opt);
typedef int  (*dmm_close_fn)(void *self, void *out_resp, uint16_t unit_handle, uint16_t opt);
typedef int  (*dmm_free_fn)(void *self, void *out_free, uint16_t unit_handle, uint16_t opt);
typedef void (*phyc_ctor_fn)(void *self, uint32_t phy_addr, uint32_t size,
                             int uncached, uint32_t unit_id);
typedef void *(*phyc_getlog_fn)(void *self);
typedef void (*phyc_dtor_fn)(void *self);

typedef int   (*fsys_get_drv_fn)(const char *path, void **out_drv);
typedef int   (*fsys_get_mutex_fn)(const void *dev_name);
typedef int   (*fsys_unlock_dev_fn)(int mutex_id);
typedef unsigned (*fsys_mount_drives_fn)(void);
typedef void  (*fsys_set_ctx_fn)(void *ctx);
typedef int   (*prfile_fsfirst_fn)(void *drv, const char *pat, uint32_t attr, void *info);
typedef int   (*prfile_fsnext_fn)(void *drv, void *info);
typedef void *(*pf2_fopen_fn)(const char *path, const char *mode);
typedef unsigned (*pf2_fread_fn)(void *buf, unsigned sz, unsigned cnt, void *fp);
typedef int   (*pf2_fclose_fn)(void *fp);
typedef void *(*tntfs_opendir_fn)(const char *path);
typedef void *(*tntfs_readdir_fn)(void *dir);
typedef int   (*tntfs_closedir_fn)(void *dir);
typedef void *(*tntfs_fopen_fn)(const char *path, const char *mode);
typedef int   (*tntfs_fread_fn)(void *fp, void *buf, int n);
typedef int   (*tntfs_fclose_fn)(void *fp);
typedef int   (*mpr_dec_region_fn)(struct mpr_dec_to_region_param *p, struct mpr_rect_layout *out);

static uint8_t g_find1[0x200];
static uint8_t g_find2[0x200];
static uint8_t g_io_buf[65536];

static void cmem(void *dst, const void *src, unsigned n)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    unsigned i;
    for (i = 0u; i < n; i++) d[i] = s[i];
}

static void zmem(void *p, unsigned n)
{
    uint8_t *b = (uint8_t *)p;
    unsigned i;
    for (i = 0u; i < n; i++) b[i] = 0u;
}

static char lo(char c)
{
    return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
}

static int ends_jpg(const char *s)
{
    unsigned n = 0u;
    while (s[n]) n++;
    if (n < 4u) return 0;
    return lo(s[n - 4u]) == '.' && lo(s[n - 3u]) == 'j' &&
           lo(s[n - 2u]) == 'p' && lo(s[n - 1u]) == 'g';
}

static int str_cmp_ci(const char *a, const char *b)
{
    unsigned i = 0u;
    while (a[i] && b[i]) {
        char ca = lo(a[i]), cb = lo(b[i]);
        if (ca != cb) return (int)(unsigned char)ca - (int)(unsigned char)cb;
        i++;
    }
    return (int)(unsigned char)lo(a[i]) - (int)(unsigned char)lo(b[i]);
}

static void scopy(char *dst, const char *src, unsigned cap)
{
    unsigned i = 0u;
    while (i + 1u < cap && src[i]) { dst[i] = src[i]; i++; }
    dst[i] = '\0';
}

static uint32_t rd_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int parse_jpeg_sof(const uint8_t *buf, uint32_t len, uint32_t *out_w, uint32_t *out_h)
{
    uint32_t i = 2u;
    if (len < 16u || buf[0] != 0xffu || buf[1] != 0xd8u)
        return -1;
    while (i + 9u < len) {
        uint8_t m;
        uint32_t slen;
        if (buf[i] != 0xffu) { i++; continue; }
        while (i < len && buf[i] == 0xffu) i++;
        if (i >= len) break;
        m = buf[i++];
        if (m == 0xd9u || m == 0xdau) break;
        if (m == 0x01u || (m >= 0xd0u && m <= 0xd7u)) continue;
        if (i + 2u > len) break;
        slen = ((uint32_t)buf[i] << 8) | (uint32_t)buf[i + 1u];
        if (slen < 2u || i + slen > len) break;
        if (m == 0xc0u || m == 0xc1u || m == 0xc2u) {
            if (slen >= 7u) {
                *out_h = ((uint32_t)buf[i + 3u] << 8) | (uint32_t)buf[i + 4u];
                *out_w = ((uint32_t)buf[i + 5u] << 8) | (uint32_t)buf[i + 6u];
                return 0;
            }
        }
        i += slen;
    }
    return -1;
}

static int find_and_read_latest_jpg(uint8_t *dst_buf, uint32_t dst_cap,
                                    uint32_t *out_sz, char *out_name, unsigned name_cap)
{
    unsigned long fsys = a7r3_mod_base("/libInfraFsys.so");
    unsigned long mc   = a7r3_mod_base("/libInfraMediaCommon.so");
    fsys_get_drv_fn    fn_get_drv = (fsys_get_drv_fn)(fsys + FSYS_GET_DRV_FROM_PATH);
    fsys_get_mutex_fn  fn_get_mtx = (fsys_get_mutex_fn)(fsys + FSYS_GET_DEV_MUTEX_ID);
    fsys_unlock_dev_fn fn_unlock  = (fsys_unlock_dev_fn)(fsys + FSYS_UNLOCK_DEVICE);
    fsys_mount_drives_fn fn_mdrv  = (fsys_mount_drives_fn)(fsys + FSYS_GET_MOUNT_DRIVES);
    fsys_set_ctx_fn    fn_setctx  = (fsys_set_ctx_fn)(fsys + FSYS_SET_CONTEXT);
    prfile_fsfirst_fn  fn_first   = (prfile_fsfirst_fn)(fsys + FSYS_PRFILE_FSFIRST);
    prfile_fsnext_fn   fn_next    = (prfile_fsnext_fn)(fsys + FSYS_PRFILE_FSNEXT);
    pf2_fopen_fn       fn_pf_open = (pf2_fopen_fn)(fsys + FSYS_PF2_FOPEN);
    pf2_fread_fn       fn_pf_read = (pf2_fread_fn)(fsys + FSYS_PF2_FREAD);
    pf2_fclose_fn      fn_pf_cls  = (pf2_fclose_fn)(fsys + FSYS_PF2_FCLOSE);
    tntfs_opendir_fn   fn_odir    = mc ? (tntfs_opendir_fn)(mc + MC_TNTFS_OPENDIR) : NULL;
    tntfs_readdir_fn   fn_rdir    = mc ? (tntfs_readdir_fn)(mc + MC_TNTFS_READDIR) : NULL;
    tntfs_closedir_fn  fn_cdir    = mc ? (tntfs_closedir_fn)(mc + MC_TNTFS_CLOSEDIR) : NULL;
    tntfs_fopen_fn     fn_tf_open = mc ? (tntfs_fopen_fn)(mc + MC_TNTFS_FOPEN) : NULL;
    tntfs_fread_fn     fn_tf_read = mc ? (tntfs_fread_fn)(mc + MC_TNTFS_FREAD) : NULL;
    tntfs_fclose_fn    fn_tf_cls  = mc ? (tntfs_fclose_fn)(mc + MC_TNTFS_FCLOSE) : NULL;
    unsigned drives;
    int di;

    if (!fsys) return -1;
    drives = fn_mdrv();
    a7r3_log_hex("MDRV_MASK=", (unsigned long)drives);
    if (!drives) drives = 0x7u;
    for (di = 0; di < 26; di++) {
        char dch = (char)('A' + di);
        char root[8];
        void *drv = NULL;
        int mtx = 0;
        const uint32_t *st;
        uint8_t fs_type;
        const char *dev_name;
        char best_path[96];
        char best_name[32];
        uint32_t best_sz = 0u;

        if (!(drives & (1u << (unsigned)di))) continue;
        root[0] = dch; root[1] = ':'; root[2] = '\\'; root[3] = '\0';
        if (fn_get_drv(root, &drv) != 0 || !drv || !a7r3_pm_readable(drv, 0x980u))
            continue;
        mtx = fn_get_mtx((uint8_t *)drv + 0x954);
        st = *(const uint32_t *const *)((const uint8_t *)drv + 0x135c);
        dev_name = (const char *)drv + 0x954;
        if (!st || !a7r3_pm_readable(st, 4u) || ((*st) & 0x140u) != 0u ||
            (a7r3_pm_readable(dev_name, 11u) && a7r3_bytes_eq(dev_name, "/dev/nflash", 11u))) {
            fn_unlock(mtx);
            continue;
        }
        fs_type = *((const uint8_t *)drv + 0x920);
        a7r3_log_hex("DRV_FS=", ((unsigned long)(unsigned char)dch << 8) | fs_type);
        best_path[0] = '\0';
        best_name[0] = '\0';

        if (fs_type != 0x10u) {
            char pf = *((const char *)drv + 0x0a);
            char pat[48];
            char subdirs[8][32];
            unsigned nsub = 0u, si;
            int rc;
            if (pf < 'A' || pf > 'Z') pf = dch;
            pat[0] = pf; pat[1] = ':'; pat[2] = '\\';
            pat[3] = 'D'; pat[4] = 'C'; pat[5] = 'I'; pat[6] = 'M';
            pat[7] = '\\'; pat[8] = '*'; pat[9] = '\0';
            if (a7r3_pm_writable((uint8_t *)drv + 0x254, 1u))
                ((uint8_t *)drv)[0x254] = 0u;
            zmem(g_find1, sizeof(g_find1));
            rc = fn_first(drv, pat, 0x80u, g_find1);
            if (rc != 0 && (pf == 'A' || pf == 'C' || pf == 'E')) {
                char pf_alt = (char)(pf + 1);
                pat[0] = pf_alt;
                if (a7r3_pm_writable((uint8_t *)drv + 0x254, 1u))
                    ((uint8_t *)drv)[0x254] = 0u;
                zmem(g_find1, sizeof(g_find1));
                rc = fn_first(drv, pat, 0x80u, g_find1);
                if (rc == 0) pf = pf_alt;
            }
            while (rc == 0 && nsub < 8u) {
                const char *dname = *(const char *const *)g_find1;
                uint8_t attr = g_find1[0x26];
                if (dname && a7r3_pm_readable(dname, 1u) && (attr & 0x10u) && dname[0] != '.') {
                    scopy(subdirs[nsub], dname, sizeof(subdirs[0]));
                    nsub++;
                }
                rc = fn_next(drv, g_find1);
            }
            for (si = 0u; si < nsub; si++) {
                char fpat[64];
                unsigned k = 0u, logged = 0u;
                int rc2;
                fpat[k++] = pf; fpat[k++] = ':'; fpat[k++] = '\\';
                fpat[k++] = 'D'; fpat[k++] = 'C'; fpat[k++] = 'I'; fpat[k++] = 'M'; fpat[k++] = '\\';
                scopy(fpat + k, subdirs[si], sizeof(fpat) - k - 3u);
                while (fpat[k]) k++;
                fpat[k++] = '\\'; fpat[k++] = '*'; fpat[k] = '\0';
                a7r3_log_str("SCAN="); a7r3_log_str(fpat); a7r3_log_str("\n");
                if (a7r3_pm_writable((uint8_t *)drv + 0x254, 1u))
                    ((uint8_t *)drv)[0x254] = 0u;
                zmem(g_find2, sizeof(g_find2));
                rc2 = fn_first(drv, fpat, 0x80u, g_find2);
                a7r3_log_hex("PF2_RC=", (unsigned long)rc2 & 0xffffu);
                while (rc2 == 0 && logged < 2000u) {
                    const char *fname = *(const char *const *)g_find2;
                    uint8_t fattr = g_find2[0x26];
                    uint32_t fsz = rd_le32(g_find2 + 0x08);
                    if (fname && a7r3_pm_readable(fname, 1u) && !(fattr & 0x10u) && fname[0] != '.') {
                        if (logged < 5u) {
                            a7r3_log_str("  F="); a7r3_log_str(fname);
                            a7r3_log_hex(" SZ=", (unsigned long)fsz);
                        }
                        logged++;
                        if (ends_jpg(fname) && fsz > 1000u && fsz <= dst_cap) {
                            if (!best_name[0] || str_cmp_ci(fname, best_name) > 0) {
                                unsigned p = 0u;
                                best_path[p++] = pf; best_path[p++] = ':'; best_path[p++] = '\\';
                                best_path[p++] = 'D'; best_path[p++] = 'C'; best_path[p++] = 'I'; best_path[p++] = 'M'; best_path[p++] = '\\';
                                scopy(best_path + p, subdirs[si], sizeof(best_path) - p - 2u);
                                while (best_path[p]) p++;
                                best_path[p++] = '\\';
                                scopy(best_path + p, fname, sizeof(best_path) - p);
                                scopy(best_name, fname, sizeof(best_name));
                                best_sz = fsz;
                            }
                        }
                    }
                    rc2 = fn_next(drv, g_find2);
                }
            }
            if (best_path[0]) {
                void *ctx = *(void *const *)((const uint8_t *)drv + 0x250);
                void *fp;
                a7r3_log_str("BEST="); a7r3_log_str(best_path);
                a7r3_log_hex(" BSZ=", (unsigned long)best_sz);
                fn_setctx(ctx);
                fp = fn_pf_open(best_path, "r");
                if (fp) {
                    uint32_t got = 0u;
                    while (got < best_sz) {
                        uint32_t chunk = best_sz - got;
                        unsigned n;
                        if (chunk > (uint32_t)sizeof(g_io_buf)) chunk = (uint32_t)sizeof(g_io_buf);
                        n = fn_pf_read(g_io_buf, 1u, chunk, fp);
                        if (!n) break;
                        cmem(dst_buf + got, g_io_buf, n);
                        got += n;
                    }
                    fn_pf_cls(fp);
                    fn_unlock(mtx);
                    if (got > 1000u) {
                        *out_sz = got;
                        scopy(out_name, best_path, name_cap);
                        return 0;
                    }
                    return -2;
                }
            }
        } else if (fn_odir && fn_rdir && fn_cdir && fn_tf_open && fn_tf_read && fn_tf_cls) {
            char dpath[48];
            void *dir;
            dpath[0] = dch; dpath[1] = ':'; dpath[2] = '\\';
            dpath[3] = 'D'; dpath[4] = 'C'; dpath[5] = 'I'; dpath[6] = 'M'; dpath[7] = '\0';
            dir = fn_odir(dpath);
            if (dir) {
                for (;;) {
                    const uint8_t *ent = (const uint8_t *)fn_rdir(dir);
                    const char *dname;
                    if (!ent || !a7r3_pm_readable(ent, 0x14u)) break;
                    dname = (const char *)(ent + 0x13);
                    if (ent[0x12] != 4u || dname[0] == '.' || !dname[0]) continue;
                    {
                        char sub[64];
                        void *sdir;
                        unsigned k = 0u;
                        scopy(sub, dpath, sizeof(sub) - 2u);
                        while (sub[k]) k++;
                        sub[k++] = '\\';
                        scopy(sub + k, dname, sizeof(sub) - k);
                        sdir = fn_odir(sub);
                        if (sdir) {
                            for (;;) {
                                const uint8_t *fe = (const uint8_t *)fn_rdir(sdir);
                                const char *fname;
                                if (!fe || !a7r3_pm_readable(fe, 0x14u)) break;
                                fname = (const char *)(fe + 0x13);
                                if (fe[0x12] == 4u || fname[0] == '.' || !fname[0]) continue;
                                if (ends_jpg(fname)) {
                                    if (!best_name[0] || str_cmp_ci(fname, best_name) > 0) {
                                        unsigned p = 0u;
                                        scopy(best_path, sub, sizeof(best_path) - 2u);
                                        while (best_path[p]) p++;
                                        best_path[p++] = '\\';
                                        scopy(best_path + p, fname, sizeof(best_path) - p);
                                        scopy(best_name, fname, sizeof(best_name));
                                    }
                                }
                            }
                            fn_cdir(sdir);
                        }
                    }
                }
                fn_cdir(dir);
            }
            if (best_path[0]) {
                void *fp = fn_tf_open(best_path, "rb");
                if (fp) {
                    uint32_t got = 0u;
                    while (got < dst_cap) {
                        uint32_t chunk = dst_cap - got;
                        int n;
                        if (chunk > 0x100000u) chunk = 0x100000u;
                        n = fn_tf_read(fp, dst_buf + got, (int)chunk);
                        if (n <= 0) break;
                        got += (uint32_t)n;
                    }
                    fn_tf_cls(fp);
                    fn_unlock(mtx);
                    if (got > 1000u) {
                        *out_sz = got;
                        best_sz = got;
                        scopy(out_name, best_path, name_cap);
                        return 0;
                    }
                    return -3;
                }
            }
        }
        fn_unlock(mtx);
    }
    return -1;
}

static volatile unsigned long g_mpr_base_for_sig;

struct k_sigaction {
    void (*handler)(int, void *, void *);
    unsigned long flags;
    void (*restorer)(void);
    unsigned long mask[2];
};

static void crash_handler(int sig, void *info, void *uctx)
{
    const uint32_t *u = (const uint32_t *)uctx;
    const uint32_t *si = (const uint32_t *)info;
    unsigned long pc = u ? (unsigned long)u[23] : 0UL;
    unsigned long lr = u ? (unsigned long)u[22] : 0UL;
    unsigned long r0 = u ? (unsigned long)u[8] : 0UL;
    unsigned long r1 = u ? (unsigned long)u[9] : 0UL;
    unsigned long fa = si ? (unsigned long)si[3] : 0UL;
    unsigned long mb = g_mpr_base_for_sig;
    a7r3_log_hex("CRASH_SIG=", (unsigned long)sig);
    a7r3_log_hex("CRASH_PC=", pc);
    a7r3_log_hex("CRASH_PC_OFF=", (mb && pc >= mb) ? (pc - mb) : 0UL);
    a7r3_log_hex("CRASH_LR=", lr);
    a7r3_log_hex("CRASH_LR_OFF=", (mb && lr >= mb) ? (lr - mb) : 0UL);
    a7r3_log_hex("CRASH_R0=", r0);
    a7r3_log_hex("CRASH_R1=", r1);
    a7r3_log_hex("CRASH_FA=", fa);
    for (;;)
        a7r3_nanosleep_ms(1000u);
}

static void __attribute__((unused)) install_crash_catch(void)
{
    static const int sigs[4] = { 11, 7, 4, 6 };
    struct k_sigaction act;
    unsigned i;
    zmem(&act, sizeof(act));
    act.handler = crash_handler;
    act.flags = 4UL; /* SA_SIGINFO */
    for (i = 0u; i < 4u; i++)
        a7r3_sys4(174L /* __NR_rt_sigaction */, (long)sigs[i], (long)(uintptr_t)&act, 0L, 8L, 0L, 0L);
}

static void *probe_worker(void *arg)
{
    unsigned long biz, mpr;
    uint8_t dmm[0x40], resp[0x20], pm_yuv[0x40], pm_jpg[0x40];
    struct dmm_alc_unit u_yuv, u_jpg, u_hi;
    int has_yuv = 0, has_jpg = 0, has_hi = 0;
    uint8_t *va_yuv = NULL, *va_jpg = NULL;
    dmm_ctor_fn fn_ctor;
    dmm_dtor_fn fn_dtor;
    dmm_alloc_new_fn fn_alloc;
    dmm_open_fn fn_open;
    dmm_close_fn fn_close;
    dmm_free_fn fn_free;
    phyc_ctor_fn fn_pctor;
    phyc_getlog_fn fn_pget;
    phyc_dtor_fn fn_pdtor;
    (void)arg;

    a7r3_log_init("/tmp_bt/probe_dexp23.log");
    a7r3_log_str("DEXP23_START\n");
    {
        unsigned long vu2 = a7r3_mod_base("/viewUnified2.so");
        if (vu2) {
            typedef int (*get_int_fn)(void);
            get_int_fn fn_drv = (get_int_fn)(vu2 + 0x003c15d1UL);
            a7r3_log_hex("DRV_MODE=", (unsigned long)(uint32_t)fn_drv());
        }
    }
    biz = a7r3_mod_base("/libBizFw.so");
    mpr = a7r3_mod_base("/libmpr.so");
    g_mpr_base_for_sig = mpr;
    if (!biz || !mpr) { a7r3_log_str("NO_MOD\n"); return NULL; }

    fn_ctor  = (dmm_ctor_fn)(biz + BIZ_DMMCH_CTOR);
    fn_dtor  = (dmm_dtor_fn)(biz + BIZ_DMMCH_DTOR);
    fn_alloc = (dmm_alloc_new_fn)(biz + BIZ_DMMCH_ALLOC_NEW);
    fn_open  = (dmm_open_fn)(biz + BIZ_DMMCH_OPEN);
    fn_close = (dmm_close_fn)(biz + BIZ_DMMCH_CLOSE);
    fn_free  = (dmm_free_fn)(biz + BIZ_DMMCH_FREE);
    fn_pctor = (phyc_ctor_fn)(biz + BIZ_PHYCMEM_CTOR);
    fn_pget  = (phyc_getlog_fn)(biz + BIZ_PHYCMEM_GETLOG);
    fn_pdtor = (phyc_dtor_fn)(biz + BIZ_PHYCMEM_DTOR);

    zmem(dmm, sizeof(dmm));
    fn_ctor(dmm, (uint16_t)DMM_CLIENT_UNIT_ID);

    zmem(&u_yuv, sizeof(u_yuv));
    if (fn_alloc(dmm, &u_yuv, 0x000001bfu, 1u, 0u) == 0 && u_yuv.ret_code == 0 && u_yuv.unit_handle) {
        has_yuv = 1;
        a7r3_log_hex("YUV_PA=", u_yuv.phy_addr);
        a7r3_log_hex("YUV_SZ=", u_yuv.size);
        a7r3_log_hex("YUV_HD=", u_yuv.unit_handle);
    }
    zmem(&u_jpg, sizeof(u_jpg));
    if (fn_alloc(dmm, &u_jpg, 0x00081159u, 1u, 0u) == 0 && u_jpg.ret_code == 0 && u_jpg.unit_handle) {
        has_jpg = 1;
        a7r3_log_hex("JPG_PA=", u_jpg.phy_addr);
        a7r3_log_hex("JPG_SZ=", u_jpg.size);
        a7r3_log_hex("JPG_HD=", u_jpg.unit_handle);
    }
    zmem(&u_hi, sizeof(u_hi));
    if (fn_alloc(dmm, &u_hi, 0x000003c4u, 1u, 0u) == 0 && u_hi.ret_code == 0 && u_hi.unit_handle) {
        has_hi = 1;
        a7r3_log_hex("HI_PA=", u_hi.phy_addr);
        a7r3_log_hex("HI_SZ=", u_hi.size);
        a7r3_log_hex("HI_HD=", u_hi.unit_handle);
    } else {
        a7r3_log_hex("HI_FAIL=", (unsigned long)(uint16_t)u_hi.ret_code);
    }

    if (has_yuv && has_jpg) {
        uint32_t jsz = 0u, jw = 0u, jh = 0u;
        char jname[96];
        int frc;

        zmem(resp, sizeof(resp)); fn_open(dmm, resp, u_yuv.unit_handle, 0u);
        zmem(resp, sizeof(resp)); fn_open(dmm, resp, u_jpg.unit_handle, 0u);

        zmem(pm_yuv, sizeof(pm_yuv));
        fn_pctor(pm_yuv, u_yuv.phy_addr, u_yuv.size, 1, (uint32_t)DMM_CLIENT_UNIT_ID);
        va_yuv = (uint8_t *)fn_pget(pm_yuv);

        zmem(pm_jpg, sizeof(pm_jpg));
        fn_pctor(pm_jpg, u_jpg.phy_addr, u_jpg.size, 1, (uint32_t)DMM_CLIENT_UNIT_ID);
        va_jpg = (uint8_t *)fn_pget(pm_jpg);

        a7r3_log_hex("VA_YUV=", (unsigned long)va_yuv);
        a7r3_log_hex("VA_JPG=", (unsigned long)va_jpg);

        if (va_yuv && va_jpg) {
            jname[0] = '\0';
            frc = find_and_read_latest_jpg(va_jpg, u_jpg.size, &jsz, jname, sizeof(jname));
            a7r3_log_hex("JPG_READ_RC=", (unsigned long)(uint32_t)frc);
            a7r3_log_hex("JPG_READ_SZ=", (unsigned long)jsz);
            a7r3_log_str("JPG_PATH="); a7r3_log_str(jname); a7r3_log_str("\n");
            if (frc == 0 && parse_jpeg_sof(va_jpg, jsz, &jw, &jh) == 0) {
                void *mpr_if = *(void **)(mpr + MPR_IF_PTR_OFF);
                void **fc_pp = *(void ***)(mpr + MPR_FEACORE_PTR_OFF);
                void *fc = (fc_pp && a7r3_pm_readable(fc_pp, 4u)) ? *fc_pp : NULL;
                mpr_set_region_fn fn_setr = (mpr_set_region_fn)(mpr + MPR_SET_REGION_INFO);
                mpr_clr_region_fn fn_clrr = (mpr_clr_region_fn)(mpr + MPR_CLEAR_REGION_INFO);
                mpr_play_by_addr_fn fn_pba = (mpr_play_by_addr_fn)(mpr + MPR_PLAY_BY_ADDR);

                a7r3_log_hex("MPR_IF=", (unsigned long)mpr_if);
                a7r3_log_hex("FEACORE=", (unsigned long)fc);
                if (mpr_if && fc && a7r3_pm_writable(fc, 4u)) {
                    unsigned long orig_vt = *(unsigned long *)fc;
                    a7r3_log_hex("FC_VT_OFF=", orig_vt - mpr);
                    if (orig_vt == mpr + MPR_FEACORE_VPTR_OFF) {
                        struct mpr_region_info rinfo;
                        struct still_dec_ctrl_by_addr ctrl;
                        unsigned long reg_id = 0UL;
                        unsigned seq0, i;
                        int src, prc;

                        for (i = 0u; i < 14u; i++)
                            g_fc_vt_raw[i] = ((const unsigned long *)orig_vt)[i];
                        g_real_send_cb = (feacore_send_cb_fn)g_fc_vt_raw[7];
                        g_fc_vt_raw[7] = (unsigned long)(uintptr_t)hook_feacore_send_cb;
                        g_fc_vptr_slot = (volatile unsigned long *)fc;
                        g_orig_fc_vptr = orig_vt;
                        a7r3_dsb();
                        *g_fc_vptr_slot = (unsigned long)(uintptr_t)g_fc_vt_raw;
                        a7r3_dsb();

                        zmem(&rinfo, sizeof(rinfo));
                        rinfo.dec_unit_type   = 0x000001bfu;
                        rinfo.dec_unit_handle = u_yuv.unit_handle;
                        rinfo.dec_phy_addr    = u_yuv.phy_addr;
                        rinfo.dec_offset      = 0u;
                        rinfo.dec_size        = u_yuv.size;
                        rinfo.bg_y = 0u; rinfo.bg_cb = 128u; rinfo.bg_cr = 128u;
                        rinfo.enable_layout   = 1u;
                        rinfo.canvas_w = 640u; rinfo.canvas_h = 424u;
                        rinfo.layout_w = 640u; rinfo.layout_h = 424u;
                        rinfo.yc_unit_type    = 0x000001bfu;
                        rinfo.yc_unit_handle  = u_yuv.unit_handle;
                        rinfo.yc_phy_addr     = u_yuv.phy_addr;
                        rinfo.yc_offset       = 0u;
                        rinfo.yc_size         = u_yuv.size;

                        src = fn_setr(mpr_if, &rinfo, &reg_id);
                        a7r3_log_hex("SETREG_RC=", (unsigned long)(uint32_t)src);
                        a7r3_log_hex("REG_ID=", reg_id);
                        if (src == 0 && reg_id != 0UL) {
                            zmem(&ctrl, sizeof(ctrl));
                            ctrl.src_unit_handle = u_jpg.unit_handle;
                            ctrl.src_unit_type   = 0x00081159u;
                            ctrl.src_phys_addr   = u_jpg.phy_addr;
                            ctrl.src_offset      = 0u;
                            ctrl.src_size_bytes  = jsz;
                            ctrl.size_x          = jw & ~3u;
                            ctrl.size_y          = jh;
                            for (i = 0u; i < 32u; i++) va_yuv[i] = 0xa5u;
                            seq0 = g_cb_seq;
                            a7r3_log_str("CALL_PSBA\n");
                            prc = fn_pba(mpr_if, reg_id, &ctrl, 0u, 0u, 0u);
                            a7r3_log_hex("PSBA_RC=", (unsigned long)(uint32_t)prc);
                            if (prc == 0) {
                                unsigned deadline = a7r3_now_ms() + 4000u;
                                while (g_cb_seq == seq0 && (int)(deadline - a7r3_now_ms()) > 0)
                                    a7r3_futex_wait(&g_cb_seq, seq0, 100u);
                                a7r3_log_hex("CB_GOT=", (unsigned long)(g_cb_seq != seq0));
                                a7r3_log_hex("CB_ERR=", g_cb_last_err);
                                for (i = 0u; i < 6u; i++)
                                    a7r3_log_hex("Y0_", ((const uint32_t *)va_yuv)[i]);
                            }
                            fn_clrr(mpr_if, reg_id);
                        }
                        *g_fc_vptr_slot = g_orig_fc_vptr;
                        a7r3_dsb();
                    }
                }
            }
        }
        if (va_jpg) fn_pdtor(pm_jpg);
        if (va_yuv) fn_pdtor(pm_yuv);
        zmem(resp, sizeof(resp)); fn_close(dmm, resp, u_jpg.unit_handle, 0u);
        zmem(resp, sizeof(resp)); fn_close(dmm, resp, u_yuv.unit_handle, 0u);
    }

    if (has_hi)  { zmem(resp, sizeof(resp)); fn_free(dmm, resp, u_hi.unit_handle, 0u); }
    if (has_jpg) { zmem(resp, sizeof(resp)); fn_free(dmm, resp, u_jpg.unit_handle, 0u); }
    if (has_yuv) { zmem(resp, sizeof(resp)); fn_free(dmm, resp, u_yuv.unit_handle, 0u); }
    fn_dtor(dmm);
    a7r3_log_str("DEXP23_DONE\n");
    return NULL;
}

extern int pthread_create(unsigned long *thread, const void *attr,
                          void *(*start_routine)(void *), void *arg)
    __attribute__((weak));

__attribute__((constructor)) static void probe_dexp_ctor(void)
{
    unsigned long tid = 0;
    int (*volatile pcreate)(unsigned long *, const void *,
                            void *(*)(void *), void *) = pthread_create;
    if (!a7r3_comm_is_im())
        return;
    if (pcreate)
        pcreate(&tid, NULL, probe_worker, NULL);
}
