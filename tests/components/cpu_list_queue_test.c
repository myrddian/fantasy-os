/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cpu_list_video_test.h"

#include "../../hardware/devices/video_list_queue.h"

#define SCRATCH CONS32_BLIT_SCRATCH_BASE
#define KICK UINT32_C(0x1005c108)

static void descriptor(Bench *bench, uint32_t target, uint32_t size, uint32_t stride, uint32_t xy,
                       uint32_t next)
{
    uint32_t words[] = {0, target, 0, xy, 0, stride, size, 0x5a, 0, 0, 2, next};
    for (uint32_t i = 0; i < sizeof(words) / sizeof(*words); i++) {
        le_write(bench->devices + CONS32_BLIT_SCRATCH_OFFSET + 4 * i, words[i]);
    }
}

static void start_queue(Bench *bench, uint32_t first, uint32_t bytes)
{
    uint32_t words[] = {KICK, first, 0, 0};
    video_list_program(bench, 0, words, 4,
                       (ListConfig){.graphics_base = SCRATCH, .graphics_bytes = bytes});
}

static void buffer_640(Bench *bench)
{
    video_list_blank_in(bench, 2);
    assert(video_list_cpu_write(bench, VIDEO_REG(0xa4), 1) == CONS32_BUS_READY);
    assert(video_extension_read(bench->devices, VIDEO_BUFFER_ACTIVE) == 1);
}

static void queue_at_blank(void)
{
    Bench bench;
    video_list_bench(&bench);
    Cpu *cpu = bench.cpu;
    buffer_640(&bench);
    descriptor(&bench, CONS32_MMIO_BASE, UINT32_C(0x00010001), 0, 0, 0);
    assert(video_list_cpu_write(&bench, VIDEO_REG(0x10c), 1) == CONS32_BUS_READY);
    assert(video_list_cpu_write(&bench, VIDEO_REG(0xac), 1) == CONS32_BUS_READY);
    start_queue(&bench, SCRATCH, 64);
    video_list_wait(&bench, 0, LIST_DRAINING, 64);
    assert(video_read(bench.devices, VIDEO_BLIT_QUEUE_STATUS) == 3);
    assert(video_list_queue_owner(bench.devices).channel == 1);
    assert(list_video_state_valid(&cpu->list, bench.devices));
    assert(video_list_cpu_write(&bench, SCRATCH + 28, 0xaa) == BUS_REFUSAL(BUSY));
    assert(video_list_cpu_write(&bench, VIDEO_REG(0x108), SCRATCH) == BUS_REFUSAL(BUSY));
    assert(video_read(bench.devices, VIDEO_BLIT_QUEUE_STATUS) == 3);

    video_list_blank_in(&bench, 1);
    list_bench_step(&bench, NULL);
    assert(video_read(bench.devices, VIDEO_BLIT_QUEUE_STATUS) == 1);
    assert(video_read(bench.devices, VIDEO_BLIT_QUEUE_FETCH) == 1);
    assert(video_extension_read(bench.devices, VIDEO_BUFFER_FRONT) == 1);
    video_list_wait(&bench, 0, LIST_DONE, 128);
    assert(video_read(bench.devices, VIDEO_BLIT_QUEUE_STATUS) == 0x10000);
    assert(bench.devices[CONS32_RASTER_640_PAGE0_OFFSET] == 0x5a);
    assert(bench.devices[CONS32_RASTER_640_PAGE1_OFFSET] == 0);
    assert(!video_list_queue_claimed(bench.devices));
    assert(video_list_cpu_write(&bench, SCRATCH + 28, 0xaa) == CONS32_BUS_READY);
    bench_free(&bench);
}

static void queue_cancel_or_reset(bool reset)
{
    Bench bench;
    video_list_bench(&bench);
    Cpu *cpu = bench.cpu;
    buffer_640(&bench);
    descriptor(&bench, CONS32_MMIO_BASE, UINT32_C(0x00100020), 0, 0, SCRATCH + 48);
    start_queue(&bench, SCRATCH, 96);
    video_list_wait(&bench, 0, LIST_DRAINING, 64);
    for (uint32_t i = 0; i < 48 && video_extension_read(bench.devices, VIDEO_BLIT_REMAINING) == 0;
         i++) {
        list_bench_step(&bench, NULL);
    }
    assert(video_extension_read(bench.devices, VIDEO_BLIT_REMAINING) > 100);
    if (reset) {
        list_video_reset(bench.devices);
        memset(&cpu->list, 0, sizeof(cpu->list));
        assert(video_list_queue_owner(bench.devices).channel == 0);
        assert(video_list_read(bench.devices, VIDEO_LIST_QUEUE_ORPHAN) == 1);
    } else {
        assert(video_list_cpu_write(&bench, VIDEO_CHANNEL_REG(0, 0x24), 2) == CONS32_BUS_READY);
        assert(video_list_channel(&bench, 0)->state == LIST_DRAINING);
        assert(video_list_channel(&bench, 0)->events == 0);
    }
    assert(list_video_state_valid(&cpu->list, bench.devices));
    assert(video_read(bench.devices, VIDEO_BLIT_QUEUE_STATUS) == 5);
    list_snapshot_replay(&bench, 1);
    assert(video_list_cpu_write(&bench, SCRATCH + 48, 0xaabbccdd) == BUS_REFUSAL(BUSY));
    for (uint32_t i = 0; i < 1024 && video_list_queue_claimed(bench.devices); i++) {
        list_bench_step(&bench, NULL);
    }
    assert(!video_list_queue_claimed(bench.devices));
    assert(video_read(bench.devices, VIDEO_BLIT_QUEUE_STATUS) == 0x10000);
    assert(video_list_channel(&bench, 0)->events == (reset ? 0 : LIST_EVENT_CANCELLED));
    assert(video_list_cpu_write(&bench, SCRATCH + 48, 0xaabbccdd) == CONS32_BUS_READY);
    bench_free(&bench);
}

