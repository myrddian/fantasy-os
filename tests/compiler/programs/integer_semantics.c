/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x1FDAF901
// Integer semantics on CONS-32: char is 8-bit signed, short 16, int, long and pointers 32, two's
// complement. Each check's expected value is derived by hand in the comment beside it, from C99
// 6.3 (conversions, integer promotions, usual arithmetic conversions) and 6.5 (operators).
// Conversions to a narrower signed type are implementation-defined; CONS-32 reduces modulo
// 2^width. INT_MIN / -1 is undefined in C99; native-v2 defines DIV as INT_MIN and MOD as 0.
// Values pass through id() so that no check can be decided at compile time.
// There are 113 checks, all matching: (31^113 - 1) / 30 mod 2^32 = 0x1FDAF901 (check.h).
#include "check.h"

#include <limits.h>

static signed char g_sc;
static unsigned char g_uc;
static short g_s;
static unsigned short g_us;

static int id(int x)
{
    return x;
}

static unsigned uid(unsigned x)
{
    return x;
}

/* Truncation on store, sign or zero extension on load, through frame slots and globals. */
static void narrow_stores(void)
{
    char c = (char)id(0x1FF);
    unsigned char uc = (unsigned char)id(0x1FF);
    signed char sc = (signed char)id(128);
    short s = (short)id(0x18000);
    unsigned short us = (unsigned short)id(-1);

    check(c, -1);       /* 0x1FF -> byte FF -> -1 */
    check(uc, 255);     /* byte FF, zero extended */
    check(sc, -128);    /* 0x80 */
    check(s, -32768);   /* 0x18000 -> 0x8000 */
    check(us, 65535);   /* 0xFFFF */
    g_sc = (signed char)id(200);
    g_uc = (unsigned char)id(-56);
    g_s = (short)id(-2);
    g_us = (unsigned short)id(-2);
    check(g_sc, -56);   /* 200 - 256 */
    check(g_uc, 200);   /* -56 + 256 */
    check(g_s, -2);
    check(g_us, 65534); /* -2 + 65536 */
}

/* One word viewed as bytes and halfwords: little-endian, each view extended by its own type. */
static void byte_views(void)
{
    union {
        unsigned w;
        unsigned short h[2];
        short sh[2];
        signed char b[4];
        unsigned char ub[4];
    } u;

    u.w = uid(0x80FF7F01u);
    check(u.b[0], 1);
    check(u.b[1], 127);
    check(u.b[2], -1);       /* FF */
    check(u.b[3], -128);     /* 80 */
    check(u.ub[2], 255);
    check(u.ub[3], 128);
    check(u.h[0], 0x7F01);
    check(u.h[1], 0x80FF);
    check(u.sh[0], 32513);   /* 0x7F01 */
    check(u.sh[1], -32513);  /* 0x80FF - 0x10000 */
    u.b[1] = (signed char)id(-2);
    check(u.w, 0x80FFFE01u); /* byte 1 becomes FE, the rest unchanged */
    u.h[1] = (unsigned short)id(0x1234);
    check(u.w, 0x1234FE01u);
    u.ub[0] = (unsigned char)id(0xAB);
    check(u.sh[0], -341);    /* 0xFEAB - 0x10000 */
}

/* Narrow operands promote to int before arithmetic; results narrow again only on store. */
static void promotions(void)
{
    unsigned char uc = (unsigned char)id(200);
    signed char sc = (signed char)id(-56);
    unsigned short us = (unsigned short)id(65535);
    short s = (short)id(-1);
    unsigned u = uid(1u);
    int m1 = id(-1);
    int m3 = id(-3);

    check(uc + uc, 400);     /* int, no 8-bit wrap */
    check(sc + uc, 144);     /* -56 + 200 */
    check(sc < uc, 1);       /* both int: -56 < 200 */
    check(us + 1, 65536);
    check(us > m1, 1);       /* us promotes to int 65535 */
    check(s < u, 0);         /* -1 becomes 0xFFFFFFFF against unsigned */
    check(m1 < u, 0);
    check(~uc, -201);        /* ~0x000000C8 = 0xFFFFFF37 */
    check(-uc, -200);
    check((unsigned char)~uc, 55);
    check(us / m1, -65535);  /* int division: us is not unsigned after promotion */
    check(uc / m3, -66);     /* 200 / -3 truncates toward zero */
    check(uc % m3, 2);       /* 200 - (-66)(-3) */
    check(sc / 2, -28);
    check(sc % id(5), -1);   /* -56 = -11 * 5 - 1 */
    check(sizeof(uc + uc), 4);
    check(sizeof(+sc), 4);
    check(sizeof(us), 2);
}

/* Compound assignment converts the result back to the narrow type. */
static void narrow_update(void)
{
    unsigned char uc = (unsigned char)id(250);
    signed char sc = (signed char)id(127);
    short s = (short)id(32767);
    unsigned short us = (unsigned short)id(0);
    _Bool b = id(256);

    uc += 10;
    check(uc, 4);       /* 260 - 256 */
    sc++;
    check(sc, -128);    /* 128 - 256 */
    s += 1;
    check(s, -32768);
    us--;
    check(us, 65535);
    check(b, 1);        /* any nonzero value converts to 1, not to its low byte */
    b = id(2);
    b++;
    check(b, 1);
    b--;
    check(b, 0);
    uc = (unsigned char)id(3);
    uc -= 5;
    check(uc, 254);
    uc *= 3;
    check(uc, 250);     /* 762 - 512 */
    sc = (signed char)id(-100);
    sc -= 100;
    check(sc, 56);      /* -200 + 256 */
    us = (unsigned short)id(40000);
    us <<= 1;
    check(us, 14464);   /* 80000 - 65536 */
    s = (short)id(-20000);
    s >>= 3;
    check(s, -2500);
}

