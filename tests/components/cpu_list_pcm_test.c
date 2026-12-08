/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cpu_list_bus_test.h"

#include "../../hardware/devices/sound_internal.h"
#include "../../hardware/devices/video_blit.h"
#include "list_internal.h"

enum { DESCRIPTOR = 0x2000, RING = 0x3000 };
#define CHANNEL0 (LIST_CONTROL_BASE + 0x100)

static uint64_t control(Cpu *cpu, uint32_t reg, uint32_t value)
{
    const ListDeviceView view = {.ram_bytes = CONS32_RAM_BYTES};
    return list_control_access(&cpu->list, NULL, &view, CONS32_BUS_WRITE, CHANNEL0 + reg,
                               value, 15, CONS32_BUS_PROFILE_V5_1);
}

static void frame(Bench *bench)
{
    sound_write(bench->devices, SOUND_ACCUMULATOR, SOUND_CLOCK_RATE - CONS32_SAMPLE_RATE);
    list_bench_step(bench, NULL);
}

static void stream_fixture(Bench *bench, uint32_t final)
{
    Program program;
    list_loop(&program);
    list_bench_init(bench, &program);
    Cpu *cpu = bench->cpu;
    cpu->list.channels[0].config = (ListConfig){
        .list_base = LIST_WORD, .list_count = 1, .desc_base = DESCRIPTOR,
        .desc_count = 1, .data_base = RING, .data_bytes = 256, .authority = LIST_SOUND,
    };
    le_write(bench->ram + LIST_WORD, UINT32_C(0x40000000));
    le_write(bench->ram + DESCRIPTOR, RING);
    le_write(bench->ram + DESCRIPTOR + 4, 64);
    le_write(bench->ram + DESCRIPTOR + 8, final);
    assert(control(cpu, 0x24, 1) == CONS32_BUS_READY);
    for (uint32_t i = 0; i < 18; i++) {
        list_bench_step(bench, NULL);
    }
    assert(cpu->list.channels[0].state == LIST_STREAM_BOUND);
    assert(cpu->list.channels[0].events == LIST_EVENT_BOUND);
    assert(cpu->list.stream_channel == 1);
}

static void expect_frame(Bench *bench, int16_t left, int16_t right)
{
    int16_t values[2];
    assert(cons32_audio_read(bench->devices, values, 1) == 1);
    assert(values[0] == left && values[1] == right);
}

static void finite_on_completion_edge(void)
{
    Bench bench;
    stream_fixture(&bench, 2);
    Cpu *cpu = bench.cpu;
    ListChannel *channel = &cpu->list.channels[0];
    list_snapshot_replay(&bench, 0);
    assert(sound_pcm_push(bench.devices, 42));
    assert(!cons32_machine_state_valid(cpu, bench.devices, CONS32_RAM_BYTES));
    sound_pcm_clear(bench.devices);
    assert(control(cpu, 0x48, 3) & CONS32_BUS_REFUSED);
    le_write(bench.ram + RING, UINT32_C(0xfa8804b0)); /* +1200, -1400 */
    le_write(bench.ram + RING + 4, UINT32_C(0x0400fc00)); /* -1024, +1024 */
    sound_write(bench.devices, SOUND_MASTER, 0x8080);
    cpu->bus = (BusState){.command = CONS32_BUS_WRITE, .address = CHANNEL0 + 0x48,
                          .data = 2, .lanes = 15, .purpose = BUS_OWN};
    list_bench_step(&bench, NULL);
    assert(channel->pcm_tail == 2 && channel->pcm_head == 0);
    assert(cpu->list_bus.request.command == CONS32_BUS_IDLE); /* Wait one more edge. */

    list_bench_step(&bench, NULL);
    assert(channel->pcm_slot_reserved == 1);
    list_bench_expect_port(&bench, CONS32_BUS_READ, RING, 2);
    list_bench_step(&bench, NULL);
    assert(channel->pcm_head == 0 && sound_pcm_occupancy(bench.devices) == 0);
    list_bench_step(&bench, NULL);
    assert(channel->pcm_head == 1 && sound_pcm_occupancy(bench.devices) == 1);
    list_bench_expect_port(&bench, CONS32_BUS_READ, RING + 4, 2);
    list_snapshot_replay(&bench, 1);

    le_write(bench.devices + SOUND_PCM_OFFSET, UINT32_MAX);
    frame(&bench);
    assert(channel->state == LIST_DRAINING && sound_pcm_occupancy(bench.devices) == 1);
    list_snapshot_replay(&bench, 0);
    uint32_t last = sound_pcm_pop(bench.devices);
    assert(!cons32_machine_state_valid(cpu, bench.devices, CONS32_RAM_BYTES));
    assert(sound_pcm_push(bench.devices, last));
    assert(channel->events & LIST_EVENT_STARTED);
    assert(sound_pcm_sample(bench.devices) == 0);
    expect_frame(&bench, 600, -700);
    frame(&bench);
    expect_frame(&bench, -512, 512);
    assert(channel->state == LIST_DONE && (channel->events & LIST_EVENT_DONE));
    assert(sound_pcm_occupancy(bench.devices) == 0 && cpu->list.stream_channel == 0);
    assert(sound_pcm_underruns(bench.devices) == 0);
    bench_free(&bench);
}

