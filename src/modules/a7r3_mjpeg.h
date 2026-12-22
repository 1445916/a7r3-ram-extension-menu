#ifndef A7R3_MJPEG_H
#define A7R3_MJPEG_H

#include <stdint.h>

/* Standard ITU-T.81 Annex K quantization tables (natural row-major order),
 * scaled to Q=75 (factor = 200 - 2*75 = 50) at encode time. */
static const uint8_t a7r3_mjpeg_std_lum_q[64] = {
    16, 11, 10, 16, 24, 40, 51, 61,
    12, 12, 14, 19, 26, 58, 60, 55,
    14, 13, 16, 24, 40, 57, 69, 56,
    14, 17, 22, 29, 51, 87, 80, 62,
    18, 22, 37, 56, 68,109,103, 77,
    24, 35, 55, 64, 81,104,113, 92,
    49, 64, 78, 87,103,121,120,101,
    72, 92, 95, 98,112,100,103, 99
};

static const uint8_t a7r3_mjpeg_std_chr_q[64] = {
    17, 18, 24, 47, 99, 99, 99, 99,
    18, 21, 26, 66, 99, 99, 99, 99,
    24, 26, 56, 99, 99, 99, 99, 99,
    47, 66, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99
};

static const uint8_t a7r3_mjpeg_zz[64] = {
     0,  1,  8, 16,  9,  2,  3, 10,
    17, 24, 32, 25, 18, 11,  4,  5,
    12, 19, 26, 33, 40, 48, 41, 34,
    27, 20, 13,  6,  7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36,
    29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46,
    53, 60, 61, 54, 47, 55, 62, 63
};

/* AAN 1D FDCT scale factors * 1024 (aan[u] * aan[v] used for integer divisors) */
static const uint16_t a7r3_mjpeg_aan_q10[8] = {
    1024, 1420, 1338, 1204, 1024, 805, 554, 283
};

/* Standard Annex K Huffman bit-count + symbol tables */
static const uint8_t a7r3_mjpeg_dc_lum_bits[16] = {
    0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0
};
static const uint8_t a7r3_mjpeg_dc_lum_vals[12] = {
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11
};

static const uint8_t a7r3_mjpeg_dc_chr_bits[16] = {
    0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0
};
static const uint8_t a7r3_mjpeg_dc_chr_vals[12] = {
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11
};

static const uint8_t a7r3_mjpeg_ac_lum_bits[16] = {
    0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 0x7d
};
static const uint8_t a7r3_mjpeg_ac_lum_vals[162] = {
    0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12,
    0x21, 0x31, 0x41, 0x06, 0x13, 0x51, 0x61, 0x07,
    0x22, 0x71, 0x14, 0x32, 0x81, 0x91, 0xa1, 0x08,
    0x23, 0x42, 0xb1, 0xc1, 0x15, 0x52, 0xd1, 0xf0,
    0x24, 0x33, 0x62, 0x72, 0x82, 0x09, 0x0a, 0x16,
    0x17, 0x18, 0x19, 0x1a, 0x25, 0x26, 0x27, 0x28,
    0x29, 0x2a, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39,
    0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49,
    0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59,
    0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69,
    0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79,
    0x7a, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89,
    0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98,
    0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7,
    0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6,
    0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4, 0xc5,
    0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4,
    0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe1, 0xe2,
    0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea,
    0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8,
    0xf9, 0xfa
};

static const uint8_t a7r3_mjpeg_ac_chr_bits[16] = {
    0, 2, 1, 2, 4, 4, 3, 4, 7, 5, 4, 4, 0, 1, 2, 0x77
};
static const uint8_t a7r3_mjpeg_ac_chr_vals[162] = {
    0x00, 0x01, 0x02, 0x03, 0x11, 0x04, 0x05, 0x21,
    0x31, 0x06, 0x12, 0x41, 0x51, 0x07, 0x61, 0x71,
    0x13, 0x22, 0x32, 0x81, 0x08, 0x14, 0x42, 0x91,
    0xa1, 0xb1, 0xc1, 0x09, 0x23, 0x33, 0x52, 0xf0,
    0x15, 0x62, 0x72, 0xd1, 0x0a, 0x16, 0x24, 0x34,
    0xe1, 0x25, 0xf1, 0x17, 0x18, 0x19, 0x1a, 0x26,
    0x27, 0x28, 0x29, 0x2a, 0x35, 0x36, 0x37, 0x38,
    0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48,
    0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58,
    0x59, 0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68,
    0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78,
    0x79, 0x7a, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87,
    0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96,
    0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5,
    0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4,
    0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3,
    0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2,
    0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda,
    0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9,
    0xea, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8,
    0xf9, 0xfa
};

