/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cpu_list_video_test.h"

/* GRAPHICS channels on a Graphics V2 machine keep only the peripherals v14 endpoints. */

#define V2_BYTES UINT32_C(53095296)
#define QUEUE_CLAIM_WORD UINT32_C(264)
#define QUEUE_CLAIM_WORDS UINT32_C(6)

static void v2_bench(Bench *bench)
{
    video_list_bench(bench);
    free(bench->devices);
    bench->devices = calloc(V2_BYTES, 1);
    assert(bench->devices != NULL);
    assert(cons32_devices_configure(bench->devices, V2_BYTES, CONS32_GRAPHICS_V2, 65536, 16384,
                                    32768, 16777216) == V2_BYTES);
    cons32_devices_reset(bench->devices, CONS32_RAM_BYTES);
}

static void assert_v1_words_zero(const uint8_t *devices)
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

static void expect_range_error(Bench *bench, uint32_t address)
{
    video_list_wait(bench, 0, LIST_ERROR, 64);
    assert(video_list_channel(bench, 0)->error == LIST_RANGE);
    assert(video_list_channel(bench, 0)->error_address == address);
    assert(cons32_devices_valid(bench->devices) == 1);
}

static void start_copy(Bench *bench, uint32_t address, uint32_t count)
{
    uint32_t words[] = {UINT32_C(0x30000000), 0, 0, 0};
    le_write(bench->ram + VIDEO_LIST_DESC, VIDEO_LIST_DATA);
    le_write(bench->ram + VIDEO_LIST_DESC + 4, address);
    le_write(bench->ram + VIDEO_LIST_DESC + 8, count);
    for (uint32_t i = 0; i < count; i++) {
        le_write(bench->ram + VIDEO_LIST_DATA + 4 * i, UINT32_C(0x11223344) + i);
    }
    video_list_program(bench, 0, words, 4,
                       (ListConfig){.desc_base = VIDEO_LIST_DESC,
                                    .desc_count = 1,
                                    .data_base = VIDEO_LIST_DATA,
                                    .data_bytes = 4 * count});
}

static void retired_moves_fail(void)
{
    const uint32_t targets[] = {VIDEO_REG(0x108), VIDEO_REG(0x004), VIDEO_REG(0x094)};
    for (uint32_t i = 0; i < sizeof targets / sizeof targets[0]; i++) {
        Bench bench;
        v2_bench(&bench);
        uint32_t words[] = {UINT32_C(0x10000000) | (targets[i] & 0x0fffffffu),
                            CONS32_BLIT_SCRATCH_BASE, 0, 0};
        video_list_program(&bench, 0, words, 4, (ListConfig){0});
        expect_range_error(&bench, targets[i]);
        assert_v1_words_zero(bench.devices);
        bench_free(&bench);
    }

    /* DISPLAY_COPPER stays a move target. */
    Bench bench;
    v2_bench(&bench);
    uint32_t words[] = {UINT32_C(0x10000000) | (VIDEO_REG(0x09c) & 0x0fffffffu), 2, 0, 0};
    video_list_program(&bench, 0, words, 4, (ListConfig){0});
    video_list_wait(&bench, 0, LIST_DONE, 64);
    assert(video_extension_read(bench.devices, VIDEO_DISPLAY_COPPER_SELECT) == 2);
    bench_free(&bench);
}

static void retired_copies_fail(void)
{
    const uint32_t targets[] = {CONS32_MMIO_BASE, CONS32_GFX_BASE, UINT32_C(0xf0200000),
                                UINT32_C(0xf0250000), UINT32_C(0xf0254000),
                                UINT32_C(0xf0260000), UINT32_C(0xf0264000),
                                UINT32_C(0xf0270000), CONS32_BLIT_SCRATCH_BASE};
    for (uint32_t i = 0; i < sizeof targets / sizeof targets[0]; i++) {
        Bench bench;
        v2_bench(&bench);
        start_copy(&bench, targets[i], 4);
        expect_range_error(&bench, targets[i]);
        assert(video_list_channel(&bench, 0)->progress == 0);
        assert(video_list_channel(&bench, 0)->draw_surface == 0);
        assert(le_read(bench.devices + CONS32_V2_BANK_SETS_OFFSET) == 0);
        assert(le_read(bench.devices + CONS32_V2_BANK_SETS_OFFSET + 4096) == 0);
        assert_v1_words_zero(bench.devices);
        bench_free(&bench);
    }
}

