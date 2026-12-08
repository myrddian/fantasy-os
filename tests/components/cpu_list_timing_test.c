/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cpu_list_bus_test.h"

#include "../../hardware/devices/sound_internal.h"
#include "list_internal.h"

static void rom_bound_across_wrap(void)
{
    Program program;
    list_loop(&program);
    Bench bench;
    list_bench_init(&bench, &program);
    Cpu *cpu = bench.cpu;
    cpu->exec.clocks = UINT64_MAX - 32;
    list_bench_start_timed(&bench, 0, 5, 2, 0, 0x345678);
    list_bench_await_timed(&bench, 0);
    assert(cpu->list.timed_edge == 2 && cpu->list.last_timed_edge == 2);
    assert(cpu->list.cooldown_valid);
    list_snapshot_replay(&bench, 0);
    uint64_t snapshot[CONS32_CPU_SNAPSHOT_WORDS];
    cons32_cpu_save(cpu, snapshot);
    snapshot[5552 + 5] += UINT64_C(1) << 32;
    snapshot[5552 + 6] += UINT64_C(1) << 32;
    assert(!cons32_cpu_restore(cpu, snapshot));
    assert(cpu->list.timed_edge == 2 && cpu->list.last_timed_edge == 2);
    while (cpu->exec.clocks != 1) {
        list_bench_step(&bench, NULL);
        assert(sound_voice_read(bench.devices, 0, VOICE_FREQ) == 0);
    }
    /* ROM occupies all three presented edges when R becomes eligible. */
    cpu->bus = (BusState){.command = CONS32_BUS_READ, .address = CONS32_ROM_BASE,
                          .lanes = 15, .purpose = BUS_OWN};
    uint32_t words[8];
    for (uint32_t elapsed = 0; elapsed < 3; elapsed++) {
        list_bench_step(&bench, words);
        assert(words[1] == CONS32_ROM_BASE && words[4] == elapsed && words[5] == 1);
        assert(words[7] == (elapsed == 2 ? 1u : 0u));
        assert(sound_voice_read(bench.devices, 0, VOICE_FREQ) == 0);
    }
    list_bench_expect_port(&bench, CONS32_BUS_WRITE, VOICE, 2);
    list_bench_step(&bench, words);
    assert(words[1] == VOICE && words[5] == 2 && words[7] == 1);
    assert(cpu->exec.clocks == 5 && sound_voice_read(bench.devices, 0, VOICE_FREQ) == 0x345678);
    assert(cpu->list.timed_channel == 0 && cpu->list.cooldown_valid);
    assert(cpu->list.channels[0].pc == 2);
    bench_free(&bench);
}

static void configure_legacy_sound(uint8_t *devices)
{
    sound_write(devices, SOUND_MASTER, 0x8080);
    le_write(devices + SOUND_RAM_OFFSET, 0x4000);
    /* A legacy sample channel plays the same signed 16-bit point on the right. */
    assert(sound_channel_write(devices, 0, 1, 1));
    assert(sound_channel_write(devices, 0, 5, 128));
    assert(sound_channel_write(devices, 0, 6, 255));
    assert(sound_channel_write(devices, 0, 7, 3));

    /* Voice 1 holds a high pulse with zero volume until its timed write. */
    assert(sound_voice_write(devices, 1, VOICE_SUSTAIN_RELEASE, 0xf0));
    assert(sound_voice_write(devices, 1, VOICE_CONTROL, 0x41));
    uint32_t index = sound_voice_index(1);
    sound_write(devices, index + VOICE_ENV, 255);
    sound_write(devices, index + VOICE_STAGE, ENVELOPE_SUSTAIN);
}

