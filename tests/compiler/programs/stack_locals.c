/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x32B1A261
// asm-seq: PICK 2 | PICK 2 | ADD | OVER | ADD | PUT 3 | DROP | DROP | RET
// asm-seq: ENTER 16 | DUP | LIT 1 | ADD | LIT 0 | STL -12
// asm-seq-not: OVER | PUT 2
// asm-seq-not: DUP | PUT 1
#include "check.h"

#include <stdarg.h>

/* Stack-resident locals (docs/adr/0034-stack-resident-locals.md): word locals that are only
 * read and written live on the data stack and are reached with PICK and PUT. Each function
 * here covers one shape the pass must keep exact; the wanted values come from host cc. */

typedef struct Pair {
    int a;
    int b;
} Pair;

static int calls;

/* Three parameters stay where the caller pushed them. */
static int sum3(int a, int b, int c)
{
    return a + b + c;
}

/* A loop with three induction variables, as memcpy's word loop. */
static unsigned copy_words(unsigned *dw, const unsigned *sw, unsigned n)
{
    unsigned total = 0;

    for (; n >= 4u; n -= 4u) {
        total += *sw;
        *dw++ = *sw++;
    }
    return total + n;
}

/* Nested blocks: an inner local shadows an outer one and both stay live. */
static int nested(int x)
{
    int y = x * 3;

    {
        int y2 = y + 1;
        int x = y2 * 2;

        {
            int z = x - y;

            y = z + y2;
        }
        x += y;
        y ^= x;
    }
    return y + x;
}

static int bump(int v)
{
    calls++;
    return v + 1;
}

/* Calls inside a loop, with locals live across them and as arguments. */
static int call_loop(int n)
{
    int i;
    int acc = 0;
    int last = -1;

    for (i = 0; i < n; i++) {
        last = bump(i) * bump(acc & 7);
        acc += last + sum3(i, acc, last);
    }
    return acc ^ last;
}

/* Early returns, break and continue leave the stack balanced at every exit. */
static int exits(int n)
{
    int i;
    int odd = 0;

    if (n < 0) {
        return -1;
    }
    for (i = 0;; i++) {
        if (i > n) {
            break;
        }
        if ((i & 1) == 0) {
            continue;
        }
        odd += i;
        if (odd > 1000) {
            return odd;
        }
    }
    while (n > 3) {
        n -= 3;
        if (n == 7) {
            return odd + 7000;
        }
    }
    return odd + n;
}

/* A dense switch is a jump table and a sparse one a compare chain, both inside a loop. */
static int switches(int n)
{
    int i;
    int acc = 0;

    for (i = 0; i < n; i++) {
        switch (i % 7) {
        case 0: acc += 1; break;
        case 1: acc += i; break;
        case 2: acc ^= i; break;
        case 3: continue;
        case 4: acc -= 2; break;
        case 5: acc *= 3; break;
        default: acc += 100; break;
        }
        switch (acc & 0x30) {
        case 0x10: acc += 5; break;
        case 0x30: return acc;
        default: break;
        }
    }
    return acc;
}

/* Recursion: every level keeps its own locals on the stack. */
static int fib(int n)
{
    int a;
    int b;

    if (n < 2) {
        return n;
    }
    a = fib(n - 1);
    b = fib(n - 2);
    return a + b;
}

static unsigned ackermann(unsigned m, unsigned n)
{
    if (m == 0) {
        return n + 1;
    }
    if (n == 0) {
        return ackermann(m - 1, 1);
    }
    return ackermann(m - 1, ackermann(m, n - 1));
}

/* More live locals than the pass keeps on the stack: the rest stay in the frame. */
static unsigned many(unsigned seed)
{
    unsigned a = seed, b = a * 3, c = b + 5, d = c ^ a, e = d - b, f = e * 7, g = f + c;
    unsigned h = g ^ e, i = h + a, j = i * 11, k = j - d, l = k + f, m = l ^ g, n = m + h;
    unsigned o = n * 13, p = o + i, q = p ^ j, r = q - k, s = r + l, t = s * 17;
    unsigned u;

    for (u = 0; u < 5; u++) {
        a += t; b ^= a; c += b; d -= c; e ^= d; f += e; g ^= f; h += g; i -= h; j ^= i;
        k += j; l ^= k; m += l; n -= m; o ^= n; p += o; q ^= p; r += q; s -= r; t ^= s;
    }
    return a + b + c + d + e + f + g + h + i + j + k + l + m + n + o + p + q + r + s + t;
}

