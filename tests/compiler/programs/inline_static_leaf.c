/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x600D
// cc: --inline-static-leaves

static volatile unsigned next = 300;

static unsigned sample(void)
{
    return ++next;
}

static unsigned bucket(unsigned char value)
{
    return (value >> 4) ^ 3u;
}

static unsigned stack_key(unsigned value)
{
    return 12u + value;
}

static unsigned twice(unsigned value)
{
    return value + value;
}

static unsigned sum(unsigned value)
{
    return value == 0 ? 0u : value + sum(value - 1u);
}

static unsigned expected_per_bucket(void)
{
    return 16u;
}

int main(void)
{
    unsigned (*volatile indirect)(unsigned char) = bucket;
    unsigned histogram[16] = {0};
    unsigned stack = __builtin_rdctx(0);
    unsigned i;

    for (i = 0; i < 256u; i++) {
        unsigned slot = bucket(sample());

        if (slot >= 16u) {
            return 1;
        }
        histogram[slot]++;
    }
    for (i = 0; i < 16u; i++) {
        if (histogram[i] != expected_per_bucket()) {
            return 2;
        }
    }
    if (next != 556u || indirect(0xbeu) != 8u || stack_key(__builtin_rdctx(0)) != stack + 12u ||
        twice(sample()) != 1114u || next != 557u || sum(5u) != 15u) {
        return 3;
    }
    return 0x600D;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
