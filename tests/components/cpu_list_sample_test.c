/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cpu_list_bus_test.h"

#include "../../hardware/devices/sound_internal.h"
#include "list_internal.h"

#define SAMPLE_REGISTER UINT32_C(0xf005b100)
#define SAMPLE_WRITE(lane, reg, value)     (UINT32_C(0xa0000000) | (uint32_t)(lane) << 25 | (uint32_t)(reg) << 22 | (uint32_t)(value))
#define SAMPLE_ACK(lane) (UINT32_C(0xb0000000) | (uint32_t)(lane) << 25)
enum { BATCH_PAYLOAD = LIST_WORD + 16 };

static void start_batch(Bench *bench, uint32_t mode, uint32_t target, const uint32_t *payload,
                        uint32_t words)
{
    Cpu *cpu = bench->cpu;
    cpu->list.channels[0].config = (ListConfig){
        .list_base = LIST_WORD, .list_count = 3 + (words + 1) / 2,
        .authority = LIST_SOUND | 0x00030000u,
    };
    le_write(bench->ram + LIST_WORD, UINT32_C(0x20000000) | mode);
    le_write(bench->ram + LIST_WORD + 4, target);
    le_write(bench->ram + LIST_WORD + 8, UINT32_C(0x90000000) | words);
    for (uint32_t i = 0; i < words; i++) {
        le_write(bench->ram + BATCH_PAYLOAD + 4 * i, payload[i]);
    }
    const ListDeviceView view = {.ram_bytes = CONS32_RAM_BYTES};
    assert(list_control_access(&cpu->list, bench->devices, &view, CONS32_BUS_WRITE,
                               LIST_CONTROL_BASE + 0x124, 1, 15,
                               CONS32_BUS_PROFILE_V5_1) == CONS32_BUS_READY);
}

static void armed_batch(Bench *bench)
{
    Cpu *cpu = bench->cpu;
    for (uint32_t i = 0; i < 96 && cpu->list.channels[0].state != LIST_ARMED; i++) {
        list_bench_step(bench, NULL);
    }
    assert(cpu->list.channels[0].phase == LIST_PHASE_SAMPLE_ARMED);
}

static void exact_two_lanes(void)
{
    Program program;
    list_loop(&program);
    Bench bench;
    list_bench_init(&bench, &program);
    Cpu *cpu = bench.cpu;
    le_write(bench.devices + SOUND_PCM_OFFSET, UINT32_MAX);
    le_write(bench.devices + SOUND_RAM_OFFSET, 0x40);
    sound_write(bench.devices, SOUND_MASTER, 0x8080);
    sound_write(bench.devices, SOUND_STATUS, 3);
    const uint32_t batch[] = {
        SAMPLE_WRITE(0, 1, 1), SAMPLE_WRITE(0, 5, 255), SAMPLE_WRITE(0, 6, 0), SAMPLE_WRITE(0, 7, 1),
        SAMPLE_WRITE(1, 1, 1), SAMPLE_WRITE(1, 5, 255), SAMPLE_WRITE(1, 6, 255), SAMPLE_WRITE(1, 7, 1),
        SAMPLE_ACK(0),
    };
    start_batch(&bench, 6, 0, batch, sizeof batch / sizeof *batch);
    while (cpu->list.channels[0].sample_read == 0 && cpu->exec.clocks < 24) {
        list_bench_step(&bench, NULL);
    }
    assert(cpu->list.channels[0].phase == LIST_PHASE_SAMPLE_READ);
    assert(cpu->list.channels[0].sample_read > 0);
    list_snapshot_replay(&bench, 3);
    armed_batch(&bench);
    list_snapshot_replay(&bench, 0);
    uint64_t malformed[CONS32_CPU_SNAPSHOT_WORDS];
    cons32_cpu_save(cpu, malformed);
    malformed[5760] |= UINT64_C(0x10000000);
    assert(!cons32_cpu_restore(cpu, malformed));

    while (cpu->exec.clocks < 362) {
        list_bench_step(&bench, NULL);
    }
    assert(sound_pcm_sample(bench.devices) == UINT32_MAX);
    assert(sound_channel_read(bench.devices, 0, 7) == 0);
    assert(sound_channel_read(bench.devices, 1, 7) == 0);
    assert(sound_read(bench.devices, SOUND_STATUS) == 3);
    cpu->bus = (BusState){.command = CONS32_BUS_READ, .address = CONS32_ROM_BASE,
                          .lanes = 15, .purpose = BUS_OWN};
    uint32_t port[8];
    list_bench_step(&bench, port);
    assert(port[1] == CONS32_ROM_BASE && port[5] == 1 && port[7] == 0);
    assert(cpu->exec.clocks == 363 && sound_pcm_sample(bench.devices) == 0);
    assert(sound_channel_read(bench.devices, 0, 7) == 1);
    assert(sound_channel_read(bench.devices, 1, 7) == 1);
    assert(sound_read(bench.devices, SOUND_STATUS) == 2);
    assert(cpu->list.channels[0].progress == 1 && cpu->list.channels[0].pc == 7);
    int16_t pcm[2];
    assert(cons32_audio_read(bench.devices, pcm, 1) == 1);
    assert(pcm[0] == 8128 && pcm[1] == 8128);
    bench_free(&bench);
}

