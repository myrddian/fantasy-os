/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "schedule.h"

#define TICK_NUMERATOR 40000000u
#define DEFAULT_BPM 125u

/* Divide remainder * 2^32 by a BPM in [32, 255] without a double-width integer. */
static uint32_t fraction_word(uint32_t remainder, uint32_t bpm, uint32_t *residue)
{
    uint32_t quotient = 0;

    if (remainder != 0) {
        for (uint32_t bit = 0; bit < 32; bit++) {
            quotient <<= 1;
            remainder <<= 1;
            if (remainder >= bpm) {
                remainder -= bpm;
                quotient |= 1;
            }
        }
    }
    *residue = remainder;
    return quotient;
}

void snd_tracker_start(SndTrackerClock *clock, const SndEdge *origin)
{
    clock->origin = *origin;
    clock->whole.low = 0;
    clock->whole.high = 0;
    clock->fraction = 0;
    clock->remainder = 0;
    clock->bpm = DEFAULT_BPM;
}

void snd_tracker_advance(SndTrackerClock *clock, uint32_t bpm)
{
    if (clock->bpm != bpm) {
        uint32_t residue;
        uint32_t fraction = fraction_word(clock->remainder, clock->bpm, &residue);

        clock->fraction += fraction;
        snd_edge_add_word(&clock->whole, clock->fraction < fraction);
        clock->remainder = 0;
        clock->bpm = bpm;
    }
    snd_edge_add_word(&clock->whole, TICK_NUMERATOR / bpm);
    clock->remainder += TICK_NUMERATOR % bpm;
    if (clock->remainder >= bpm) {
        clock->remainder -= bpm;
        snd_edge_add_word(&clock->whole, 1);
    }
}

void snd_tracker_deadline(const SndTrackerClock *clock, SndEdge *out)
{
    uint32_t residue;
    uint32_t fraction = fraction_word(clock->remainder, clock->bpm, &residue);
    uint32_t combined = clock->fraction + fraction;

    snd_edge_add(&clock->origin, &clock->whole, out);
    snd_edge_add_word(out, (combined < fraction) + (combined != 0 || residue != 0));
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