static void configure_pcm_stream(Bench *bench)
{
    enum { DESCRIPTOR = 0x2000, DATA = 0x3000 };
    Cpu *cpu = bench->cpu;
    cpu->list.channels[0].config = (ListConfig){
        .list_base = LIST_WORD, .list_count = 1, .desc_base = DESCRIPTOR, .desc_count = 1,
        .data_base = DATA, .data_bytes = 256, .authority = LIST_SOUND,
    };
    le_write(bench->ram + LIST_WORD, UINT32_C(0x40000000));
    le_write(bench->ram + DESCRIPTOR, DATA);
    le_write(bench->ram + DESCRIPTOR + 4, 64);
    le_write(bench->ram + DESCRIPTOR + 8, 2);
    le_write(bench->ram + DATA, UINT32_C(0x08000400));
    le_write(bench->ram + DATA + 4, UINT32_C(0x08000400));
    const ListDeviceView view = {.ram_bytes = CONS32_RAM_BYTES};
    uint32_t base = LIST_CONTROL_BASE + 0x100;
    assert(list_control_access(&cpu->list, NULL, &view, CONS32_BUS_WRITE, base + 0x24, 1, 15,
                               CONS32_BUS_PROFILE_V5_1) == CONS32_BUS_READY);
    for (uint32_t i = 0; i < 32 && cpu->list.stream_channel == 0; i++) {
        list_bench_step(bench, NULL);
    }
    assert(cpu->list.stream_channel == 1);
    assert(list_control_access(&cpu->list, NULL, &view, CONS32_BUS_WRITE, base + 0x48, 2, 15,
                               CONS32_BUS_PROFILE_V5_1) == CONS32_BUS_READY);
}

static void expect_mix(Bench *bench, int16_t left, int16_t right)
{
    int16_t mix[2];
    assert(cons32_audio_read(bench->devices, mix, 1) == 1);
    assert(mix[0] == left && mix[1] == right);
}

static void exact_mixed_sample(void)
{
    Program program;
    list_loop(&program);
    Bench bench;
    list_bench_init(&bench, &program);
    Cpu *cpu = bench.cpu;
    configure_legacy_sound(bench.devices);
    le_write(bench.devices + SOUND_PCM_OFFSET, UINT32_MAX - 1);
    configure_pcm_stream(&bench);
    list_bench_start_timed(&bench, 1, 6, 0, 0x14, 128);
    list_bench_await_timed(&bench, 1);

    /* From reset, ceil(16,000,000/44,100)=363 and ceil(32,000,000/44,100)=726. */
    assert(cpu->list.timed_edge == 714);
    list_snapshot_replay(&bench, 1);
    while (cpu->exec.clocks < 363) {
        list_bench_step(&bench, NULL);
    }
    assert(sound_pcm_sample(bench.devices) == UINT32_MAX);
    expect_mix(&bench, 512, 5104);

    while (cpu->exec.clocks < 714) {
        list_bench_step(&bench, NULL);
    }
    uint32_t port = VOICE + 0x40 + 0x14;
    assert(sound_voice_read(bench.devices, 1, VOICE_VOLUME) == 0);
    /* A paused/zero-budget machine has no change of edge, phase or pending issue. */
    for (uint32_t i = 0; i < 4; i++) {
        uint32_t clocks, retired;
        assert(cons32_machine_run(cpu, bench.ram, bench.rom, CONS32_RAM_BYTES, bench.devices,
                                  0, 1, &clocks, &retired) == CONS32_IDLE);
        assert(clocks == 0 && retired == 0 && cpu->exec.clocks == 714);
        list_bench_expect_port(&bench, CONS32_BUS_WRITE, port, 3);
        assert(sound_pcm_sample(bench.devices) == UINT32_MAX);
    }
    uint32_t words[8];
    list_bench_step(&bench, words);
    assert(words[1] == port && words[5] == 3 && words[7] == 1);
    assert(sound_voice_read(bench.devices, 1, VOICE_VOLUME) == 128);
    assert(sound_pcm_sample(bench.devices) == UINT32_MAX);
    while (cpu->exec.clocks < 726) {
        list_bench_step(&bench, NULL);
    }
    assert(sound_pcm_sample(bench.devices) == 0);
    expect_mix(&bench, 8636, 5104);
    assert(cpu->list.channels[0].state == LIST_DONE && cpu->list.stream_channel == 0);
    bench_free(&bench);
}

static void prepare(ListEngine *engine, uint32_t index, uint32_t mode, uint32_t target)
{
    engine->channels[index] = (ListChannel){
        .config = {.list_count = 3, .authority = LIST_SOUND | (0x100u << index)},
        .state = LIST_WAITING, .phase = LIST_PHASE_ADJACENT1, .generation = 1,
        .adjacent = {UINT32_C(0x1005b400) | (index << 6), 1},
        .flags = LIST_ADJACENT0 | LIST_ADJACENT1, .wait_mode = mode, .wait_operand = target,
    };
}

