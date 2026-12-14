#include "a7r3_ai_bridge.h"
#include "a7r3_mjpeg.h"
#include "a7r3_sys.h"
#include "a7r3_fb.h"
#include "a7r3_input.h"
#include "a7r3_pb_focus.h"
#include "a7r3_menu_touch.h"
#include "a7r3_lut_view.h"
#include "a7r3_display_cal.h"

#define AI_SYS_POLL       168L
#define AI_SYS_SOCKET     281L
#define AI_SYS_BIND       282L
#define AI_SYS_LISTEN     284L
#define AI_SYS_ACCEPT     285L
#define AI_SYS_SEND       289L
#define AI_SYS_RECV       291L
#define AI_SYS_SETSOCKOPT 294L

#define AI_AF_INET        2
#define AI_SOCK_STREAM    1
#define AI_SOL_SOCKET     1
#define AI_SO_REUSEADDR   2
#define AI_SO_RCVTIMEO    20
#define AI_SO_SNDTIMEO    21
#define AI_IPPROTO_TCP    6
#define AI_TCP_NODELAY    1
#define AI_MSG_DONTWAIT   0x40
#define AI_MSG_NOSIGNAL   0x4000
#define AI_POLLIN         1
#define AI_POLLOUT        4
#define AI_POLLERR_HUP    (8 | 16)
#define AI_EAGAIN_NEG     (-11L)

#define AI_PORT           19556u
#define LV_MAP_PHYS       0x240c5000UL
#define LV_MAP_LEN        0x004c5000UL
#define LV_HALF_OFF       0x096000u
#define LV_SRC_STRIDE     640u

#define AI_W              320u
#define AI_H              212u
#define AI_Y_SZ           (AI_W * AI_H)
#define AI_UV_SZ          ((AI_W >> 1) * (AI_H >> 1))
#define AI_YUV_SZ         (AI_Y_SZ + 2u * AI_UV_SZ)
#define AI_HDR_SZ         14u
#define AI_STAGE_WORDS    ((AI_W * AI_H) / 2u)

#define AI_FLAG_AF_MOVE   0x01u

extern int pthread_create(unsigned long *tid, const void *attr,
                          void *(*fn)(void *), void *arg)
    __attribute__((weak));

struct ai_pollfd {
    int fd;
    short events;
    short revents;
};

struct ai_timeval {
    long tv_sec;
    long tv_usec;
};

struct ai_sockaddr_in {
    uint16_t sin_family;
    uint16_t sin_port;
    uint32_t sin_addr;
    uint8_t  sin_zero[8];
};

static const unsigned long g_slot_off[6] = {
    0x000200UL, 0x0cba00UL, 0x197200UL, 0x262a00UL, 0x32e200UL, 0x3f9a00UL
};

static volatile const uint8_t *g_lv;
static volatile int g_run;
static volatile int g_done;
static int g_started;
static int g_sfd = -1;
static unsigned g_lv_sig[6];
static unsigned g_lv_cur_slot;
static unsigned g_lv_prev_slot;
static int g_lv_sigs_init;
static uint32_t g_stage[AI_STAGE_WORDS];
static uint8_t g_tx[AI_HDR_SZ + AI_YUV_SZ];

static unsigned lv_sig(const volatile uint8_t *buf)
{
    static const unsigned rows[4] = { 28u, 72u, 118u, 162u };
    static const unsigned cols[4] = { 48u, 120u, 200u, 272u };
    unsigned r, c, s = 0x811c9dc5u;
    for (r = 0u; r < 4u; r++) {
        unsigned ro = rows[r] * LV_SRC_STRIDE;
        for (c = 0u; c < 4u; c++)
            s = (s ^ buf[ro + cols[c] * 2u + 1u]) * 16777619u;
    }
    return s;
}

static unsigned edge_sig(const volatile uint8_t *buf)
{
    static const unsigned rows[2] = { 4u, 208u };
    static const unsigned cols[4] = { 40u, 120u, 200u, 280u };
    unsigned r, c, s = 0x811c9dc5u;
    for (r = 0u; r < 2u; r++) {
        unsigned ro = rows[r] * LV_SRC_STRIDE;
        for (c = 0u; c < 4u; c++)
            s = (s ^ buf[ro + cols[c] * 2u + 1u]) * 16777619u;
    }
    return s;
}