static void unsigned_ops(void)
{
    unsigned u = uid(0x80000000u);
    unsigned v = uid(0xFFFFFFF9u);
    int i = id(-7);
    int s = (int)u;

    check(u > 1u, 1);
    check(s > 1, 0);         /* the same bits as int are INT_MIN */
    check(u / 3u, 0x2AAAAAAAu);
    check(u % 3u, 2);        /* 3 * 0x2AAAAAAA = 0x7FFFFFFE */
    check(v / 2u, 0x7FFFFFFCu);
    check(v % 2u, 1);
    check(i / 2, -3);
    check(i % 2, -1);
    check(i / -2, 3);
    check(i % -2, -1);
    check(id(7) % -2, 1);
    check(i / 2u, 0x7FFFFFFCu); /* i converts to 0xFFFFFFF9 */
    check(v >= 0xFFFFFFF9u, 1);
    check(v <= 0xFFFFFFF8u, 0);
    check(v > u, 1);
    check(i > s, 1);
}

static void fixed_shifts(void)
{
    unsigned x = uid(0x80000001u);
    int sx = (int)x;
    int k1 = id(1);
    int k4 = id(4);
    int k16 = id(16);
    int k31 = id(31);
    unsigned char uc = (unsigned char)id(0x81);
    signed char sc = (signed char)id(0x81);
    unsigned short us = (unsigned short)id(0x8000);

    check(x << id(0), 0x80000001u);
    check(x >> id(0), 0x80000001u);
    check(sx >> id(0), 0x80000001u);
    check(x << k1, 2);
    check(x >> k1, 0x40000000u);
    check(sx >> k1, 0xC0000000u);
    check(x << k4, 0x10);
    check(x >> k4, 0x08000000u);
    check(sx >> k4, 0xF8000000u);
    check(x << k16, 0x10000u);
    check(x >> k16, 0x8000u);
    check(sx >> k16, 0xFFFF8000u);
    check(x << k31, 0x80000000u);
    check(x >> k31, 1);
    check(sx >> k31, 0xFFFFFFFFu);
    check(uc << 1, 0x102);   /* promoted before the shift */
    check(sc >> 1, -64);     /* -127 >> 1, arithmetic */
    check((unsigned)sc >> 28, 0xF);
    check(us << 15, 0x40000000);
    check(us >> 15, 1);
    check(id(-16) >> 2u, -4); /* the type is the left operand's: int, so arithmetic */
    check(uid(16u) >> id(2), 4);
}

/* Every count 0..31, against values built without shifts. */
static void all_shifts(void)
{
    unsigned p = 1;
    int q = INT_MIN;
    int bad = 0;
    int k;

    for (k = 0; k < 32; k++) {
        bad += (1u << k) != p;
        bad += (0x80000000u >> k) != 0u - (unsigned)q;
        bad += (INT_MIN >> k) != q;
        p += p;
        q /= 2; /* exact while q is even: -2^(30-k), then -1 / 2 = 0 after the last pass */
    }
    check(bad, 0);
    check(p, 0);  /* doubled 32 times wraps to 0 */
    check(k, 32);
}

static void wraparound(void)
{
    unsigned m = uid(0xFFFFFFFFu);
    unsigned h = uid(0x10000u);
    int i = id(INT_MIN);
    int j = id(-1);

    check(m + 1u, 0);
    check(uid(0) - 1u, 0xFFFFFFFFu);
    check(h * h, 0);
    check(uid(0x10001u) * uid(0x10001u), 0x20001u); /* 2^32 + 2^17 + 1 */
    check((int)(uid(0x7FFFFFFFu) + 1u), 0x80000000u);
    check(-uid(5u), 0xFFFFFFFBu);
    check(id(-46340) * id(46340), -2147395600);   /* in range: 46340^2 = 2147395600 */
    check(i / j, 0x80000000u);                    /* native-v2: INT_MIN DIV -1 */
    check(i % j, 0);
    check(0x80000000u / m, 0);
    check(0x80000000u % m, 0x80000000u);
}

static void limits(void)
{
    check(INT_MIN, 0x80000000u);
    check(INT_MAX, 0x7FFFFFFFu);
    check(CHAR_MIN, -128);
    check(UCHAR_MAX, 255);
    check(SHRT_MIN, -32768);
    check(USHRT_MAX, 65535);
    check(sizeof(long) + sizeof(short) * 10 + sizeof(char) * 100, 124);
    check(sizeof(int *), 4);
    check(-1 < 0u, 0);   /* the constant converts too */
}

int main(void)
{
    narrow_stores();
    byte_views();
    promotions();
    narrow_update();
    unsigned_ops();
    fixed_shifts();
    all_shifts();
    wraparound();
    limits();
    return (int)check_result();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
