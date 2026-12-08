/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cpu_list_video_test.h"

#include "../../hardware/devices/video_stage.h"

#define COPY_COMMAND UINT32_C(0x30000000)
#define PUBLISH_COMMAND UINT32_C(0x80000000)

static void stage_data(Bench *bench)
{
    static const uint32_t first[] = {
        1, 0, 0, 0x01e00280, 0, 0, 7, 0x00020003, 0, 0x01e00280, 0, 0,
    };
    for (uint32_t i = 0; i < sizeof(first) / sizeof(*first); i++) {
        le_write(bench->ram + VIDEO_LIST_DATA + 4 * i, first[i]);
    }
    le_write(bench->ram + VIDEO_LIST_DATA + 4 * 73, UINT32_C(0x123456));
    le_write(bench->ram + VIDEO_LIST_DESC, VIDEO_LIST_DATA);
    le_write(bench->ram + VIDEO_LIST_DESC + 4, LIST_STAGE_BASE);
    le_write(bench->ram + VIDEO_LIST_DESC + 8, 328);
    bench->devices[CONS32_SCENE_OFFSET] = 1;
}

static void stage_program(Bench *bench, uint32_t frame)
{
    uint32_t words[] = {COPY_COMMAND, 0, PUBLISH_COMMAND, frame, 0, 0};
    stage_data(bench);
    video_list_program(bench, 0, words, 6,
                       (ListConfig){.desc_base = VIDEO_LIST_DESC,
                                    .desc_count = 1,
                                    .data_base = VIDEO_LIST_DATA,
                                    .data_bytes = 328 * 4});
}

static uint32_t pixel_zero(const uint8_t *state)
{
    uint8_t *pixel = malloc(CONS32_COMPOSE_MAX_BYTES);
    assert(pixel != NULL);
    uint32_t width, height;
    assert(cons32_video_compose(state, pixel, CONS32_COMPOSE_MAX_BYTES, &width, &height));
    assert(width == 640 && height == 480);
    uint32_t rgb = ((uint32_t)pixel[0] << 16) | ((uint32_t)pixel[1] << 8) | pixel[2];
    free(pixel);
    return rgb;
}

static void partial_fetch(Bench *bench, uint32_t phase, uint32_t descriptor_words)
{
    const ListChannel *channel = video_list_channel(bench, 0);
    for (uint32_t i = 0; i < 64; i++) {
        if (channel->phase == phase && channel->desc_read == descriptor_words) {
            list_snapshot_replay(bench, 1);
            return;
        }
        list_bench_step(bench, NULL);
    }
    assert(!"list did not reach the requested partial fetch");
}

static void stage_publish(void)
{
    Bench bench;
    video_list_bench(&bench);
    Cpu *cpu = bench.cpu;
    stage_program(&bench, 1);
    assert(cons32_machine_seq_overlap(cpu, LIST_WORD, 1));
    assert(cons32_machine_seq_overlap(cpu, VIDEO_LIST_DESC + 15, 1));
    assert(cons32_machine_seq_overlap(cpu, VIDEO_LIST_DATA + 328 * 4 - 1, 1));
    assert(!cons32_machine_seq_overlap(cpu, VIDEO_LIST_DATA + 328 * 4, 1));
    partial_fetch(&bench, LIST_PHASE_PAIR1, 0);
    partial_fetch(&bench, LIST_PHASE_DESCRIPTOR, 2);
    video_list_wait(&bench, 0, LIST_ARMED, 4096);
    assert(video_list_channel(&bench, 0)->progress == 328);
    assert(list_video_state_valid(&cpu->list, bench.devices));
    assert(video_list_cpu_write(&bench, VIDEO_REG(0x80), 1) == BUS_REFUSAL(BUSY));
    assert(video_list_cpu_write(&bench, LIST_STAGE_BASE, 1) == BUS_REFUSAL(DIRECTION));
    assert(video_list_cpu_write(&bench, UINT32_C(0xf0252004), UINT32_C(0xfedcba)) ==
           BUS_REFUSAL(BUSY));
    assert(video_read(bench.devices, VIDEO_PRESENT_CONTROL) == 0);
    assert(pixel_zero(bench.devices) == 0);

    video_list_blank_in(&bench, 2);
    list_bench_step(&bench, NULL);
    assert(video_read(bench.devices, VIDEO_FRAME) == 0 && pixel_zero(bench.devices) == 0);
    list_snapshot_replay(&bench, 1);
    assert(video_read(bench.devices, VIDEO_FRAME) == 1 && pixel_zero(bench.devices) == 0x123456);
    assert(video_read(bench.devices, VIDEO_PRESENT_CONTROL) == 1);
    assert(video_read(bench.devices, VIDEO_DISPLAY_GLYPH_FONT) == 7);
    assert(le_read(bench.devices + CONS32_REGION_OFFSET + 4) == 0x01e00280);
    assert(video_list_channel(&bench, 0)->pc == 2);
    assert(video_list_channel(&bench, 0)->events == LIST_EVENT_PUBLISHED);
    assert((reg_read(bench.devices, IRQ_PENDING) & (1u << 8)) != 0);
    assert(video_stage_owner(bench.devices).channel == 0);
    assert(list_video_state_valid(&cpu->list, bench.devices));

    assert(video_list_cpu_write(&bench, VIDEO_REG(0x80), 0) == CONS32_BUS_READY);
    assert(pixel_zero(bench.devices) == 0x123456);
    video_list_wait(&bench, 0, LIST_DONE, 32);
    video_list_blank_in(&bench, 1);
    list_bench_step(&bench, NULL);
    assert(pixel_zero(bench.devices) == 0);
    bench_free(&bench);
}

