/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_BENCH_PRESENT_FRAME_H
#define CONS32_BENCH_PRESENT_FRAME_H

#include "cpu_test.h"

enum { STAGE_WORDS = 328, PALETTE_WORD = 72, COLORS = 256, DATA = 0x60000 };

void present_seed_scene(Bench *bench);
void present_prepare(Bench *bench, uint32_t frame, uint32_t words);
uint32_t present_verify_pixels(Bench *bench, uint8_t *pixels, uint32_t frame, uint32_t words,
                               uint32_t hash);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