static void arm(ListEngine *engine, uint64_t clocks, uint32_t sample, uint32_t phase)
{
    const ListDeviceView before = {.clocks = clocks - 1};
    const ListDeviceView after = {.clocks = clocks, .sample = sample, .sound_phase = phase};
    list_events(engine, &before, &after, list_step(engine));
}

static void overlap_and_cooldown(void)
{
    ListEngine engine = {0};
    prepare(&engine, 0, 6, 1);
    prepare(&engine, 1, 6, 1);
    arm(&engine, 10, 0, 10 * 44100);
    assert(engine.timed_channel == 1 && engine.timed_edge == 351);
    assert(engine.channels[1].error == LIST_OVERLAP);
    list_terminal(&engine, 0, LIST_CANCELLED, 0, 0);

    prepare(&engine, 1, 5, 350);
    prepare(&engine, 2, 5, 366);
    arm(&engine, 20, 0, 20 * 44100);
    assert(engine.channels[1].error == LIST_OVERLAP);
    assert(engine.channels[2].error == LIST_OVERLAP);
    prepare(&engine, 1, 5, 367);
    arm(&engine, 20, 0, 20 * 44100);
    ListRequest request;
    assert(engine.timed_channel == 2 && list_request(&engine, 1, &request));
    arm(&engine, 367, 1, 0);
    list_complete(&engine, &request, CONS32_BUS_READY);
    assert(engine.timed_channel == 0 && engine.cooldown_valid);
    prepare(&engine, 2, 5, 382);
    arm(&engine, 369, 1, 0);
    assert(engine.channels[2].error == LIST_OVERLAP);
    arm(&engine, 382, 1, 0);
    assert(engine.cooldown_valid);
    arm(&engine, 383, 1, 0);
    assert(!engine.cooldown_valid && engine.last_timed_edge == 0);
}

static void late_and_invalid(void)
{
    ListEngine engine = {0};
    prepare(&engine, 0, 6, 1);
    prepare(&engine, 1, 5, 1);
    prepare(&engine, 2, 5, 100);
    prepare(&engine, 3, 5, 100);
    engine.channels[2].adjacent[1] = 0x01000000;
    engine.channels[3].adjacent[0] = UINT32_C(0x1005b400);
    arm(&engine, 1, 0, 16000000 - 12 * 44100);
    assert(engine.channels[0].error == LIST_LATE && engine.channels[1].error == LIST_LATE);
    assert(engine.channels[2].error == LIST_ENDPOINT);
    assert(engine.channels[3].error == LIST_RANGE);
    assert(engine.timed_channel == 0 && !engine.cooldown_valid);

    prepare(&engine, 0, 6, 1);
    arm(&engine, 2, 0, 16000000 - 13 * 44100);
    assert(engine.timed_channel == 1 && engine.timed_edge == 3);
    arm(&engine, 13, 0, 0);
    assert(engine.channels[0].state == LIST_ARMED);
    arm(&engine, 14, 0, 0);
    assert(engine.channels[0].error == LIST_LATE && engine.timed_channel == 0);
}

static void rejected_moves_never_present(void)
{
    Program program;
    list_loop(&program);
    Bench bench;
    list_bench_init(&bench, &program);
    Cpu *cpu = bench.cpu;
    list_bench_start_timed(&bench, 0, 7, 64, 0, 1);
    list_bench_start_timed(&bench, 1, 5, 5, 0, 1);
    list_bench_start_timed(&bench, 2, 5, 64, 0, 0x1000000);
    for (uint32_t i = 0; i < 80; i++) {
        uint32_t words[8];
        list_bench_step(&bench, words);
        assert(words[0] != CONS32_BUS_WRITE);
    }
    assert(cpu->list.channels[0].error == LIST_INVALID && cpu->list.timed_channel == 0);
    assert(cpu->list.channels[1].error == LIST_LATE);
    assert(cpu->list.channels[2].error == LIST_ENDPOINT);
    for (uint32_t voice = 0; voice < 3; voice++) {
        assert(sound_voice_read(bench.devices, voice, VOICE_FREQ) == 0);
    }
    bench_free(&bench);
}

void test_cpu_list_timing(void)
{
    rom_bound_across_wrap();
    exact_mixed_sample();
    overlap_and_cooldown();
    late_and_invalid();
    rejected_moves_never_present();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