static void kept_copies_succeed(void)
{
    Bench bench;
    v2_bench(&bench);
    start_copy(&bench, CONS32_GLYPH_MAP_BASE, 4);
    video_list_wait(&bench, 0, LIST_DONE, 256);
    assert(le_read(bench.devices + CONS32_V2_GLYPH_MAP_OFFSET) == 0x11223344);
    assert(le_read(bench.devices + CONS32_V2_GLYPH_MAP_OFFSET + 12) == 0x11223347);

    start_copy(&bench, CONS32_COPPER_BANK_BASE + 2 * CONS32_COPPER_BANK_BYTES, 2);
    video_list_wait(&bench, 0, LIST_DONE, 256);
    assert(le_read(bench.devices + CONS32_V2_COPPER_BANK_OFFSET + 2 * CONS32_COPPER_BANK_BYTES) ==
           0x11223344);
    assert(cons32_devices_valid(bench.devices) == 1);
    bench_free(&bench);
}

static void scratch_claim_refused(void)
{
    Bench bench;
    v2_bench(&bench);
    uint32_t words[] = {0, 0};
    ListConfig config = {.list_base = LIST_WORD, .list_count = 1, .authority = LIST_GRAPHICS,
                         .graphics_base = CONS32_BLIT_SCRATCH_BASE, .graphics_bytes = 64};
    video_list_channel(&bench, 0)->config = config;
    le_write(bench.ram + LIST_WORD, words[0]);
    le_write(bench.ram + LIST_WORD + 4, words[1]);
    assert(video_list_cpu_write(&bench, VIDEO_CHANNEL_REG(0, 0x24), 1) == BUS_REFUSAL(VALUE));
    bench_free(&bench);
}

/* Restore validation takes the selection from the device array, not from the engine's cached
 * flag, which a restored CPU state has not set. */
static void restore_checks_selection(void)
{
    Bench bench;
    video_list_bench(&bench);
    uint8_t *v2 = calloc(V2_BYTES, 1);
    assert(v2 != NULL);
    assert(cons32_devices_configure(v2, V2_BYTES, CONS32_GRAPHICS_V2, 65536, 16384, 32768,
                                    16777216) == V2_BYTES);
    cons32_devices_reset(v2, CONS32_RAM_BYTES);
    assert(cons32_cpu_configure(bench.cpu, 9) == 1);
    assert(cons32_machine_state_valid(bench.cpu, v2, CONS32_RAM_BYTES) == 1);
    assert(cons32_cpu_configure(bench.cpu, 8) == 1);

    /* A V1 channel holding a scratch claim, waiting for a vertical blank. */
    uint32_t words[] = {UINT32_C(0x20000002), 0, 0, 0};
    video_list_program(&bench, 0, words, 4,
                       (ListConfig){.graphics_base = CONS32_BLIT_SCRATCH_BASE,
                                    .graphics_bytes = 64});
    video_list_wait(&bench, 0, LIST_WAITING, 64);
    Cpu *cpu = bench.cpu;
    assert(!cpu->list.graphics_v2);
    assert(cons32_machine_state_valid(cpu, bench.devices, CONS32_RAM_BYTES) == 1);
    assert(cons32_cpu_configure(cpu, 9) == 1);
    assert(cons32_machine_state_valid(cpu, v2, CONS32_RAM_BYTES) == 0);

    /* The same channel without the claim is valid on V2. */
    cpu->list.channels[0].config.graphics_base = 0;
    cpu->list.channels[0].config.graphics_bytes = 0;
    assert(cons32_machine_state_valid(cpu, v2, CONS32_RAM_BYTES) == 1);
    free(v2);
    bench_free(&bench);
}

void test_cpu_list_gfx2(void)
{
    restore_checks_selection();
    retired_moves_fail();
    retired_copies_fail();
    kept_copies_succeed();
    scratch_claim_refused();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
