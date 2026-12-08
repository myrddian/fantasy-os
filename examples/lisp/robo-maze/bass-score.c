/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "bass-score.h"

/* Intervals above each bar's root. The rests let the kick speak on its own. */
typedef struct BassLine {
    uint8_t roots[4];
    int8_t steps[16];
    uint32_t wave, cutoff, break_order;
} BassLine;

static const BassLine lines[] = {
    {{38, 43, 45, 36},
     {-1, 0, 0, -1, -1, 7, 0, -1, -1, 0, 12, -1, -1, 0, 7, 10},
     SND_VOICE_PULSE,
     155,
     3},
    {{35, 43, 38, 45},
     {0, -1, -1, 7, -1, -1, 0, -1, -1, 0, -1, -1, 12, -1, 7, -1},
     SND_VOICE_SAW,
     93,
     2},
    {{40, 41, 40, 38},
     {-1, 0, 0, 12, -1, 0, 7, 0, -1, 0, -1, 12, -1, 7, 0, 0},
     SND_VOICE_SAW,
     176,
     4},
    {{30, 30, 30, 30},
     {-1, 0, 0, 12, -1, 0, 7, -1, -1, 0, 0, 12, -1, 7, -1, 0},
     SND_VOICE_SAW,
     128,
     3},
};

uint32_t rm_bass_wave(enum RmScore score)
{
    return lines[score].wave;
}

uint32_t rm_bass_cutoff(enum RmScore score, const BassHit *hit, uint32_t tick)
{
    uint32_t sweep = (hit->length - tick) * (30 + 2 * hit->accent + hit->phase * 8);
    return lines[score].cutoff + sweep;
}

bool rm_bass_note(enum RmScore score, uint32_t order, uint32_t row, BassHit *hit)
{
    const BassLine *line = &lines[score];
    uint32_t bar = row / 16, step = row % 16;
    int interval = line->steps[step];
    if (interval < 0 || order == line->break_order ||
        (order == 0 && bar < 2 && step != 2 && step != 9)) {
        return false;
    }
    hit->phase = (order * 4 + bar) % 8;
    if (hit->phase > 3) {
        hit->phase = 7 - hit->phase;
    }
    hit->note = line->roots[bar] + interval;
    hit->accent = step == 2 || step == 6 || step == 12 ? 12 : 0;
    hit->length = score == RM_GLASS ? 5 : 3 + (hit->accent != 0);
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