struct a7r3_mjpeg_huff_lut {
    uint16_t code[256];
    uint8_t  len[256];
};

struct a7r3_mjpeg_state {
    uint8_t *out;
    unsigned cap;
    unsigned pos;
    uint32_t bitbuf;
    unsigned bitcnt;
    uint8_t  lum_q[64];
    uint8_t  chr_q[64];
    uint32_t lum_recip[64];
    uint32_t chr_recip[64];
    struct a7r3_mjpeg_huff_lut dc_lum;
    struct a7r3_mjpeg_huff_lut ac_lum;
    struct a7r3_mjpeg_huff_lut dc_chr;
    struct a7r3_mjpeg_huff_lut ac_chr;
};

static void a7r3_mjpeg_build_huff(const uint8_t bits[16], const uint8_t *vals,
                                  struct a7r3_mjpeg_huff_lut *lut)
{
    unsigned i, j, k = 0u, code = 0u;
    for (i = 0u; i < 256u; i++) {
        lut->code[i] = 0u;
        lut->len[i] = 0u;
    }
    for (i = 0u; i < 16u; i++) {
        unsigned cnt = bits[i];
        for (j = 0u; j < cnt; j++) {
            uint8_t sym = vals[k++];
            lut->code[sym] = (uint16_t)code;
            lut->len[sym] = (uint8_t)(i + 1u);
            code++;
        }
        code <<= 1;
    }
}

static void a7r3_mjpeg_put_byte(struct a7r3_mjpeg_state *st, uint8_t b)
{
    if (st->pos < st->cap)
        st->out[st->pos++] = b;
}

static void a7r3_mjpeg_put_u16(struct a7r3_mjpeg_state *st, uint16_t v)
{
    a7r3_mjpeg_put_byte(st, (uint8_t)(v >> 8));
    a7r3_mjpeg_put_byte(st, (uint8_t)(v & 0xffu));
}

static void a7r3_mjpeg_put_bits(struct a7r3_mjpeg_state *st, unsigned bits, unsigned nbits)
{
    st->bitbuf = (st->bitbuf << nbits) | (bits & ((1u << nbits) - 1u));
    st->bitcnt += nbits;
    while (st->bitcnt >= 8u) {
        uint8_t b = (uint8_t)((st->bitbuf >> (st->bitcnt - 8u)) & 0xffu);
        a7r3_mjpeg_put_byte(st, b);
        if (b == 0xffu)
            a7r3_mjpeg_put_byte(st, 0x00u);
        st->bitcnt -= 8u;
    }
}

static void a7r3_mjpeg_flush_bits(struct a7r3_mjpeg_state *st)
{
    if (st->bitcnt > 0u) {
        unsigned pad = 8u - st->bitcnt;
        a7r3_mjpeg_put_bits(st, (1u << pad) - 1u, pad);
    }
}

static void a7r3_mjpeg_emit_dht(struct a7r3_mjpeg_state *st, uint8_t tc_th,
                                const uint8_t bits[16], const uint8_t *vals, unsigned nvals)
{
    unsigned i;
    a7r3_mjpeg_put_u16(st, 0xffc4u);
    a7r3_mjpeg_put_u16(st, (uint16_t)(2u + 1u + 16u + nvals));
    a7r3_mjpeg_put_byte(st, tc_th);
    for (i = 0u; i < 16u; i++)
        a7r3_mjpeg_put_byte(st, bits[i]);
    for (i = 0u; i < nvals; i++)
        a7r3_mjpeg_put_byte(st, vals[i]);
}

/* Pure-integer AAN 8x8 forward DCT (input centered in -128..127, pre-shifted << 2).
 * Output d[u*8+v] has scale 8 * (1 << 2) * aan[u] * aan[v] = 32 * aan[u] * aan[v]. */