static unsigned pick_photo_slot(void)
{
    unsigned i, idx, chosen = g_lv_cur_slot;
    int chg = 0;

    if (!g_lv_sigs_init) {
        for (i = 0u; i < 6u; i++)
            g_lv_sig[i] = lv_sig(g_lv + g_slot_off[i] + LV_HALF_OFF);
        g_lv_sigs_init = 1;
        return g_lv_cur_slot;
    }
    idx = g_lv_cur_slot + 1u;
    if (idx >= 6u) idx = 0u;
    for (i = 0u; i < 6u; i++) {
        unsigned s = lv_sig(g_lv + g_slot_off[idx] + LV_HALF_OFF);
        if (s != g_lv_sig[idx]) {
            if (!chg) { chosen = idx; chg = 1; }
            g_lv_sig[idx] = s;
        }
        idx++;
        if (idx >= 6u) idx = 0u;
    }
    if (chg && chosen != g_lv_cur_slot) {
        g_lv_prev_slot = g_lv_cur_slot;
        g_lv_cur_slot = chosen;
    }
    return g_lv_prev_slot;
}

static void copy_half_to_stage(const volatile uint8_t *half)
{
    const volatile uint32_t *s = (const volatile uint32_t *)half;
    uint32_t *d = g_stage;
    unsigned i;

    for (i = 0u; i < AI_STAGE_WORDS; i += 4u) {
        uint32_t w0 = s[i + 0u];
        uint32_t w1 = s[i + 1u];
        uint32_t w2 = s[i + 2u];
        uint32_t w3 = s[i + 3u];
        d[i + 0u] = w0;
        d[i + 1u] = w1;
        d[i + 2u] = w2;
        d[i + 3u] = w3;
    }
}

static unsigned capture_photo_half_mjpeg(unsigned slot, uint8_t *dst, unsigned cap)
{
    const volatile uint8_t *half = g_lv + g_slot_off[slot] + LV_HALF_OFF;
    unsigned s0 = edge_sig(half);
    copy_half_to_stage(half);
    if (edge_sig(half) != s0 && g_lv_cur_slot != slot) {
        half = g_lv + g_slot_off[g_lv_cur_slot] + LV_HALF_OFF;
        copy_half_to_stage(half);
    }
    return a7r3_mjpeg_encode_uyvy320x212(g_stage, dst, cap);
}

static int wait_io_or_preempt(int fd, short events)
{
    int tries;
    for (tries = 0; tries < 16 && g_run; tries++) {
        struct ai_pollfd pfds[2];
        long prc;

        pfds[0].fd = fd;
        pfds[0].events = events;
        pfds[0].revents = 0;
        pfds[1].fd = g_sfd;
        pfds[1].events = AI_POLLIN;
        pfds[1].revents = 0;
        prc = a7r3_sys3(AI_SYS_POLL, (long)pfds, (g_sfd >= 0) ? 2L : 1L, 250L);
        if (!g_run || prc < 0)
            return -1;
        if (g_sfd >= 0 && (pfds[1].revents & AI_POLLIN))
            return -1;
        if (pfds[0].revents & AI_POLLERR_HUP)
            return -1;
        if (prc > 0 && (pfds[0].revents & events))
            return 0;
    }
    return -1;
}

static int send_all(int fd, const uint8_t *buf, unsigned len)
{
    unsigned off = 0u;
    int ea = 0;
    while (off < len && g_run) {
        long r;
        if (wait_io_or_preempt(fd, AI_POLLOUT) != 0)
            return -1;
        r = a7r3_sys4(AI_SYS_SEND, fd, (long)(buf + off), (long)(len - off),
                      AI_MSG_NOSIGNAL | AI_MSG_DONTWAIT, 0, 0);
        if (r == AI_EAGAIN_NEG && ++ea < 16)
            continue;
        if (r <= 0)
            return -1;
        ea = 0;
        off += (unsigned)r;
    }
    return (off == len) ? 0 : -1;
}

static int recv_exact(int fd, uint8_t *buf, unsigned len)
{
    unsigned off = 0u;
    int ea = 0;
    while (off < len && g_run) {
        long r;
        if (wait_io_or_preempt(fd, AI_POLLIN) != 0)
            return -1;
        r = a7r3_sys4(AI_SYS_RECV, fd, (long)(buf + off), (long)(len - off),
                      AI_MSG_DONTWAIT, 0, 0);
        if (r == AI_EAGAIN_NEG && ++ea < 16)
            continue;
        if (r <= 0)
            return -1;
        ea = 0;
        off += (unsigned)r;
    }
    return (off == len) ? 0 : -1;
}

