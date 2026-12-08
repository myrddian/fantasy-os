/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

#include <string.h>

/* The kernel's memset, memcpy and memmove (G1-R8), which take the block path for long RAM ranges:
 * every byte count, head and tail alignment and overlap gives the bytes a byte loop gives, and
 * no byte outside the range changes. The lengths straddle the block path's crossover points. */

#define BUFFER 640
#define GUARD 0xE7

static const uint32_t LENGTHS[] = {0, 1, 3, 4, 7, 23, 24, 39, 40, 41, 64, 129, 515};
#define LENGTH_COUNT (sizeof LENGTHS / sizeof LENGTHS[0])

static uint8_t source[BUFFER];
static uint8_t target[BUFFER];
static uint8_t expect[BUFFER];

static void pattern(uint8_t *bytes, uint8_t seed)
{
    uint32_t i;

    for (i = 0; i < BUFFER; i++) {
        bytes[i] = (uint8_t)(i * 7u + seed);
    }
}

static bool fills(void)
{
    uint32_t i;
    uint32_t at;

    for (i = 0; i < LENGTH_COUNT; i++) {
        for (at = 0; at < 4u; at++) {
            uint32_t n = LENGTHS[i];
            uint32_t k;

            memset(target, GUARD, BUFFER);
            CHECK(memset(target + at, 0x1A5, n) == target + at);
            for (k = 0; k < BUFFER; k++) {
                CHECK(target[k] == (k >= at && k < at + n ? 0xA5 : GUARD));
            }
        }
    }
    return true;
}

static bool copies(void)
{
    uint32_t i;
    uint32_t from;
    uint32_t to;

    pattern(source, 3);
    for (i = 0; i < LENGTH_COUNT; i++) {
        for (from = 0; from < 4u; from++) {
            for (to = 0; to < 4u; to++) {
                uint32_t n = LENGTHS[i];
                uint32_t k;

                memset(target, GUARD, BUFFER);
                CHECK(memcpy(target + to, source + from, n) == target + to);
                for (k = 0; k < BUFFER; k++) {
                    CHECK(target[k] == (k >= to && k < to + n ? source[k - to + from] : GUARD));
                }
            }
        }
    }
    return true;
}

/* memmove within one buffer, the destination below and above the source by 1 to 9 bytes. */
static bool moves(void)
{
    uint32_t i;
    uint32_t shift;

    for (i = 0; i < LENGTH_COUNT; i++) {
        for (shift = 0; shift < 18u; shift++) {
            uint32_t n = LENGTHS[i];
            uint32_t from = shift < 9u ? 20u : 20u + shift - 8u;
            uint32_t to = shift < 9u ? 20u + shift + 1u : 20u;
            uint32_t k;

            pattern(target, (uint8_t)shift);
            pattern(expect, (uint8_t)shift);
            for (k = 0; k < n; k++) {
                expect[to + k] = target[from + k];
            }
            CHECK(memmove(target + to, target + from, n) == target + to);
            CHECK(memcmp(target, expect, BUFFER) == 0);
        }
    }
    return true;
}

bool test_kernel_memory_block(void)
{
    return fills() && copies() && moves();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