static void rejected_endpoint_is_atomic(void)
{
    Program program;
    list_loop(&program);
    Bench bench;
    list_bench_init(&bench, &program);
    Cpu *cpu = bench.cpu;
    const uint32_t batch[] = {
        SAMPLE_WRITE(0, 5, 17), SAMPLE_ACK(0), SAMPLE_WRITE(1, 0, CONS32_SOUND_RAM_BYTES - 1),
        SAMPLE_WRITE(1, 1, 2), SAMPLE_WRITE(1, 7, 1),
    };
    sound_write(bench.devices, SOUND_STATUS, 1);
    assert(sound_channel_write(bench.devices, 0, 5, 84));
    start_batch(&bench, 5, 100, batch, sizeof batch / sizeof *batch);
    armed_batch(&bench);
    while (cpu->exec.clocks < 100) {
        list_bench_step(&bench, NULL);
    }
    assert(cpu->list.channels[0].state == LIST_ERROR && cpu->list.channels[0].error == LIST_ENDPOINT);
    assert(cpu->list.channels[0].error_address == BATCH_PAYLOAD + 16);
    assert(cpu->list.channels[0].progress == 0 && cpu->list.channels[0].pc == 0);
    assert(sound_channel_read(bench.devices, 0, 5) == 84);
    assert(sound_channel_read(bench.devices, 1, 0) == 0);
    assert(sound_read(bench.devices, SOUND_STATUS) == 1);
    bench_free(&bench);
}

static void stop_wins_on_target(void)
{
    Program program;
    list_loop(&program);
    Bench bench;
    list_bench_init(&bench, &program);
    Cpu *cpu = bench.cpu;
    const uint32_t batch[] = {SAMPLE_WRITE(0, 5, 17)};
    start_batch(&bench, 5, 100, batch, 1);
    armed_batch(&bench);
    while (cpu->exec.clocks < 99) {
        list_bench_step(&bench, NULL);
    }
    cpu->bus = (BusState){.command = CONS32_BUS_WRITE, .address = LIST_CONTROL_BASE + 0x124,
                          .data = 2, .lanes = 15, .purpose = BUS_OWN};
    list_bench_step(&bench, NULL);
    assert(cpu->list.channels[0].state == LIST_CANCELLED);
    assert(cpu->list.channels[0].progress == 0);
    assert(sound_channel_read(bench.devices, 0, 5) != 17);
    bench_free(&bench);
}

static void same_edge_payload_is_late(void)
{
    Program program;
    list_loop(&program);
    uint32_t target = 100;
    const uint32_t batch[] = {SAMPLE_WRITE(0, 5, 17)};
    for (uint32_t trial = 0; trial < 2; trial++) {
        Bench bench;
        list_bench_init(&bench, &program);
        Cpu *cpu = bench.cpu;
        start_batch(&bench, 5, target, batch, 1);
        if (trial == 0) {
            armed_batch(&bench);
            target = (uint32_t)cpu->exec.clocks;
        } else {
            uint32_t port[8];
            while (cpu->exec.clocks < target) {
                list_bench_step(&bench, port);
            }
            assert(port[1] == BATCH_PAYLOAD + 4 && port[7] == 1);
            assert(cpu->list.channels[0].state == LIST_ERROR);
            assert(cpu->list.channels[0].error == LIST_LATE);
            assert(cpu->list.channels[0].progress == 0);
            assert(sound_channel_read(bench.devices, 0, 5) != 17);
        }
        bench_free(&bench);
    }
}

static void batched_machine_observes_clock_target(void)
{
    Program program;
    list_loop(&program);
    Bench bench;
    list_bench_init(&bench, &program);
    Cpu *cpu = bench.cpu;
    const uint32_t batch[] = {SAMPLE_WRITE(0, 5, 17)};
    start_batch(&bench, 5, 500, batch, 1);
    armed_batch(&bench);
    uint32_t clocks, retired;
    uint32_t budget = 499 - (uint32_t)cpu->exec.clocks;
    cons32_machine_run(cpu, bench.ram, bench.rom, CONS32_RAM_BYTES, bench.devices,
                       budget, 1, &clocks, &retired);
    assert(clocks == budget && sound_channel_read(bench.devices, 0, 5) != 17);
    cons32_machine_run(cpu, bench.ram, bench.rom, CONS32_RAM_BYTES, bench.devices,
                       1, 1, &clocks, &retired);
    assert(clocks == 1 && sound_channel_read(bench.devices, 0, 5) == 17);
    assert(cpu->list.channels[0].progress == 1);
    bench_free(&bench);
}

void test_cpu_list_sample(void)
{
    exact_two_lanes();
    rejected_endpoint_is_atomic();
    stop_wins_on_target();
    same_edge_payload_is_late();
    batched_machine_observes_clock_target();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