static int allow_ai_af(unsigned now)
{
    if (!a7r3_pb_focus_is_liveview())
        return 0;
    if (a7r3_menu_touch_menu_open() || a7r3_menu_touch_fn_open() ||
        a7r3_menu_touch_wb_open() || a7r3_lut_view_is_open() ||
        a7r3_display_cal_is_view_open())
        return 0;
    if ((unsigned)(now - a7r3_input_last_real_touch_ms()) < 500u)
        return 0;
    return 1;
}

static void handle_client(int cfd)
{
    int one = 1;
    struct ai_timeval rcv_tv = { 4L, 0L };
    unsigned fid = 0u;

    a7r3_sys4(AI_SYS_SETSOCKOPT, cfd, AI_IPPROTO_TCP, AI_TCP_NODELAY,
              (long)&one, sizeof(one), 0);
    a7r3_sys4(AI_SYS_SETSOCKOPT, cfd, AI_SOL_SOCKET, AI_SO_RCVTIMEO,
              (long)&rcv_tv, sizeof(rcv_tv), 0);
    a7r3_sys4(AI_SYS_SETSOCKOPT, cfd, AI_SOL_SOCKET, AI_SO_SNDTIMEO,
              (long)&rcv_tv, sizeof(rcv_tv), 0);
    g_lv_sigs_init = 0;
    a7r3_log_str("SDK_AIBRIDGE_CONN\n");
    a7r3_fb_toast_show("AI HUB LINKED", 1400u);

    while (g_run) {
        unsigned t0 = a7r3_now_ms();
        unsigned slot = pick_photo_slot();
        unsigned jpg_len;
        uint8_t rx[22];

        jpg_len = capture_photo_half_mjpeg(slot, g_tx + AI_HDR_SZ,
                                           (unsigned)sizeof(g_tx) - AI_HDR_SZ);
        if (jpg_len == 0u)
            continue;
        g_tx[0] = 'L'; g_tx[1] = 'V'; g_tx[2] = 'F'; g_tx[3] = '2';
        g_tx[4] = (uint8_t)(fid & 0xffu);
        g_tx[5] = (uint8_t)((fid >> 8) & 0xffu);
        g_tx[6] = (uint8_t)(AI_W & 0xffu);
        g_tx[7] = (uint8_t)(AI_W >> 8);
        g_tx[8] = (uint8_t)(AI_H & 0xffu);
        g_tx[9] = (uint8_t)(AI_H >> 8);
        g_tx[10] = (uint8_t)(jpg_len & 0xffu);
        g_tx[11] = (uint8_t)((jpg_len >> 8) & 0xffu);
        g_tx[12] = (uint8_t)((jpg_len >> 16) & 0xffu);
        g_tx[13] = (uint8_t)((jpg_len >> 24) & 0xffu);

        if (send_all(cfd, g_tx, AI_HDR_SZ + jpg_len) != 0)
            break;
        if (recv_exact(cfd, rx, sizeof(rx)) != 0)
            break;

        if (rx[0] == 'R' && rx[1] == 'E' && rx[2] == 'S' && rx[3] == '1') {
            unsigned flags = rx[6];
            unsigned fx = (unsigned)rx[8]  | ((unsigned)rx[9]  << 8);
            unsigned fy = (unsigned)rx[10] | ((unsigned)rx[11] << 8);
            unsigned now = a7r3_now_ms();
            if (flags & AI_FLAG_AF_MOVE) {
                if (allow_ai_af(now)) {
                    int sx = (int)(fx * 2u);
                    int sy = (int)(fy * 2u);
                    a7r3_input_send_touch_tap(sx, sy);
                    a7r3_log_hex("SDK_AI_AF=", ((unsigned long)sx << 16) | (unsigned long)(sy & 0xffff));
                } else {
                    unsigned long m = 0UL;
                    if (!a7r3_pb_focus_is_liveview()) m |= 1UL;
                    if (a7r3_menu_touch_menu_open()) m |= 2UL;
                    if (a7r3_menu_touch_fn_open()) m |= 4UL;
                    if (a7r3_menu_touch_wb_open()) m |= 8UL;
                    if (a7r3_lut_view_is_open()) m |= 16UL;
                    if (a7r3_display_cal_is_view_open()) m |= 32UL;
                    if ((unsigned)(now - a7r3_input_last_real_touch_ms()) < 500u) m |= 64UL;
                    a7r3_log_hex("SDK_AI_SKIP=", m);
                }
            }
        }
        fid++;
        {
            unsigned dt = a7r3_now_ms() - t0;
            if (dt < 33u)
                a7r3_nanosleep_ms(33u - dt);
        }
    }
    a7r3_log_str("SDK_AIBRIDGE_DISC\n");
}