static void queue_bad_operands(void)
{
    Bench bench;
    video_list_bench(&bench);
    buffer_640(&bench);
    descriptor(&bench, CONS32_MMIO_BASE, UINT32_C(0x00010001), 0, 0, SCRATCH + 48);
    start_queue(&bench, SCRATCH, 48);
    video_list_wait(&bench, 0, LIST_ERROR, 96);
    assert(video_list_channel(&bench, 0)->error == LIST_QUEUE);
    assert(video_read(bench.devices, VIDEO_BLIT_QUEUE_STATUS) == 0x70);
    assert(bench.devices[CONS32_RASTER_640_PAGE1_OFFSET] == 0);

    descriptor(&bench, SCRATCH + 48, UINT32_C(0x00010004), 4, 0, 0);
    start_queue(&bench, SCRATCH, 128);
    video_list_wait(&bench, 0, LIST_ERROR, 96);
    assert(video_list_channel(&bench, 0)->error == LIST_QUEUE);
    assert(le_read(bench.devices + CONS32_BLIT_SCRATCH_OFFSET + 48) == 0);

    descriptor(&bench, SCRATCH + 12288, UINT32_C(0x00010004), 4, 0, 0);
    start_queue(&bench, SCRATCH, 12292);
    video_list_wait(&bench, 0, LIST_DONE, 160);
    assert(le_read(bench.devices + CONS32_BLIT_SCRATCH_OFFSET + 12288) == 0x5a5a5a5a);
    bench_free(&bench);
}

static void queue_chain_cap(void)
{
    Bench bench;
    video_list_bench(&bench);
    buffer_640(&bench);
    descriptor(&bench, CONS32_MMIO_BASE, UINT32_C(0x00010001), 0, 0x80008000, SCRATCH);
    start_queue(&bench, SCRATCH, 48);
    video_list_wait(&bench, 0, LIST_ERROR, 13000);
    assert(video_list_channel(&bench, 0)->error == LIST_QUEUE);
    assert(video_read(bench.devices, VIDEO_BLIT_QUEUE_STATUS) == 0x00ff0070);
    assert(!video_list_queue_claimed(bench.devices));
    bench_free(&bench);
}

static void queue_error_cancels_latched_copy(void)
{
    Bench bench;
    video_list_bench(&bench);
    Cpu *cpu = bench.cpu;
    uint32_t words[] = {KICK, SCRATCH, 0x30000000, 0, 0, 0};
    descriptor(&bench, UINT32_C(0xf0200000), 0x00010004, 4, 0, 0);
    le_write(bench.devices + CONS32_BLIT_SCRATCH_OFFSET + 28, 256);
    le_write(bench.ram + VIDEO_LIST_DESC, VIDEO_LIST_DATA);
    le_write(bench.ram + VIDEO_LIST_DESC + 4, UINT32_C(0xf0200000));
    le_write(bench.ram + VIDEO_LIST_DESC + 8, 5);
    le_write(bench.ram + VIDEO_LIST_DESC + 12, 1);
    for (uint32_t i = 0; i < 5; i++) {
        le_write(bench.devices + CONS32_TILE_OFFSET + 4 * i, 11 + i);
    }
    ListConfig config = {
        .graphics_base = SCRATCH,
        .graphics_bytes = 48,
        .desc_base = VIDEO_LIST_DESC,
        .desc_count = 1,
        .data_base = VIDEO_LIST_DATA,
        .data_bytes = 20,
    };
    video_list_program(&bench, 0, words, 6, config);
    for (uint32_t i = 0; i < 64 && video_read(bench.devices, VIDEO_BLIT_QUEUE_FETCH) != 47; i++) {
        list_bench_step(&bench, NULL);
    }
    assert(video_read(bench.devices, VIDEO_BLIT_QUEUE_FETCH) == 47);
    assert(cpu->list_bus.request.command == CONS32_BUS_WRITE);
    assert(cpu->list_bus.request.address == VIDEO_LIST_DATA + 16);
    assert(cpu->list_bus.waited == 0);
    list_bench_step(&bench, NULL); /* Queue fails while the RAM request is still waiting. */
    assert(video_list_channel(&bench, 0)->error == LIST_QUEUE);
    assert(video_list_channel(&bench, 0)->progress == 4);
    assert(cpu->list_bus.request.command == CONS32_BUS_IDLE);
    uint32_t report[8];
    list_bench_step(&bench, report);
    assert(report[0] == CONS32_BUS_IDLE);
    for (uint32_t i = 0; i < 4; i++) {
        assert(le_read(bench.ram + VIDEO_LIST_DATA + 4 * i) == 11 + i);
    }
    assert(le_read(bench.ram + VIDEO_LIST_DATA + 16) == 0);
    bench_free(&bench);
}

void test_cpu_list_queue(void)
{
    queue_at_blank();
    queue_cancel_or_reset(false);
    queue_cancel_or_reset(true);
    queue_bad_operands();
    queue_chain_cap();
    queue_error_cancels_latched_copy();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
