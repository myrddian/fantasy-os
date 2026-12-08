/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef ROBO_MAZE_BASS_SCORE_H
#define ROBO_MAZE_BASS_SCORE_H

#include "bass.h"
#include <cons32_snd.h>
#include <stdbool.h>

typedef struct BassHit {
    uint32_t note, accent, phase, length;
} BassHit;

bool rm_bass_note(enum RmScore score, uint32_t order, uint32_t row, BassHit *hit);
uint32_t rm_bass_wave(enum RmScore score);
uint32_t rm_bass_cutoff(enum RmScore score, const BassHit *hit, uint32_t tick);
void rm_bass_seq_begin(void);
void rm_bass_seq_close(void);
bool rm_bass_seq_tick(enum RmScore score, const SndModPosition *p);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
