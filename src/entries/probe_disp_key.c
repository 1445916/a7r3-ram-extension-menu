/* Zero-hook pure-RAM key-click daemon: sends one DISP (UP = 0x003) click
 * whenever /tmp_bt/disp_tap exists (removes the flag after clicking).
 * Exits cleanly when /tmp_bt/disp_quit exists.
 */
#include "a7r3_sys.h"

#define LIBOBJ_OSAL_VALLOC_GOT 0x0121c35cUL
#define LIBOBJ_OSAL_SND_GOT    0x0121ca94UL
#define LIBOBJ_OSAL_FREE_GOT   0x0121c7a8UL
#define QID_INPUT_MAIN         0x007a0020u
#define KEY_DISP               0x003u
#define TAP_PATH               "/tmp_bt/disp_tap"
#define QUIT_PATH              "/tmp_bt/disp_quit"

typedef int (*osal_valloc_fn)(unsigned qid, void **msg_out, unsigned size, int timeout);
typedef int (*osal_snd_fn)(unsigned qid, void *msg);
typedef int (*osal_free_fn)(unsigned qid, void *msg);

extern int pthread_create(unsigned long *tid, const void *attr,
                          void *(*fn)(void *), void *arg) __attribute__((weak));
extern int pthread_detach(unsigned long tid) __attribute__((weak));

static int send_msg4(osal_valloc_fn valloc, osal_snd_fn snd, osal_free_fn fr,
                     unsigned w0, unsigned w1, unsigned w2, unsigned w3)
{
    void *msg = NULL;
    unsigned *w;
    if (valloc(QID_INPUT_MAIN, &msg, 16u, 100) != 0 || !msg)
        return -1;
    w = (unsigned *)msg;
    w[0] = w0; w[1] = w1; w[2] = w2; w[3] = w3;
    a7r3_dsb();
    if (snd(QID_INPUT_MAIN, msg) != 0) {
        if (fr) fr(QID_INPUT_MAIN, msg);
        return -2;
    }
    return 0;
}

static void *worker(void *arg)
{
    unsigned long obj, uipc;
    osal_valloc_fn valloc;
    osal_snd_fn snd;
    osal_free_fn fr;
    (void)arg;

    a7r3_unlink(TAP_PATH);
    a7r3_unlink(QUIT_PATH);
    a7r3_maps_reload();
    obj = a7r3_mod_base("/libObj.so");
    uipc = a7r3_mod_base("/libosal_uipc.so");
    if (!obj || !uipc) return NULL;
    valloc = (osal_valloc_fn)(*(volatile unsigned long *)(obj + LIBOBJ_OSAL_VALLOC_GOT));
    snd    = (osal_snd_fn)(*(volatile unsigned long *)(obj + LIBOBJ_OSAL_SND_GOT));
    fr     = (osal_free_fn)(*(volatile unsigned long *)(obj + LIBOBJ_OSAL_FREE_GOT));
    if ((unsigned long)valloc < uipc || (unsigned long)valloc > uipc + 0x100000UL ||
        (unsigned long)snd < uipc || (unsigned long)snd > uipc + 0x100000UL)
        return NULL;

    while (!a7r3_file_exists(QUIT_PATH)) {
        if (a7r3_file_exists(TAP_PATH)) {
            a7r3_unlink(TAP_PATH);
            (void)send_msg4(valloc, snd, fr, KEY_DISP, 0u, 1u, 0u);
            a7r3_nanosleep_ms(60u);
            (void)send_msg4(valloc, snd, fr, KEY_DISP, 0u, 0u, 0u);
        }
        a7r3_nanosleep_ms(50u);
    }
    return NULL;
}

__attribute__((constructor))
static void init(void)
{
    static int started;
    unsigned long tid = 0UL;
    if (started || !a7r3_comm_is_im()) return;
    started = 1;
    if (pthread_create && pthread_create(&tid, NULL, worker, NULL) == 0) {
        if (pthread_detach) pthread_detach(tid);
    }
}