static void a7r3_mjpeg_fdct_aan(int32_t d[64])
{
    int32_t tmp0, tmp1, tmp2, tmp3, tmp4, tmp5, tmp6, tmp7;
    int32_t tmp10, tmp11, tmp12, tmp13;
    int32_t z1, z2, z3, z4, z5, z11, z13;
    int32_t *p;
    unsigned i;

    /* Pass 1: rows (pre-shift << 2 so fractional bits stay accurate in int32) */
    for (i = 0u, p = d; i < 8u; i++, p += 8) {
        tmp0 = (p[0] + p[7]) << 2;
        tmp7 = (p[0] - p[7]) << 2;
        tmp1 = (p[1] + p[6]) << 2;
        tmp6 = (p[1] - p[6]) << 2;
        tmp2 = (p[2] + p[5]) << 2;
        tmp5 = (p[2] - p[5]) << 2;
        tmp3 = (p[3] + p[4]) << 2;
        tmp4 = (p[3] - p[4]) << 2;

        tmp10 = tmp0 + tmp3;
        tmp13 = tmp0 - tmp3;
        tmp11 = tmp1 + tmp2;
        tmp12 = tmp1 - tmp2;

        p[0] = tmp10 + tmp11;
        p[4] = tmp10 - tmp11;

        z1 = ((tmp12 + tmp13) * 181 + 128) >> 8; /* * 0.707106781 */
        p[2] = tmp13 + z1;
        p[6] = tmp13 - z1;

        tmp10 = tmp4 + tmp5;
        tmp11 = tmp5 + tmp6;
        tmp12 = tmp6 + tmp7;

        z5 = ((tmp10 - tmp12) * 98 + 128) >> 8;   /* * 0.382683433 */
        z2 = ((tmp10 * 139 + 128) >> 8) + z5;     /* * 0.541196100 */
        z4 = ((tmp12 * 334 + 128) >> 8) + z5;     /* * 1.306562965 */
        z3 = (tmp11 * 181 + 128) >> 8;            /* * 0.707106781 */

        z11 = tmp7 + z3;
        z13 = tmp7 - z3;

        p[5] = z13 + z2;
        p[3] = z13 - z2;
        p[1] = z11 + z4;
        p[7] = z11 - z4;
    }

    /* Pass 2: columns */
    for (i = 0u, p = d; i < 8u; i++, p++) {
        tmp0 = p[8 * 0] + p[8 * 7];
        tmp7 = p[8 * 0] - p[8 * 7];
        tmp1 = p[8 * 1] + p[8 * 6];
        tmp6 = p[8 * 1] - p[8 * 6];
        tmp2 = p[8 * 2] + p[8 * 5];
        tmp5 = p[8 * 2] - p[8 * 5];
        tmp3 = p[8 * 3] + p[8 * 4];
        tmp4 = p[8 * 3] - p[8 * 4];

        tmp10 = tmp0 + tmp3;
        tmp13 = tmp0 - tmp3;
        tmp11 = tmp1 + tmp2;
        tmp12 = tmp1 - tmp2;

        p[8 * 0] = tmp10 + tmp11;
        p[8 * 4] = tmp10 - tmp11;

        z1 = ((tmp12 + tmp13) * 181 + 128) >> 8;
        p[8 * 2] = tmp13 + z1;
        p[8 * 6] = tmp13 - z1;

        tmp10 = tmp4 + tmp5;
        tmp11 = tmp5 + tmp6;
        tmp12 = tmp6 + tmp7;

        z5 = ((tmp10 - tmp12) * 98 + 128) >> 8;
        z2 = ((tmp10 * 139 + 128) >> 8) + z5;
        z4 = ((tmp12 * 334 + 128) >> 8) + z5;
        z3 = (tmp11 * 181 + 128) >> 8;

        z11 = tmp7 + z3;
        z13 = tmp7 - z3;

        p[8 * 5] = z13 + z2;
        p[8 * 3] = z13 - z2;
        p[8 * 1] = z11 + z4;
        p[8 * 7] = z11 - z4;
    }
}

static unsigned a7r3_mjpeg_bitlen(unsigned v)
{
    unsigned n = 0u;
    while (v) {
        n++;
        v >>= 1;
    }
    return n;
}

