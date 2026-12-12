/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cpu_list_gfx2_test.h"

/* The joint CPU and device check, cons32_machine_state_valid (snapshot format v19, Restore):
 * agreement, the long bank access (ruling H6), the stage record and each channel's next beat. */

#define COMMIT_REG VIDEO_REG(0x30c)
#define LONG_ACCESS_WORD 18
#define LIST_BANK UINT32_C(0xf0264000)
#define SCENE_PALETTE_WINDOW UINT32_C(0xf0258000)
#define STAGE_CHANNEL_WORD 260
#define STAGE_GENERATION_WORD 261
#define STAGE_COVERAGE_WORD 270
#define STAGE_VALUES_WORD 284

static uint8_t *v2_array(void)
{
    uint8_t *devices = calloc(V2_BYTES, 1);
    assert(devices != NULL);
    assert(cons32_devices_configure(devices, V2_BYTES, CONS32_GRAPHICS_V2, 65536, 16384, 32768,
                                    16777216) == V2_BYTES);
    cons32_devices_reset(devices, CONS32_RAM_BYTES);
    return devices;
}

static uint32_t joint(const Bench *bench, const uint8_t *devices)
{
    return cons32_machine_state_valid(bench->cpu, devices, CONS32_RAM_BYTES);
}

static void agreement(void)
{
    Bench bench;
    video_list_bench(&bench);
    uint8_t *v2 = v2_array();
    assert(joint(&bench, bench.devices) == 1);
    assert(joint(&bench, v2) == 0);
    assert(cons32_cpu_configure(bench.cpu, 9) == 1);
    assert(joint(&bench, v2) == 1);
    assert(joint(&bench, bench.devices) == 0);
    free(v2);
    bench_free(&bench);
}

static uint32_t long_access(const uint8_t *devices)
{
    return le_read(devices + CONS32_V2_GFX_WORDS_OFFSET + 4 * LONG_ACCESS_WORD);
}

static void set_long_access(uint8_t *devices, uint32_t value)
{
    le_write(devices + CONS32_V2_GFX_WORDS_OFFSET + 4 * LONG_ACCESS_WORD, value);
}

/* A V2 machine whose CPU write to the list bank was first presented inside a copy window: it
 * has waited one edge of its two, with word 18 set. */
static void v2_bank_write_in_flight(Bench *bench)
{
    v2_bench(bench);
    Cpu *cpu = bench->cpu;
    assert(cons32_cpu_configure(cpu, 9) == 1);
    assert(video_list_cpu_write(bench, COMMIT_REG, 1) == CONS32_BUS_READY);
    video_list_begin_write(bench, LIST_BANK, UINT32_C(0x12345678));
    for (uint32_t i = 0; i < 8 && !(cpu->bus.command == CONS32_BUS_WRITE && cpu->bus.waited == 1);
         i++) {
        assert(list_bench_step(bench, NULL) != CONS32_TRAPPED);
    }
    assert(cpu->bus.command == CONS32_BUS_WRITE && cpu->bus.address == LIST_BANK);
    assert(cpu->bus.waited == 1 && long_access(bench->devices) == 1);
}

static void long_access_forgeries(Bench *bench)
{
    Cpu *cpu = bench->cpu;
    BusState saved = cpu->bus;
    cpu->bus = (BusState){0};
    assert(joint(bench, bench->devices) == 0);
    set_long_access(bench->devices, 0);
    assert(joint(bench, bench->devices) == 1);
    set_long_access(bench->devices, 1);
    cpu->bus = saved;
    cpu->bus.address = SCENE_PALETTE_WINDOW;
    assert(joint(bench, bench->devices) == 0);
    set_long_access(bench->devices, 0);
    assert(joint(bench, bench->devices) == 1);
    set_long_access(bench->devices, 1);
    /* An access with word 18 completes on its third presentation, so it waits one or two edges. */
    const uint32_t waits[] = {0, 1, 2, 3};
    for (uint32_t i = 0; i < 4; i++) {
        cpu->bus = saved;
        cpu->bus.waited = waits[i];
        assert(joint(bench, bench->devices) == (waits[i] == 1 || waits[i] == 2 ? 1u : 0u));
    }
    /* The banks are not sequencer endpoints, so a list request there cannot own word 18. */
    cpu->bus = (BusState){0};
    cpu->list_bus.request = (ListRequest){
        .command = CONS32_BUS_WRITE, .address = LIST_BANK, .lanes = 15,
        .generation = cpu->list.channels[0].generation, .phase = LIST_PHASE_COPY_WRITE};
    cpu->list_bus.waited = 1;
    assert(joint(bench, bench->devices) == 0);
    cpu->list_bus.request = (ListRequest){0};
    cpu->list_bus.waited = 0;
    cpu->bus = saved;
}

