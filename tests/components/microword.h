/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_TEST_MICROWORD_H
#define CONS32_TEST_MICROWORD_H

#include "components.h"

/* Test-only encoder for the format-v1 bit table. It does not validate. */
static inline uint64_t mw(Microinstruction i)
{
    uint32_t width_field = i.width ? i.width - 1u : 0u;
    return (uint64_t)i.seq << 60 | (uint64_t)i.cond << 57 | (uint64_t)i.target << 45 |
           (uint64_t)i.alu << 41 | (uint64_t)i.l << 39 | (uint64_t)i.a << 31 |
           (uint64_t)i.m << 26 | (uint64_t)i.dest_kind << 24 | (uint64_t)i.dest << 16 |
           (uint64_t)i.stack << 14 | (uint64_t)i.mem << 11 | (uint64_t)i.flags << 10 |
           (uint64_t)i.position << 5 | width_field;
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