static void set_through(int *p, int v)
{
    *p = v;
}

/* An address-taken local stays in the frame beside stack-resident ones. */
static int address_taken(int x)
{
    int kept = x + 1;
    int through = 0;
    int after = kept * 2;

    set_through(&through, kept + after);
    after += through;
    return kept + through + after;
}

/* A volatile local stays in the frame; a plain one beside it moves. */
static int with_volatile(int n)
{
    volatile int v = 0;
    int i;

    for (i = 0; i < n; i++) {
        v = v + i;
    }
    return v + i;
}

/* The first parameter is address-taken, so the others after it stay in the frame too. */
static int param_taken(int a, int b, int c)
{
    set_through(&a, a + b);
    return a * c + b;
}

/* A record parameter and a record result. */
static Pair swap_pair(Pair p, int k)
{
    Pair q;

    q.a = p.b + k;
    q.b = p.a - k;
    return q;
}

static int pick(int (*fn)(int), int v)
{
    int r = fn(v);

    return r + fn(r);
}

/* A variadic callee keeps its frame; its caller's locals do not. */
static int va_sum(int count, ...)
{
    va_list ap;
    int total = 0;

    va_start(ap, count);
    while (count-- > 0) {
        total += va_arg(ap, int);
    }
    va_end(ap);
    return total;
}

static int va_caller(int x)
{
    int y = x * 2;
    int z = y + 1;

    return va_sum(3, x, y, z) + va_sum(1, z);
}

/* Short circuits, the conditional operator and goto join at equal depths. */
static int joins(int a, int b)
{
    int r = 0;
    int k = a > b ? a - b : b - a;

    if (a && (b || k > 3)) {
        r = k;
    }
again:
    r += a < b ? 1 : 2;
    if (r < 10) {
        goto again;
    }
    do {
        r -= k;
    } while (r > 20);
    return r;
}

/* Deep temporaries over the locals: a wide call and a deep expression. */
static int wide(int a, int b, int c, int d, int e, int f, int g, int h)
{
    return a - b + c * d - e + f * g - h;
}

static int deep(int x)
{
    int y = x + 1;

    return wide(x, y, x * y, wide(y, x, 1, 2, 3, 4, 5, x), x + y, y - x, x ^ y, y) +
           (x * (y + (x * (y + (x * (y + (x * (y + 1))))))));
}

/* Returning the bottom parameter stores it over itself, which the peephole pass drops. */
static int first(int a, int b)
{
    return a;
}

/* A local written but never read, and an unused parameter. */
static int unused(int a, int b)
{
    int never;

    never = a * 5;
    return a + 1;
}

int main(void)
{
    static unsigned src[9] = {1, 2, 3, 4, 5, 6, 7, 8, 9};
    unsigned dst[9];
    Pair p = {3, 9};
    Pair q;

    check((unsigned)sum3(1, 20, 300), 0x141u);
    check(copy_words(dst, src, 30), 0x1Eu);
    check(dst[0] + dst[6] * 10, 0x47u);
    check((unsigned)nested(5), 0x65u);
    check((unsigned)call_loop(12), 0xA39Fu);
    check((unsigned)calls, 0x18u);
    check((unsigned)exits(-4), 0xFFFFFFFFu);
    check((unsigned)exits(9), 0x1Cu);
    check((unsigned)exits(10), 0x1B71u);
    check((unsigned)exits(200), 0x400u);
    check((unsigned)switches(40), 0xFFFFFFFEu);
    check((unsigned)switches(7), 0xFFFFFFFEu);
    check((unsigned)fib(15), 0x262u);
    check(ackermann(2, 3), 0x9u);
    check(many(7), 0xDFA5C99Bu);
    check((unsigned)address_taken(4), 0x2Du);
    check((unsigned)with_volatile(10), 0x37u);
    check((unsigned)param_taken(2, 3, 4), 0x17u);
    q = swap_pair(p, 1);
    check((unsigned)(q.a * 100 + q.b), 0x3EAu);
    check((unsigned)pick(&bump, 5), 0xDu);
    check((unsigned)va_caller(6), 0x2Cu);
    check((unsigned)joins(2, 9), 0x3u);
    check((unsigned)joins(9, 2), 0x4u);
    check((unsigned)joins(0, 4), 0x6u);
    check((unsigned)deep(3), 0x2F8u);
    check((unsigned)unused(4, 99), 0x5u);
    check((unsigned)first(77, 1), 0x4Du);
    return (int)check_result();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