static void continuous_wrap_and_recovery(void)
{
    Bench bench;
    stream_fixture(&bench, 0);
    Cpu *cpu = bench.cpu;
    ListChannel *channel = &cpu->list.channels[0];
    channel->pcm_head = UINT32_MAX;
    channel->pcm_tail = UINT32_MAX;
    assert(control(cpu, 0x48, UINT32_MAX - 1) & CONS32_BUS_REFUSED);
    assert(control(cpu, 0x48, 63) == CONS32_BUS_READY);
    assert(control(cpu, 0x48, 64) & CONS32_BUS_REFUSED);
    le_write(bench.ram + RING + 4 * 63, UINT32_C(0x09000800));
    sound_write(bench.devices, SOUND_MASTER, 0x8080);
    list_bench_step(&bench, NULL);
    list_bench_expect_port(&bench, CONS32_BUS_READ, RING + 4 * 63, 2);
    list_bench_step(&bench, NULL);
    list_bench_step(&bench, NULL);
    assert(channel->pcm_head == 0);
    list_bench_expect_port(&bench, CONS32_BUS_READ, RING, 2);
    for (uint32_t i = 0; i < 126; i++) {
        list_bench_step(&bench, NULL);
    }
    assert(channel->pcm_head == 63 && sound_pcm_occupancy(bench.devices) == 64);
    assert(channel->state == LIST_PRIMING && (channel->events & LIST_EVENT_HALF));
    frame(&bench);
    expect_frame(&bench, 1024, 1152);
    assert(channel->state == LIST_PLAYING);
    for (uint32_t i = 0; i < 64; i++) {
        frame(&bench);
        expect_frame(&bench, 0, 0);
    }
    assert(sound_pcm_underruns(bench.devices) == 1 && (channel->events & LIST_EVENT_UNDERRUN));
    le_write(bench.ram + RING + 63 * 4, 0x0400);
    assert(control(cpu, 0x48, 64) == CONS32_BUS_READY);
    for (uint32_t i = 0; i < 3; i++) {
        list_bench_step(&bench, NULL);
    }
    frame(&bench);
    expect_frame(&bench, 512, 0);
    assert(sound_pcm_underruns(bench.devices) == 1);
    le_write(bench.devices + SOUND_PCM_OFFSET + 12, UINT32_MAX);
    frame(&bench);
    expect_frame(&bench, 0, 0);
    assert(sound_pcm_underruns(bench.devices) == UINT32_MAX);
    assert(control(cpu, 0x24, 3) == CONS32_BUS_READY);
    list_bench_step(&bench, NULL);
    assert(channel->state == LIST_DONE && cpu->list.stream_channel == 0);
    bench_free(&bench);
}