static void long_access_owner(void)
{
    Bench bench;
    v2_bank_write_in_flight(&bench);
    assert(joint(&bench, bench.devices) == 1);
    long_access_forgeries(&bench);
    assert(joint(&bench, bench.devices) == 1);
    for (uint32_t i = 0; i < 4 && ((Cpu *)bench.cpu)->bus.command != CONS32_BUS_IDLE; i++) {
        assert(list_bench_step(&bench, NULL) != CONS32_TRAPPED);
    }
    assert(long_access(bench.devices) == 0);
    assert(joint(&bench, bench.devices) == 1);
    bench_free(&bench);
}

/* A GRAPHICS channel stopped before the write beat of a COPY to target, checked with its own V1
 * array and then, under contract 9, with a V2 array. */
static void copy_beat(uint32_t target, bool valid_v2)
{
    Bench bench;
    video_list_bench(&bench);
    uint8_t *v2 = v2_array();
    start_copy_from(&bench, target, 8, 0);
    const ListChannel *job = video_list_channel(&bench, 0);
    for (uint32_t i = 0; i < 128 && job->phase != LIST_PHASE_COPY_WRITE; i++) {
        assert(list_bench_step(&bench, NULL) != CONS32_TRAPPED);
    }
    assert(job->phase == LIST_PHASE_COPY_WRITE && job->desc[1] == target);
    assert(joint(&bench, bench.devices) == 1);
    assert(cons32_cpu_configure(bench.cpu, 9) == 1);
    assert(joint(&bench, v2) == (valid_v2 ? 1u : 0u));
    free(v2);
    bench_free(&bench);
}

static void next_beat_endpoints(void)
{
    copy_beat(CONS32_GFX_BASE, false);
    copy_beat(CONS32_GLYPH_MAP_BASE, true);
}

static void stage_word(uint8_t *devices, uint32_t word, uint32_t value)
{
    le_write(devices + CONS32_V2_SEQ_DEVICE_OFFSET + 4 * word, value);
}

/* The stage record is checked against the channels on a V2 pair too: a record owned by a
 * channel that is not running is refused. */
static void stage_record(void)
{
    Bench bench;
    video_list_bench(&bench);
    assert(cons32_cpu_configure(bench.cpu, 9) == 1);
    uint8_t *v2 = v2_array();
    stage_word(v2, STAGE_CHANNEL_WORD, 1);
    stage_word(v2, STAGE_GENERATION_WORD, 1);
    stage_word(v2, STAGE_VALUES_WORD + 8, 1);
    stage_word(v2, STAGE_COVERAGE_WORD, 1u << 8);
    assert(cons32_devices_valid(v2) == 1);
    assert(joint(&bench, v2) == 0);
    stage_word(v2, STAGE_CHANNEL_WORD, 0);
    stage_word(v2, STAGE_GENERATION_WORD, 0);
    stage_word(v2, STAGE_VALUES_WORD + 8, 0);
    stage_word(v2, STAGE_COVERAGE_WORD, 0);
    assert(joint(&bench, v2) == 1);
    free(v2);
    bench_free(&bench);
}

void test_cpu_machine_valid(void)
{
    agreement();
    long_access_owner();
    next_beat_endpoints();
    stage_record();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
