/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "../timing.h"

/* The caller holds IE off. Preserve a task's unfinished CLOCK_LO/CLOCK_HI pair. */
void clock_read(KEdge *edge)
{
    uint32_t saved = __builtin_rdctx(17);
    uint32_t lo = __builtin_rdctx(15);
    uint32_t hi = __builtin_rdctx(16);

    __builtin_wrctx(17, saved);
    edge->lo = lo;
    edge->hi = hi;
}

uint32_t TimeEdges(void)
{
    KEdge now;
    uint32_t enabled = __builtin_rdctx(7);

    __builtin_di();
    clock_read(&now);
    if (enabled != 0) {
        __builtin_ei();
    }
    return now.lo;
}

static bool word_output(const uint32_t *out)
{
    return ((uint32_t)out & 3u) == 0 && fs_check_buffer(out, sizeof *out) == 0;
}

int32_t TimeEdges64(uint32_t *hi, uint32_t *lo)
{
    KEdge now;
    uint32_t enabled;

    if (hi == lo || !word_output(hi) || !word_output(lo)) {
        return KERR_INVALID;
    }

    enabled = __builtin_rdctx(7);
    __builtin_di();
    clock_read(&now);
    *hi = now.hi;
    *lo = now.lo;
    if (enabled != 0) {
        __builtin_ei();
    }
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