static void full_fifo_and_stop(void)
{
    Bench bench;
    stream_fixture(&bench, 0);
    Cpu *cpu = bench.cpu;
    ListChannel *channel = &cpu->list.channels[0];
    assert(control(cpu, 0x48, 2) == CONS32_BUS_READY);
    for (uint32_t i = 0; i < 255; i++) {
        assert(sound_pcm_push(bench.devices, 0x00012345));
    }
    list_bench_step(&bench, NULL);
    assert(channel->pcm_slot_reserved == 1 && sound_pcm_occupancy(bench.devices) == 255);
    list_bench_step(&bench, NULL);
    list_bench_step(&bench, NULL);
    assert(channel->pcm_slot_reserved == 0 && sound_pcm_occupancy(bench.devices) == 256);
    assert(channel->pcm_head == 1);
    list_bench_step(&bench, NULL);
    list_bench_expect_port(&bench, CONS32_BUS_IDLE, 0, 0);
    frame(&bench);
    assert(channel->state == LIST_PLAYING && sound_pcm_occupancy(bench.devices) == 255);
    list_bench_expect_port(&bench, CONS32_BUS_IDLE, 0, 0);
    cpu->bus = (BusState){.command = CONS32_BUS_WRITE, .address = CHANNEL0 + 0x24,
                          .data = 2, .lanes = 15, .purpose = BUS_OWN};
    list_bench_step(&bench, NULL);
    assert(channel->state == LIST_CANCELLED && (channel->events & LIST_EVENT_CANCELLED));
    assert(sound_pcm_occupancy(bench.devices) == 0 && cpu->list.stream_channel == 0);
    list_bench_expect_port(&bench, CONS32_BUS_IDLE, 0, 0);
    bench_free(&bench);
}

static void ready_bound_under_lock(void)
{
    Bench bench;
    stream_fixture(&bench, 0);
    Cpu *cpu = bench.cpu;
    uint64_t eligible = cpu->exec.clocks + 32;
    list_bench_start_timed(&bench, 1, 5, (uint32_t)eligible, 0, 0x123456);
    list_bench_await_timed(&bench, 1);
    assert(cpu->list.timed_edge == eligible);
    while (cpu->exec.clocks < eligible - 2) {
        list_bench_step(&bench, NULL);
    }
    uint32_t address = CONS32_BLIT_SCRATCH_BASE;
    video_extension_write(bench.devices, VIDEO_BLIT_DST, address);
    video_extension_write(bench.devices, VIDEO_BLIT_DST_STRIDE, 4);
    video_extension_write(bench.devices, VIDEO_BLIT_SIZE, 0x00010004);
    assert(video_blit_start(bench.devices, VIDEO_BLIT_FILL) == CONS32_BUS_READY);
    cpu->bus = (BusState){.command = CONS32_BUS_WRITE, .address = address, .lanes = 15,
                          .purpose = BUS_OWN, .waited = 1};
    assert(control(cpu, 0x48, 2) == CONS32_BUS_READY);
    uint32_t words[8];
    list_bench_step(&bench, words);
    assert(words[1] == address && words[7] == 2);
    list_bench_expect_port(&bench, CONS32_BUS_READ, RING, 2);
    for (uint32_t i = 0; i <= 6; i++) {
        list_bench_step(&bench, words);
        if (i == 3) {
            assert(words[1] == VOICE + 0x40 && words[5] == 3 && words[7] == 1);
        }
        if (i < 6) {
            assert(cpu->list.channels[0].pcm_head < 2);
        }
    }
    assert(words[1] == RING + 4 && words[5] == 2 && words[7] == 1);
    assert(cpu->list.channels[0].pcm_head == 2 && cpu->exec.clocks == eligible + 6);
    assert(sound_pcm_occupancy(bench.devices) == 2);
    bench_free(&bench);
}

static void unchanged_legacy_mix(void)
{
    Bench bench;
    Program program;
    list_loop(&program);
    list_bench_init(&bench, &program);
    uint8_t *legacy = malloc(CONS32_SEQ_DEVICE_OFFSET);
    assert(legacy != NULL);
    memcpy(legacy, bench.devices, CONS32_SEQ_DEVICE_OFFSET);
    for (uint32_t i = 0; i < 1024; i++) {
        cons32_devices_tick(legacy);
        list_bench_step(&bench, NULL);
    }
    assert(memcmp(legacy, bench.devices, CONS32_SEQ_DEVICE_OFFSET) == 0);
    assert(sound_pcm_sample(bench.devices) == 2);
    free(legacy);
    bench_free(&bench);
}

void test_cpu_list_pcm(void)
{
    finite_on_completion_edge();
    continuous_wrap_and_recovery();
    ready_bound_under_lock();
    full_fifo_and_stop();
    unchanged_legacy_mix();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
