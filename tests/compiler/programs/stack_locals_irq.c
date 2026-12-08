/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x7356F180
// Interrupts arriving mid-loop while the loop's locals live on the data stack (ADR 0034).
// Timer 0 raises IRQ source 0 every 2003 edges, so ticks land between arbitrary instructions of
// the loops below. The handler runs on the same data stack, above the interrupted locals and
// temporaries, and calls a recursion deep enough to push them out of the 64-entry buffer into
// RAM, from where they are filled again after IRET. Every result must equal host cc's, every
// churn must give its value, and enough ticks must arrive during the work.
//   result: the check hash, or 0xBAD when too few ticks arrived or a churn went wrong
#include <cons32.h>

#include "check.h"

/* The host cc results of the checks below, by round. */
static const unsigned walk_want[6] = {0x9C481CE0u, 0x512E2DCAu, 0xE9E3FB26u, 0xE6E63025u, 0x82B5C370u, 0x8E8A3D5Fu};
static const unsigned copy_want[6] = {0xC4F81080u, 0x80D1425Cu, 0x2E15007Cu, 0x2267F738u, 0xB32AD178u, 0x35B48314u};
static const unsigned target_want[6] = {0x333333A6u, 0x323232A4u, 0x313131A2u, 0x303030A4u, 0x2F2F2FA6u, 0x2E2E2EACu};
static const unsigned rounds_want[6] = {0xD2AB5620u, 0xF2C917CDu, 0xBB2F8361u, 0x3D61E9BBu, 0x476F3C41u, 0x4DB53967u};
static const unsigned churn_want[4] = {0x91960464u, 0xCB61282Fu, 0x7C44962Au, 0x719BEED5u};

static volatile int ticks;
static volatile int churn_errors;

__interrupt void tick(void);

/* Three words a level: 24 levels fill more than the buffer. */
static unsigned churn(unsigned depth, unsigned seed)
{
    unsigned here = seed * 3u + depth;
    unsigned below;

    if (depth == 0) {
        return here;
    }
    below = churn(depth - 1, here ^ 0x55u);
    return below + here;
}

static unsigned walk_sum(const unsigned char *p, const unsigned char *end, unsigned step)
{
    unsigned sum = 0;
    unsigned count = 0;

    while (p < end) {
        sum = sum * 33u + *p + count;
        count++;
        p += step;
    }
    return sum ^ count;
}

static unsigned copy_mix(unsigned *dw, const unsigned *sw, unsigned n)
{
    unsigned total = 0;
    unsigned k = 0;

    for (; n >= 4u; n -= 4u) {
        total = total * 7u + *sw + k;
        *dw++ = *sw++ ^ k;
        k += 3u;
    }
    return total;
}

static unsigned rounds(unsigned seed, unsigned n)
{
    unsigned a = seed, b = 1, c = 2, d = 3, e = 4, f = 5, g = 6, h = 7;
    unsigned i;

    for (i = 0; i < n; i++) {
        a += h ^ i;
        b ^= a + c;
        c += b * 3u;
        d -= c;
        e ^= d >> 3;
        f += e;
        g ^= f << 2;
        h += g;
    }
    return a + b + c + d + e + f + g + h;
}

int main(void)
{
    static unsigned char bytes[200];
    static unsigned source[64];
    static unsigned target[64];
    unsigned i;
    int during;

    for (i = 0; i < 200u; i++) {
        bytes[i] = (unsigned char)(i * 7u + 1u);
    }
    for (i = 0; i < 64u; i++) {
        source[i] = i * 0x01010101u;
    }
    __builtin_setivec(tick);
    *CONS32_TIMER_PERIOD(0) = 2003;
    *CONS32_IRQ_ENABLE = 1;
    __builtin_ei();
    for (i = 0; i < 6u; i++) {
        check(walk_sum(bytes, bytes + 200, 1u + i), walk_want[i]);
        check(copy_mix(target, source, 256u - 4u * i), copy_want[i]);
        check(target[1] + target[50 - i], target_want[i]);
        check(rounds(i, 40u + i), rounds_want[i]);
    }
    __builtin_di();
    *CONS32_IRQ_ENABLE = 0;
    *CONS32_TIMER_PERIOD(0) = 0;
    during = ticks;
    if (during < 20 || churn_errors != 0) {
        return 0xBAD;
    }
    return (int)check_result();
}

void __interrupt tick(void)
{
    *CONS32_IRQ_ACK = 1;
    ticks = ticks + 1;
    if (churn(24u, (unsigned)ticks & 3u) != churn_want[(unsigned)ticks & 3u]) {
        churn_errors = churn_errors + 1;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