static int a7r3_mjpeg_encode_du(struct a7r3_mjpeg_state *st, int32_t d[64],
                                const uint32_t recip[64],
                                const struct a7r3_mjpeg_huff_lut *dc_lut,
                                const struct a7r3_mjpeg_huff_lut *ac_lut,
                                int prev_dc)
{
    int32_t zz[64];
    int dc, diff, last_nz = 0, run = 0;
    unsigned k;

    a7r3_mjpeg_fdct_aan(d);
    for (k = 0u; k < 64u; k++) {
        unsigned src = a7r3_mjpeg_zz[k];
        int32_t v = d[src];
        uint32_t r = recip[src];
        int32_t q;
        if (v >= 0)
            q = (int32_t)(((uint64_t)(uint32_t)v * r + (1ULL << 23)) >> 24);
        else
            q = -(int32_t)(((uint64_t)(uint32_t)(-v) * r + (1ULL << 23)) >> 24);
        zz[k] = q;
        if (k > 0u && q != 0)
            last_nz = (int)k;
    }

    dc = zz[0];
    diff = dc - prev_dc;
    if (diff == 0) {
        a7r3_mjpeg_put_bits(st, dc_lut->code[0], dc_lut->len[0]);
    } else {
        unsigned mag = (unsigned)(diff < 0 ? -diff : diff);
        unsigned bits = (unsigned)(diff < 0 ? diff - 1 : diff);
        unsigned n = a7r3_mjpeg_bitlen(mag);
        a7r3_mjpeg_put_bits(st, dc_lut->code[n], dc_lut->len[n]);
        a7r3_mjpeg_put_bits(st, bits, n);
    }

    for (k = 1u; (int)k <= last_nz; k++) {
        int32_t v = zz[k];
        if (v == 0) {
            run++;
            if (run == 16) {
                a7r3_mjpeg_put_bits(st, ac_lut->code[0xf0], ac_lut->len[0xf0]);
                run = 0;
            }
        } else {
            unsigned mag = (unsigned)(v < 0 ? -v : v);
            unsigned bits = (unsigned)(v < 0 ? v - 1 : v);
            unsigned n = a7r3_mjpeg_bitlen(mag);
            uint8_t sym = (uint8_t)(((unsigned)run << 4) | n);
            a7r3_mjpeg_put_bits(st, ac_lut->code[sym], ac_lut->len[sym]);
            a7r3_mjpeg_put_bits(st, bits, n);
            run = 0;
        }
    }
    if (last_nz < 63)
        a7r3_mjpeg_put_bits(st, ac_lut->code[0x00], ac_lut->len[0x00]);
    return dc;
}

static uint32_t a7r3_mjpeg_udiv64_to_u32(uint64_t num, uint64_t den)
{
    uint64_t q = 0ULL;
    uint64_t bit = 1ULL;
    if (den == 0ULL)
        return 0u;
    while ((den & (1ULL << 63)) == 0ULL && (den << 1) <= num) {
        den <<= 1;
        bit <<= 1;
    }
    while (bit) {
        if (num >= den) {
            num -= den;
            q |= bit;
        }
        den >>= 1;
        bit >>= 1;
    }
    return (uint32_t)q;
}

static void a7r3_mjpeg_init_tables(struct a7r3_mjpeg_state *st)
{
    unsigned k;
    for (k = 0u; k < 64u; k++) {
        unsigned ql = ((unsigned)a7r3_mjpeg_std_lum_q[k] * 50u + 50u) / 100u;
        unsigned qc = ((unsigned)a7r3_mjpeg_std_chr_q[k] * 50u + 50u) / 100u;
        uint32_t dl, dc;
        uint64_t denom_l, denom_c;
        if (ql < 1u) ql = 1u; else if (ql > 255u) ql = 255u;
        if (qc < 1u) qc = 1u; else if (qc > 255u) qc = 255u;
        st->lum_q[k] = (uint8_t)ql;
        st->chr_q[k] = (uint8_t)qc;
        dl = (uint32_t)a7r3_mjpeg_aan_q10[k >> 3] * (uint32_t)a7r3_mjpeg_aan_q10[k & 7u];
        denom_l = (uint64_t)dl * (uint64_t)ql * 32ULL;
        st->lum_recip[k] = a7r3_mjpeg_udiv64_to_u32((1ULL << 44) + (denom_l >> 1), denom_l);
        dc = dl;
        denom_c = (uint64_t)dc * (uint64_t)qc * 32ULL;
        st->chr_recip[k] = a7r3_mjpeg_udiv64_to_u32((1ULL << 44) + (denom_c >> 1), denom_c);
    }
    a7r3_mjpeg_build_huff(a7r3_mjpeg_dc_lum_bits, a7r3_mjpeg_dc_lum_vals, &st->dc_lum);
    a7r3_mjpeg_build_huff(a7r3_mjpeg_ac_lum_bits, a7r3_mjpeg_ac_lum_vals, &st->ac_lum);
    a7r3_mjpeg_build_huff(a7r3_mjpeg_dc_chr_bits, a7r3_mjpeg_dc_chr_vals, &st->dc_chr);
    a7r3_mjpeg_build_huff(a7r3_mjpeg_ac_chr_bits, a7r3_mjpeg_ac_chr_vals, &st->ac_chr);
}

