#ifndef A7R3_TXT_H
#define A7R3_TXT_H

/* Tiny freestanding text builder for the SD-card report files.
 *
 * No libc, no stdio: a module builds its report with these helpers and hands
 * the buffer to a7r3_shutter_sfx_write_sd_file().  Every helper returns the
 * new length and never writes past cap, so a caller can chain them. */

static inline unsigned a7r3_txt_put(char *buf, unsigned cap, unsigned len,
                                    const char *s)
{
    if (!buf || !s)
        return len;
    while (*s && len + 1u < cap)
        buf[len++] = *s++;
    return len;
}

/* 8 hex digits (low 32 bits), enough for every address we report. */
static inline unsigned a7r3_txt_hex(char *buf, unsigned cap, unsigned len,
                                    unsigned long v)
{
    static const char hx[16] = { '0', '1', '2', '3', '4', '5', '6', '7',
                                 '8', '9', 'a', 'b', 'c', 'd', 'e', 'f' };
    int shift;

    if (!buf)
        return len;
    for (shift = 28; shift >= 0; shift -= 4) {
        if (len + 1u >= cap)
            break;
        buf[len++] = hx[(v >> shift) & 0xfu];
    }
    return len;
}

static inline unsigned a7r3_txt_dec(char *buf, unsigned cap, unsigned len,
                                    unsigned v)
{
    char tmp[10];
    unsigned n = 0;

    if (!buf)
        return len;
    if (!v) {
        tmp[n++] = '0';
    } else {
        while (v && n < (unsigned)sizeof(tmp)) {
            tmp[n++] = (char)('0' + (v % 10u));
            v /= 10u;
        }
    }
    while (n && len + 1u < cap)
        buf[len++] = tmp[--n];
    return len;
}

#endif /* A7R3_TXT_H */
