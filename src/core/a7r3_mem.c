/*
 * a7r3_mem.c - freestanding byte/word memory primitives.
 *
 * Why these exist: the LLVM backend that builds this module can satisfy a
 * memset/memmove reference from its bundled compiler-rt, whose ARM copies are
 * vectorised for the chosen CPU.  The camera's im.elf runs with the FPU/NEON
 * unit disabled and executes this code with SIGILL (the camera resets), so the
 * four symbols below are provided locally instead: plain integer loops that the
 * backend cannot turn back into library calls (volatile access defeats loop
 * idiom recognition).  Keep them small and obviously correct; they are on the
 * dispatch path.
 */

typedef unsigned int u32;
typedef unsigned char u8;

__attribute__((used)) void *memset(void *dst, int c, u32 n)
{
    volatile u8 *d = (volatile u8 *)dst;
    u8 v = (u8)c;

    while (n-- != 0u)
        *d++ = v;
    return dst;
}

__attribute__((used)) void *memcpy(void *dst, const void *src, u32 n)
{
    volatile u8 *d = (volatile u8 *)dst;
    const volatile u8 *s = (const volatile u8 *)src;

    while (n-- != 0u)
        *d++ = *s++;
    return dst;
}

__attribute__((used)) void *memmove(void *dst, const void *src, u32 n)
{
    volatile u8 *d = (volatile u8 *)dst;
    const volatile u8 *s = (const volatile u8 *)src;

    if (d == s || n == 0u)
        return dst;
    if (d < s) {
        while (n-- != 0u)
            *d++ = *s++;
    } else {
        d += n;
        s += n;
        while (n-- != 0u)
            *--d = *--s;
    }
    return dst;
}

__attribute__((used)) int memcmp(const void *a, const void *b, u32 n)
{
    const volatile u8 *p = (const volatile u8 *)a;
    const volatile u8 *q = (const volatile u8 *)b;

    while (n-- != 0u) {
        u8 x = *p++;
        u8 y = *q++;
        if (x != y)
            return (int)x - (int)y;
    }
    return 0;
}
