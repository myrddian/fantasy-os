/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cpu_list_video_test.h"

#include "../../hardware/devices/video_blit.h"

static void start_copy(Bench *bench, uint32_t address, uint32_t count)
{
    uint32_t words[] = {UINT32_C(0x30000000), 0, 0, 0};
    le_write(bench->ram + VIDEO_LIST_DESC, VIDEO_LIST_DATA);
    le_write(bench->ram + VIDEO_LIST_DESC + 4, address);
    le_write(bench->ram + VIDEO_LIST_DESC + 8, count);
    for (uint32_t i = 0; i < count; i++) {
        le_write(bench->ram + VIDEO_LIST_DATA + 4 * i, UINT32_C(0x37aa3322));
    }
    video_list_program(bench, 0, words, 4,
                       (ListConfig){.desc_base = VIDEO_LIST_DESC,
                                    .desc_count = 1,
                                    .data_base = VIDEO_LIST_DATA,
                                    .data_bytes = 4 * count});
}

static void wait_for_first_word(Bench *bench)
{
    for (uint32_t i = 0; i < 64 && video_list_channel(bench, 0)->progress == 0; i++) {
        list_bench_step(bench, NULL);
    }
    assert(video_list_channel(bench, 0)->progress == 1);
}

static void draw_page_pin(void)
{
    Bench bench;
    video_list_bench(&bench);
    Cpu *cpu = bench.cpu;
    start_copy(&bench, CONS32_MMIO_BASE, 1);
    video_list_wait(&bench, 0, LIST_ERROR, 64);
    assert(video_list_channel(&bench, 0)->progress == 0);
    assert(le_read(bench.devices) == 0);

    video_list_blank_in(&bench, 2);
    assert(video_list_cpu_write(&bench, VIDEO_REG(0xa4), 1) == CONS32_BUS_READY);
    assert(video_list_cpu_write(&bench, VIDEO_REG(0xac), 1) == CONS32_BUS_READY);
    start_copy(&bench, CONS32_MMIO_BASE, 1);
    video_list_wait(&bench, 0, LIST_ERROR, 64);
    assert(video_list_channel(&bench, 0)->progress == 0);
    video_list_blank_in(&bench, 1);
    list_bench_step(&bench, NULL);
    assert(video_extension_read(bench.devices, VIDEO_BUFFER_FRONT) == 1);

    start_copy(&bench, CONS32_MMIO_BASE, 16);
    wait_for_first_word(&bench);
    assert(video_list_channel(&bench, 0)->draw_surface == VIDEO_SURFACE_640_PAGE0);
    assert(list_video_state_valid(&cpu->list, bench.devices));
    /* Block word 5,607 is channel 0's word 39, the acquired draw surface. Only contract 8. */
    snapshot_contract_9_refuses(&bench, 5607, VIDEO_SURFACE_640_PAGE0);
    assert(video_list_cpu_write(&bench, VIDEO_REG(0xac), 1) == BUS_REFUSAL(BUSY));
    assert(video_list_cpu_write(&bench, VIDEO_REG(0xa4), 0) == BUS_REFUSAL(BUSY));
    assert(video_list_cpu_write(&bench, VIDEO_REG(0x10), 1) == BUS_REFUSAL(BUSY));
    assert(video_list_cpu_write(&bench, VIDEO_REG(0xd4), CONS32_MMIO_BASE) == CONS32_BUS_READY);
    assert(video_list_cpu_write(&bench, VIDEO_REG(0xc4), VIDEO_BLIT_FILL) == BUS_REFUSAL(BUSY));
    assert(le_read(bench.devices + CONS32_RASTER_640_PAGE1_OFFSET) == 0);
    assert(le_read(bench.devices + CONS32_RASTER_640_PAGE0_OFFSET) == 0x37aa3322);
    video_list_wait(&bench, 0, LIST_DONE, 256);
    assert(video_list_channel(&bench, 0)->draw_surface == 0);
    assert(video_list_cpu_write(&bench, VIDEO_REG(0xac), 1) == CONS32_BUS_READY);
    bench_free(&bench);
}

static void glyph_and_copper_guards(void)
{
    Bench bench;
    video_list_bench(&bench);
    Cpu *cpu = bench.cpu;
    start_copy(&bench, CONS32_GLYPH_MAP_BASE, 16);
    wait_for_first_word(&bench);
    assert(list_video_glyph_claimed(&cpu->list));
    assert(list_video_state_valid(&cpu->list, bench.devices));
    assert(video_list_cpu_write(&bench, VIDEO_REG(0xf0), 1) == BUS_REFUSAL(BUSY));
    assert(video_list_cpu_write(&bench, VIDEO_REG(0x9c), 1) == BUS_REFUSAL(BUSY));
    video_list_wait(&bench, 0, LIST_DONE, 256);
    assert(!list_video_glyph_claimed(&cpu->list));
    assert(le_read(bench.devices + CONS32_GLYPH_MAP_OFFSET) == 0x37aa3322);

    assert(video_list_cpu_write(&bench, VIDEO_REG(0xf0), 1) == CONS32_BUS_READY);
    start_copy(&bench, CONS32_GLYPH_MAP_BASE, 1);
    video_list_wait(&bench, 0, LIST_ERROR, 64);
    assert(video_list_channel(&bench, 0)->progress == 0);
    assert(video_list_cpu_write(&bench, VIDEO_REG(0x9c), 1) == CONS32_BUS_READY);
    start_copy(&bench, CONS32_COPPER_BANK_BASE + 2 * CONS32_COPPER_BANK_BYTES, 1);
    video_list_wait(&bench, 0, LIST_ERROR, 64);
    assert(video_list_channel(&bench, 0)->progress == 0);
    start_copy(&bench, CONS32_COPPER_BANK_BASE + 3 * CONS32_COPPER_BANK_BYTES, 1);
    video_list_wait(&bench, 0, LIST_DONE, 64);
    assert(video_list_channel(&bench, 0)->progress == 1);
    bench_free(&bench);
}

void test_cpu_list_video_guards(void)
{
    draw_page_pin();
    glyph_and_copper_guards();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
