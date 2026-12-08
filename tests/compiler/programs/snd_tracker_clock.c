/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x600D
// with: ../../../system/libsnd/edges.c
// with: ../../../system/libsnd/tracker_clock.c
#include "../../../system/libsnd/schedule.h"

typedef struct TempoRun {
    uint32_t bpm;
    uint32_t count;
    SndEdge edge;
} TempoRun;

int main(void)
{
    /*
     * Independent integer and rational arithmetic agree on these ceilings. The epoch
     * crosses its low word twice, including on the first 127 BPM deadline.
     */
    static const TempoRun runs[] = {
        {127, 1, {0x0004be51u, 1}},  {127, 126, {0x02624a00u, 1}},   {125, 6, {0x027f9600u, 1}},
        {255, 19, {0x02ad1029u, 1}}, {32, 7, {0x033293d9u, 1}},      {193, 1234, {0x12710858u, 1}},
        {127, 2, {0x127aa4f9u, 1}},  {125, 13111, {0x0c8d32f9u, 2}},
    };
    SndTrackerClock clock;
    const SndEdge epoch = {0xfffff000u, 0};
    SndEdge edge;

    snd_tracker_start(&clock, &epoch);
    for (uint32_t tick = 0; tick < 6; tick++) {
        snd_tracker_advance(&clock, 125);
    }
    snd_tracker_deadline(&clock, &edge);
    if (edge.high != 1 || edge.low != 1915904u) {
        return 1;
    }

    snd_tracker_start(&clock, &epoch);
    snd_tracker_deadline(&clock, &edge);
    if (snd_edge_compare(&edge, &epoch) != 0) {
        return 2;
    }
    for (uint32_t run = 0; run < sizeof(runs) / sizeof(runs[0]); run++) {
        for (uint32_t tick = 0; tick < runs[run].count; tick++) {
            snd_tracker_advance(&clock, runs[run].bpm);
        }
        snd_tracker_deadline(&clock, &edge);
        if (snd_edge_compare(&edge, &runs[run].edge) != 0) {
            return 10 + run;
        }
    }
    return 0x600D;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