static void stage_cancel_on_blank(uint32_t address, uint32_t data)
{
    Bench bench;
    video_list_bench(&bench);
    assert(video_list_cpu_write(&bench, VIDEO_REG(0x84), 17) == CONS32_BUS_READY);
    stage_program(&bench, 1);
    video_list_wait(&bench, 0, LIST_ARMED, 4096);
    video_list_blank_in(&bench, 2);
    assert(video_list_cpu_write(&bench, address, data) == CONS32_BUS_READY);
    assert(video_read(bench.devices, VIDEO_FRAME) == 1);
    assert(video_read(bench.devices, VIDEO_DISPLAY_ORIGIN) == 17);
    assert(pixel_zero(bench.devices) == 0);
    assert(video_stage_owner(bench.devices).channel == 0);
    assert(video_list_channel(&bench, 0)->state == LIST_CANCELLED);
    assert(video_list_channel(&bench, 0)->events == LIST_EVENT_CANCELLED);
    bench_free(&bench);
}

static void stage_late_arm(void)
{
    Bench bench;
    video_list_bench(&bench);
    stage_program(&bench, 1);
    ListChannel *channel = video_list_channel(&bench, 0);
    for (uint32_t i = 0; i < 4096 && !(channel->pc == 1 && channel->phase == LIST_PHASE_PAIR1);
         i++) {
        list_bench_step(&bench, NULL);
    }
    assert(channel->pc == 1 && channel->phase == LIST_PHASE_PAIR1);
    assert(video_stage_complete(bench.devices));
    video_list_blank_in(&bench, 3);
    video_list_wait(&bench, 0, LIST_ERROR, 3);
    assert(channel->error == LIST_LATE && video_read(bench.devices, VIDEO_FRAME) == 1);
    assert(video_stage_owner(bench.devices).channel == 0 && pixel_zero(bench.devices) == 0);
    bench_free(&bench);
}

static void stage_incomplete_and_owned(void)
{
    Bench bench;
    video_list_bench(&bench);
    uint32_t owner[] = {0x1005e800, 1, 0x20000000, 300, 0x50000001, 0, 0, 0};
    uint32_t other[] = {0x1005e804, 1, 0, 0};
    video_list_program(&bench, 0, owner, 8, (ListConfig){0});
    video_list_wait(&bench, 0, LIST_ARMED, 60);
    video_list_program(&bench, 1, other, 4, (ListConfig){0});
    video_list_wait(&bench, 1, LIST_ERROR, 32);
    assert(video_list_channel(&bench, 1)->error == LIST_ENDPOINT);
    assert(video_stage_owner(bench.devices).channel == 1);
    video_list_wait(&bench, 0, LIST_DONE, 300);
    assert(video_stage_owner(bench.devices).channel == 0);

    uint32_t incomplete[] = {0x1005e800, 1, PUBLISH_COMMAND, 1, 0, 0};
    video_list_program(&bench, 0, incomplete, 6, (ListConfig){0});
    video_list_wait(&bench, 0, LIST_ERROR, 48);
    assert(video_list_channel(&bench, 0)->error == LIST_INVALID);
    assert(video_stage_owner(bench.devices).channel == 0);
    assert(video_read(bench.devices, VIDEO_PRESENT_CONTROL) == 0);
    bench_free(&bench);
}

static void stage_queue_fails_on_blank(void)
{
    Bench bench;
    video_list_bench(&bench);
    uint32_t words[] = {
        COPY_COMMAND, 0, UINT32_C(0x1005c108), CONS32_BLIT_SCRATCH_BASE, PUBLISH_COMMAND, 1, 0, 0,
    };
    stage_data(&bench);
    assert(video_list_cpu_write(&bench, VIDEO_REG(0x84), 17) == CONS32_BUS_READY);
    /* The first descriptor's COLOR is invalid independently of its operands. */
    le_write(bench.devices + CONS32_BLIT_SCRATCH_OFFSET + 28, 256);
    ListConfig config = {
        .desc_base = VIDEO_LIST_DESC,
        .desc_count = 1,
        .data_base = VIDEO_LIST_DATA,
        .data_bytes = 328 * 4,
        .graphics_base = CONS32_BLIT_SCRATCH_BASE,
        .graphics_bytes = 48,
    };
    video_list_program(&bench, 0, words, 8, config);
    video_list_wait(&bench, 0, LIST_ARMED, 4096);
    for (uint32_t i = 0; i < 48 && video_read(bench.devices, VIDEO_BLIT_QUEUE_FETCH) != 47; i++) {
        list_bench_step(&bench, NULL);
    }
    assert(video_read(bench.devices, VIDEO_BLIT_QUEUE_FETCH) == 47);
    video_list_blank_in(&bench, 1);
    list_bench_step(&bench, NULL);
    assert(video_read(bench.devices, VIDEO_FRAME) == 1);
    assert(video_read(bench.devices, VIDEO_DISPLAY_ORIGIN) == 17);
    assert(video_list_channel(&bench, 0)->error == LIST_QUEUE);
    assert(video_list_channel(&bench, 0)->events == LIST_EVENT_ERROR);
    assert(video_stage_owner(bench.devices).channel == 0 && pixel_zero(bench.devices) == 0);
    bench_free(&bench);
}

void test_cpu_list_stage(void)
{
    stage_publish();
    stage_cancel_on_blank(VIDEO_CHANNEL_REG(0, 0x24), 2);
    stage_cancel_on_blank(VIDEO_REG(0xb0), 1);
    stage_late_arm();
    stage_incomplete_and_owned();
    stage_queue_fails_on_blank();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