static unsigned a7r3_mjpeg_encode_uyvy320x212(const uint32_t *uyvy_words,
                                              uint8_t *out, unsigned out_cap)
{
    struct a7r3_mjpeg_state st;
    int32_t blk_y[4][64], blk_u[64], blk_v[64];
    int prev_y = 0, prev_u = 0, prev_v = 0;
    unsigned mcu_y, mcu_x, k;

    st.out = out;
    st.cap = out_cap;
    st.pos = 0u;
    st.bitbuf = 0u;
    st.bitcnt = 0u;
    a7r3_mjpeg_init_tables(&st);

    /* SOI + APP0 (JFIF) */
    a7r3_mjpeg_put_u16(&st, 0xffd8u);
    a7r3_mjpeg_put_u16(&st, 0xffe0u);
    a7r3_mjpeg_put_u16(&st, 16u);
    a7r3_mjpeg_put_byte(&st, 'J');
    a7r3_mjpeg_put_byte(&st, 'F');
    a7r3_mjpeg_put_byte(&st, 'I');
    a7r3_mjpeg_put_byte(&st, 'F');
    a7r3_mjpeg_put_byte(&st, 0u);
    a7r3_mjpeg_put_u16(&st, 0x0101u);
    a7r3_mjpeg_put_byte(&st, 0u);
    a7r3_mjpeg_put_u16(&st, 1u);
    a7r3_mjpeg_put_u16(&st, 1u);
    a7r3_mjpeg_put_u16(&st, 0u);

    /* DQT (lum id=0, chr id=1) */
    a7r3_mjpeg_put_u16(&st, 0xffdbu);
    a7r3_mjpeg_put_u16(&st, 67u);
    a7r3_mjpeg_put_byte(&st, 0u);
    for (k = 0u; k < 64u; k++)
        a7r3_mjpeg_put_byte(&st, st.lum_q[a7r3_mjpeg_zz[k]]);

    a7r3_mjpeg_put_u16(&st, 0xffdbu);
    a7r3_mjpeg_put_u16(&st, 67u);
    a7r3_mjpeg_put_byte(&st, 1u);
    for (k = 0u; k < 64u; k++)
        a7r3_mjpeg_put_byte(&st, st.chr_q[a7r3_mjpeg_zz[k]]);

    /* SOF0: 320x212, Y(2x2), Cb(1x1), Cr(1x1) */
    a7r3_mjpeg_put_u16(&st, 0xffc0u);
    a7r3_mjpeg_put_u16(&st, 17u);
    a7r3_mjpeg_put_byte(&st, 8u);
    a7r3_mjpeg_put_u16(&st, 212u);
    a7r3_mjpeg_put_u16(&st, 320u);
    a7r3_mjpeg_put_byte(&st, 3u);
    a7r3_mjpeg_put_byte(&st, 1u); a7r3_mjpeg_put_byte(&st, 0x22u); a7r3_mjpeg_put_byte(&st, 0u);
    a7r3_mjpeg_put_byte(&st, 2u); a7r3_mjpeg_put_byte(&st, 0x11u); a7r3_mjpeg_put_byte(&st, 1u);
    a7r3_mjpeg_put_byte(&st, 3u); a7r3_mjpeg_put_byte(&st, 0x11u); a7r3_mjpeg_put_byte(&st, 1u);

    /* DHT */
    a7r3_mjpeg_emit_dht(&st, 0x00u, a7r3_mjpeg_dc_lum_bits, a7r3_mjpeg_dc_lum_vals, 12u);
    a7r3_mjpeg_emit_dht(&st, 0x10u, a7r3_mjpeg_ac_lum_bits, a7r3_mjpeg_ac_lum_vals, 162u);
    a7r3_mjpeg_emit_dht(&st, 0x01u, a7r3_mjpeg_dc_chr_bits, a7r3_mjpeg_dc_chr_vals, 12u);
    a7r3_mjpeg_emit_dht(&st, 0x11u, a7r3_mjpeg_ac_chr_bits, a7r3_mjpeg_ac_chr_vals, 162u);

    /* SOS */
    a7r3_mjpeg_put_u16(&st, 0xffdau);
    a7r3_mjpeg_put_u16(&st, 12u);
    a7r3_mjpeg_put_byte(&st, 3u);
    a7r3_mjpeg_put_byte(&st, 1u); a7r3_mjpeg_put_byte(&st, 0x00u);
    a7r3_mjpeg_put_byte(&st, 2u); a7r3_mjpeg_put_byte(&st, 0x11u);
    a7r3_mjpeg_put_byte(&st, 3u); a7r3_mjpeg_put_byte(&st, 0x11u);
    a7r3_mjpeg_put_byte(&st, 0u); a7r3_mjpeg_put_byte(&st, 63u); a7r3_mjpeg_put_byte(&st, 0u);

    /* 20x14 MCUs (last MCU row repeats row 211 cleanly) */
    for (mcu_y = 0u; mcu_y < 14u; mcu_y++) {
        unsigned base_y = mcu_y * 16u;
        for (mcu_x = 0u; mcu_x < 20u; mcu_x++) {
            unsigned base_w = mcu_x * 8u; /* 16 px = 8 uint32 words */
            unsigned cy, cx;

            for (cy = 0u; cy < 8u; cy++) {
                unsigned sy0 = base_y + cy * 2u;
                unsigned sy1 = sy0 + 1u;
                const uint32_t *r0, *r1;
                unsigned by_blk = (cy >= 4u) ? 2u : 0u;
                unsigned dy0 = (cy & 3u) * 2u;
                unsigned dy1 = dy0 + 1u;

                if (sy0 >= 212u) sy0 = 211u;
                if (sy1 >= 212u) sy1 = 211u;
                r0 = uyvy_words + sy0 * 160u + base_w;
                r1 = uyvy_words + sy1 * 160u + base_w;

                for (cx = 0u; cx < 8u; cx++) {
                    uint32_t w0 = r0[cx];
                    uint32_t w1 = r1[cx];
                    unsigned bx_blk = (cx >= 4u) ? 1u : 0u;
                    unsigned dx = (cx & 3u) * 2u;
                    unsigned bidx = by_blk + bx_blk;
                    int u_avg, v_avg;

                    blk_y[bidx][dy0 * 8u + dx + 0u] = (int)((w0 >> 8) & 0xffu) - 128;
                    blk_y[bidx][dy0 * 8u + dx + 1u] = (int)((w0 >> 24) & 0xffu) - 128;
                    blk_y[bidx][dy1 * 8u + dx + 0u] = (int)((w1 >> 8) & 0xffu) - 128;
                    blk_y[bidx][dy1 * 8u + dx + 1u] = (int)((w1 >> 24) & 0xffu) - 128;

                    u_avg = (int)(((w0 & 0xffu) + (w1 & 0xffu) + 1u) >> 1) - 128;
                    v_avg = (int)((((w0 >> 16) & 0xffu) + ((w1 >> 16) & 0xffu) + 1u) >> 1) - 128;
                    blk_u[cy * 8u + cx] = u_avg;
                    blk_v[cy * 8u + cx] = v_avg;
                }
            }

            for (k = 0u; k < 4u; k++)
                prev_y = a7r3_mjpeg_encode_du(&st, blk_y[k], st.lum_recip, &st.dc_lum, &st.ac_lum, prev_y);
            prev_u = a7r3_mjpeg_encode_du(&st, blk_u, st.chr_recip, &st.dc_chr, &st.ac_chr, prev_u);
            prev_v = a7r3_mjpeg_encode_du(&st, blk_v, st.chr_recip, &st.dc_chr, &st.ac_chr, prev_v);
        }
    }

    a7r3_mjpeg_flush_bits(&st);
    a7r3_mjpeg_put_u16(&st, 0xffd9u);
    return st.pos;
}

#endif /* A7R3_MJPEG_H */
