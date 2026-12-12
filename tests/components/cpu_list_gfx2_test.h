/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_CPU_LIST_GFX2_TEST_H
#define CONS32_CPU_LIST_GFX2_TEST_H

#include "cpu_list_video_test.h"

/* Shared fixtures for GRAPHICS channels on a Graphics V2 machine. */

#define V2_BYTES UINT32_C(53095296)
#define QUEUE_CLAIM_WORD UINT32_C(264)
#define QUEUE_CLAIM_WORDS UINT32_C(6)

static inline void v2_bench(Bench *bench)
{
    video_list_bench(bench);
    free(bench->devices);
    bench->devices = calloc(V2_BYTES, 1);
    assert(bench->devices != NULL);
    assert(cons32_devices_configure(bench->devices, V2_BYTES, CONS32_GRAPHICS_V2, 65536, 16384,
                                    32768, 16777216) == V2_BYTES);
    cons32_devices_reset(bench->devices, CONS32_RAM_BYTES);
}

static inline void assert_v1_words_zero(const uint8_t *devices)
{
    for (uint32_t word = 0; word < CONS32_VIDEO_WORDS; word++) {
        bool kept = word == 0 || (word >= 13 && word <= 22) || word == 25 || word == 26 ||
                    (word >= 35 && word <= 40);
        assert(kept || le_read(devices + CONS32_V2_VIDEO_OFFSET + 4 * word) == 0);
    }
    const uint8_t *claim = devices + CONS32_V2_SEQ_DEVICE_OFFSET + 4 * QUEUE_CLAIM_WORD;
    for (uint32_t i = 0; i < 4 * QUEUE_CLAIM_WORDS; i++) {
        assert(claim[i] == 0);
    }
}

static inline void expect_range_error(Bench *bench, uint32_t address)
{
    video_list_wait(bench, 0, LIST_ERROR, 64);
    assert(video_list_channel(bench, 0)->error == LIST_RANGE);
    assert(video_list_channel(bench, 0)->error_address == address);
    assert(cons32_devices_valid(bench->devices) == 1);
}

static inline void start_copy_from(Bench *bench, uint32_t address, uint32_t count, uint32_t first)
{
    uint32_t words[] = {UINT32_C(0x30000000), 0, 0, 0};
    le_write(bench->ram + VIDEO_LIST_DESC, VIDEO_LIST_DATA);
    le_write(bench->ram + VIDEO_LIST_DESC + 4, address);
    le_write(bench->ram + VIDEO_LIST_DESC + 8, count);
    for (uint32_t i = 0; i < count; i++) {
        le_write(bench->ram + VIDEO_LIST_DATA + 4 * i, first + i);
    }
    video_list_program(bench, 0, words, 4,
                       (ListConfig){.desc_base = VIDEO_LIST_DESC,
                                    .desc_count = 1,
                                    .data_base = VIDEO_LIST_DATA,
                                    .data_bytes = 4 * count});
}

static inline void start_copy(Bench *bench, uint32_t address, uint32_t count)
{
    start_copy_from(bench, address, count, UINT32_C(0x11223344));
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