static void *ai_bridge_thread(void *arg)
{
    (void)arg;
    while (g_run) {
        struct ai_pollfd pfd;
        long prc;

        pfd.fd = g_sfd;
        pfd.events = AI_POLLIN;
        pfd.revents = 0;
        prc = a7r3_sys3(AI_SYS_POLL, (long)&pfd, 1L, 150L);
        if (!g_run)
            break;
        if (prc > 0 && (pfd.revents & AI_POLLIN)) {
            int cfd = (int)a7r3_sys3(AI_SYS_ACCEPT, g_sfd, 0, 0);
            if (cfd >= 0) {
                handle_client(cfd);
                a7r3_close(cfd);
            }
        }
    }
    g_done = 1;
    a7r3_dsb();
    return NULL;
}

int a7r3_ai_bridge_install(void)
{
    int fd, sfd, one = 1;
    unsigned i;
    void *m;
    struct ai_sockaddr_in sa;
    unsigned long tid = 0;
    int (*volatile pcreate)(unsigned long *, const void *,
                            void *(*)(void *), void *) = pthread_create;

    if (g_started)
        return 0;

    fd = a7r3_open("/dev/mem", A7R3_O_RDONLY | A7R3_O_SYNC, 0);
    if (fd < 0)
        return -1;
    m = a7r3_mmap2(NULL, LV_MAP_LEN, A7R3_PROT_READ, A7R3_MAP_SHARED, fd, LV_MAP_PHYS >> 12);
    a7r3_close(fd);
    g_lv = ((unsigned long)m >= 0xfffff000UL || !m) ? NULL : (const uint8_t *)m;
    if (!g_lv)
        return -2;

    sfd = (int)a7r3_sys3(AI_SYS_SOCKET, AI_AF_INET, AI_SOCK_STREAM, 0);
    if (sfd < 0) {
        a7r3_munmap((void *)g_lv, LV_MAP_LEN);
        g_lv = NULL;
        return -3;
    }
    a7r3_sys4(AI_SYS_SETSOCKOPT, sfd, AI_SOL_SOCKET, AI_SO_REUSEADDR,
              (long)&one, sizeof(one), 0);
    for (i = 0u; i < (unsigned)sizeof(sa); i++)
        ((uint8_t *)&sa)[i] = 0u;
    sa.sin_family = AI_AF_INET;
    sa.sin_port = (uint16_t)((AI_PORT >> 8) | ((AI_PORT & 0xffu) << 8));
    sa.sin_addr = 0u;
    if (a7r3_sys3(AI_SYS_BIND, sfd, (long)&sa, sizeof(sa)) < 0 ||
        a7r3_sys2(AI_SYS_LISTEN, sfd, 2L) < 0) {
        a7r3_close(sfd);
        a7r3_munmap((void *)g_lv, LV_MAP_LEN);
        g_lv = NULL;
        return -4;
    }

    g_sfd = sfd;
    g_lv_sigs_init = 0;
    g_run = 1;
    g_done = 0;
    a7r3_dsb();
    if (!pcreate || pcreate(&tid, NULL, ai_bridge_thread, NULL) != 0) {
        g_run = 0;
        a7r3_close(sfd);
        g_sfd = -1;
        a7r3_munmap((void *)g_lv, LV_MAP_LEN);
        g_lv = NULL;
        return -5;
    }
    g_started = 1;
    a7r3_log_str("SDK_AIBRIDGE_READY\n");
    return 0;
}

void a7r3_ai_bridge_remove(void)
{
    unsigned k;
    if (!g_started)
        return;
    g_run = 0;
    a7r3_dsb();
    for (k = 0u; k < 60u && !g_done; k++)
        a7r3_nanosleep_ms(20u);
    if (g_sfd >= 0) {
        a7r3_close(g_sfd);
        g_sfd = -1;
    }
    if (g_lv) {
        a7r3_munmap((void *)g_lv, LV_MAP_LEN);
        g_lv = NULL;
    }
    g_started = 0;
    a7r3_log_str("SDK_AIBRIDGE_STOP\n");
}
