/* nf10_dump.c - READ-ONLY helper for a backup of /dev/nflasha10 (plan C prerequisite).
 *
 * Usage on the camera:  nf10_dump <block>      (block 0..3071, 4096 bytes each)
 * Output (stdout):
 *     BLK <block>
 *     CRC <crc32 of the block, 8 hex digits>
 *     16 lines of 512 hex digits (the block, 256 bytes per line)
 *     END
 * Opens the device O_RDONLY only. Never writes, never unlinks, never mounts. Exit codes:
 * 2 bad argument, 3 open, 4 lseek, 5 short read, 6 stdout write.
 *
 * Layout follows the sibling helper that runs on the camera (zve10 read_page.S): no bss, all data on
 * the stack, one loadable segment, and every write(2) is at most 513 bytes. An earlier version with a
 * 12 KB bss and one 8 KB write made the camera fault and reboot; do not go back to that.
 * Freestanding ARMv7 EABI, raw svc syscalls. Built by tools/camera_dump/nf10_backup.py.
 */

#define NF_DEV_PATH    "/dev/nflasha10"
#define NF_BLK         4096u
#define NF_BLOCKS      3072u          /* 12582912 / 4096 */
#define NF_LINE_DATA   256u           /* bytes per hex line */
#define NF_LINE_CHARS  512u           /* hex chars per line */
#define NF_WRITE_MAX   513u           /* max bytes per write(2) */

#define NF_EXIT_BAD_ARG 2
#define NF_EXIT_OPEN    3
#define NF_EXIT_SEEK    4
#define NF_EXIT_READ    5
#define NF_EXIT_WRITE   6

#define NR_EXIT   1
#define NR_READ   3
#define NR_WRITE  4
#define NR_OPEN   5
#define NR_CLOSE  6
#define NR_LSEEK  19
#define EINTR_NEG (-4)

static long sc3(long nr, long a0, long a1, long a2)
{
    register long r7 __asm__("r7") = nr;
    register long r0 __asm__("r0") = a0;
    register long r1 __asm__("r1") = a1;
    register long r2 __asm__("r2") = a2;
    __asm__ volatile("svc #0" : "+r"(r0) : "r"(r1), "r"(r2), "r"(r7) : "memory");
    return r0;
}

/* Process entry: r0 = initial sp (argc, argv[], NULL, ...). */
__asm__(
    ".section .text._start,\"ax\",%progbits\n"
    ".global _start\n"
    ".type _start,%function\n"
    "_start:\n"
    "  mov r0, sp\n"
    "  bl nf_main\n"
    "  mov r0, #0\n"
    "  mov r7, #1\n"
    "  svc #0\n");

static int parse_block(const char *s, unsigned *out)
{
    unsigned v = 0, n = 0;
    if (!s)
        return -1;
    while (s[n] >= '0' && s[n] <= '9') {
        v = v * 10u + (unsigned)(s[n] - '0');
        if (v >= NF_BLOCKS)
            return -1;                  /* valid blocks are 0..NF_BLOCKS-1; also bounds the loop */
        n++;
    }
    if (n == 0 || s[n] != '\0')
        return -1;
    *out = v;
    return 0;
}

static unsigned crc32_buf(const unsigned char *p, unsigned n)
{
    unsigned crc = 0xFFFFFFFFu, i;
    int k;
    for (i = 0; i < n; i++) {
        crc ^= p[i];
        for (k = 0; k < 8; k++)
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

static int write_all(const char *p, unsigned n)
{
    unsigned done = 0;
    while (done < n) {
        unsigned want = n - done;
        long r;
        if (want > NF_WRITE_MAX)
            want = NF_WRITE_MAX;
        r = sc3(NR_WRITE, 1, (long)(p + done), (long)want);
        if (r == EINTR_NEG)
            continue;
        if (r <= 0)
            return -1;
        done += (unsigned)r;
    }
    return 0;
}

static unsigned put_dec(char *o, unsigned pos, unsigned v)
{
    char t[12];
    unsigned n = 0;
    do {
        t[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    } while (v);
    while (n)
        o[pos++] = t[--n];
    return pos;
}

static unsigned put_hex_bytes(char *o, unsigned pos, const unsigned char *p, unsigned n)
{
    static const char hx[] = "0123456789abcdef";
    unsigned i;
    for (i = 0; i < n; i++) {
        o[pos++] = hx[p[i] >> 4];
        o[pos++] = hx[p[i] & 0x0Fu];
    }
    return pos;
}

void nf_main(long *sp)
{
    long argc = sp[0];
    char **argv = (char **)(sp + 1);
    unsigned char blk_buf[NF_BLK];
    char hdr[32];
    char line[NF_LINE_CHARS + 1];
    unsigned blk = 0, done = 0, crc, len, i;
    long fd, got;

    if (argc != 2 || parse_block(argv[1], &blk) != 0)
        sc3(NR_EXIT, NF_EXIT_BAD_ARG, 0, 0);

    fd = sc3(NR_OPEN, (long)NF_DEV_PATH, 0 /* O_RDONLY */, 0);
    if (fd < 0)
        sc3(NR_EXIT, NF_EXIT_OPEN, 0, 0);
    if (sc3(NR_LSEEK, fd, (long)(blk * NF_BLK), 0 /* SEEK_SET */) < 0)
        sc3(NR_EXIT, NF_EXIT_SEEK, 0, 0);

    while (done < NF_BLK) {
        got = sc3(NR_READ, fd, (long)(blk_buf + done), (long)(NF_BLK - done));
        if (got == EINTR_NEG)
            continue;
        if (got <= 0)
            break;
        done += (unsigned)got;
    }
    sc3(NR_CLOSE, fd, 0, 0);
    if (done != NF_BLK)
        sc3(NR_EXIT, NF_EXIT_READ, 0, 0);

    crc = crc32_buf(blk_buf, NF_BLK);

    len = 0;
    len = put_dec(hdr, len, blk);
    /* header line "BLK <n>\n" */
    {
        char h1[16];
        unsigned l1 = 0;
        const char *p = "BLK ";
        while (*p)
            h1[l1++] = *p++;
        for (i = 0; i < len; i++)
            h1[l1++] = hdr[i];
        h1[l1++] = '\n';
        if (write_all(h1, l1) != 0)
            sc3(NR_EXIT, NF_EXIT_WRITE, 0, 0);
    }
    {
        char h2[16];
        unsigned l2 = 0;
        unsigned char c[4];
        c[0] = (unsigned char)(crc >> 24);
        c[1] = (unsigned char)(crc >> 16);
        c[2] = (unsigned char)(crc >> 8);
        c[3] = (unsigned char)crc;
        {
            const char *p = "CRC ";
            while (*p)
                h2[l2++] = *p++;
        }
        l2 = put_hex_bytes(h2, l2, c, 4);
        h2[l2++] = '\n';
        if (write_all(h2, l2) != 0)
            sc3(NR_EXIT, NF_EXIT_WRITE, 0, 0);
    }

    for (i = 0; i < NF_BLK; i += NF_LINE_DATA) {
        put_hex_bytes(line, 0, blk_buf + i, NF_LINE_DATA);
        line[NF_LINE_CHARS] = '\n';
        if (write_all(line, NF_LINE_CHARS + 1u) != 0)
            sc3(NR_EXIT, NF_EXIT_WRITE, 0, 0);
    }

    {
        static const char end[] = "END\n";
        if (write_all(end, 4) != 0)
            sc3(NR_EXIT, NF_EXIT_WRITE, 0, 0);
    }
    sc3(NR_EXIT, 0, 0, 0);
}
