/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_SEQBENCH_AV_TRACE_H
#define CONS32_SEQBENCH_AV_TRACE_H

#include "cpu_test.h"

#if CONS32_ABI_VERSION >= 19
typedef struct {
    uint32_t grants[4];
    uint32_t pcm_words, stage_words, fifo_min, parked, extra_presentations;
} AvBusTrace;

void av_trace_edge(Bench *bench, AvBusTrace *trace, uint32_t stage_words);
void av_trace_report(const AvBusTrace *trace, uint32_t pcm_words, uint32_t stage_words);
#endif

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
