/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_GFX2_RANDOM_TEST_H
#define CONS32_GFX2_RANDOM_TEST_H

#include <stdint.h>

/* The fixed-seed generator of the affine suites: a 32-bit xorshift. A suite sets seed, which is
 * never zero, before it draws. */

static uint32_t seed;

static inline uint32_t next_random(void)
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed;
}

/* A random word sign-extended from 32 - shift bits, so small magnitudes occur too. */
static inline uint32_t random_signed(uint32_t shift)
{
    uint32_t value = next_random() >> shift;
    uint32_t sign = UINT32_C(0x80000000) >> shift;
    return (value ^ sign) - sign;
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
