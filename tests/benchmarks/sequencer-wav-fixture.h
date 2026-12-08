/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_WAV_BENCH_FIXTURE_H
#define CONS32_WAV_BENCH_FIXTURE_H

#include <stdint.h>

#define RESULT ((volatile uint32_t *)0x1100u)
enum {
    PHASE, ERROR_LINE, RING_BASE, RING_WORDS, PCM_CHANNEL, CHUNK_BYTES,
    DATA_OFFSET, DATA_BYTES, READ_ACTIVE, TRACE_BASE, TRACE_COUNT, PREFILL_WORDS,
    PUBLISHED_WORDS, FIRST_PUBLISH_EDGES, ELAPSED_EDGES, STAGING_BYTES,
    WORK_JOBS, WORK_MISSES, WORK_WORST_EDGES, WORK_HASH, RESULT_WORDS
};

int32_t wav_load_spawn(void);
void wav_load_release(void);
int32_t wav_load_join(int32_t worker);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
