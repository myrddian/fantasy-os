/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cpu_list_bus_test.h"

#include "../../hardware/memory/machine_list.h"
#include "list_bus.h"
#include "list_internal.h"
#include "refresh.h"

/*
 * The refresh rule of bus memory v9 on the sequencer's edges (list_bus_edge): a free refresh
 * displaces a normal grant, a forced refresh delays a timed write or a critical PCM refill by one
 * edge inside its service window, and the retired graphics retry (no LOCK_WAIT, no parking).
 */

#define V2_BYTES UINT32_C(53095296)
#define COPY_DESC UINT32_C(0x2000)
#define COPY_DATA UINT32_C(0x3000)
#define COPY_WORDS 16u
#define RING UINT32_C(0x4000)
#define CHANNEL0 (LIST_CONTROL_BASE + 0x100)

static void v2_bench(Bench *bench, const Program *program)
{
    list_bench_init(bench, program);
    free(bench->devices);
    bench->devices = calloc(V2_BYTES, 1);
    assert(bench->devices != NULL);
    assert(cons32_devices_configure(bench->devices, V2_BYTES, CONS32_GRAPHICS_V2, 65536, 16384,
                                    32768, 16777216) == V2_BYTES);
    cons32_devices_reset(bench->devices, CONS32_RAM_BYTES);
    reg_write(bench->devices, IRQ_ENABLE, 0);
    assert(cons32_cpu_configure(bench->cpu, 9) == 1);
}

static uint64_t control(Bench *bench, uint32_t reg, uint32_t value)
{
    Cpu *cpu = bench->cpu;
    ListDeviceView view = machine_list_device_view(cpu, bench->devices, CONS32_RAM_BYTES);
    return list_control_access(&cpu->list, bench->devices, &view, CONS32_BUS_WRITE, CHANNEL0 + reg,
                               value, 15, CONS32_BUS_PROFILE_V5_1);
}

static bool port_idle(const Bench *bench)
{
    uint32_t port[8];
    return cons32_machine_bus_request(bench->cpu, port) == CONS32_BUS_IDLE;
}

static uint32_t glyph_word(Bench *bench, uint32_t index)
{
    uint64_t reply = cons32_video_bus(bench->devices, CONS32_BUS_READ,
                                      CONS32_GLYPH_RAM_BASE + 4 * index, 0, 15, 1);
    assert(reply & CONS32_BUS_READY);
    return (uint32_t)reply;
}

/* Channel 0 copies COPY_WORDS words from RAM to glyph RAM, then jumps back, forever. */
static void start_copy_loop(Bench *bench)
{
    Cpu *cpu = bench->cpu;
    le_write(bench->ram + LIST_WORD, UINT32_C(0x30000000));
    le_write(bench->ram + LIST_WORD + 4, 0);
    le_write(bench->ram + LIST_WORD + 8, UINT32_C(0x70000000));
    le_write(bench->ram + LIST_WORD + 12, 0);
    le_write(bench->ram + COPY_DESC, COPY_DATA);
    le_write(bench->ram + COPY_DESC + 4, CONS32_GLYPH_RAM_BASE);
    le_write(bench->ram + COPY_DESC + 8, COPY_WORDS);
    for (uint32_t i = 0; i < COPY_WORDS; i++) {
        le_write(bench->ram + COPY_DATA + 4 * i, UINT32_C(0xc0de0000) + 7 * i);
    }
    cpu->list.channels[0].config = (ListConfig){
        .list_base = LIST_WORD, .list_count = 2, .desc_base = COPY_DESC, .desc_count = 1,
        .data_base = COPY_DATA, .data_bytes = 4 * COPY_WORDS, .authority = LIST_GRAPHICS,
    };
    assert(control(bench, 0x24, 1) == CONS32_BUS_READY);
}

static void park_program(Program *program)
{
    program_init(program);
    program->control[0] = MICRO_WAIT_IRQ_WORD;
}

static void refresh_displaces_normal(void)
{
    Program program;
    park_program(&program);
    Bench bench;
    v2_bench(&bench, &program);
    Cpu *cpu = bench.cpu;
    cpu->exec.ie = 1;
    cpu->fetch.native_mode = 1;
    assert(list_bench_step(&bench, NULL) == CONS32_RETIRED);
    assert(cpu->exec.phase == CONS32_INTERRUPT_WAIT);
    start_copy_loop(&bench);
    for (uint32_t i = 0; i < 400; i++) {
        list_bench_step(&bench, NULL);
    }
    assert(cpu->list.channels[0].state == LIST_RUNNING);
    /* The next edge presents nothing and would latch the channel's next normal request. */
    for (uint32_t i = 0; i < 8 && !port_idle(&bench); i++) {
        list_bench_step(&bench, NULL);
    }
    assert(port_idle(&bench) && cpu->list.channels[0].phase != LIST_PHASE_WAIT);
    ListRequest next;
    assert(list_request(&cpu->list, 0, &next) && next.priority == LIST_NORMAL);
    uint32_t grants = cpu->list.normal_grants;
    uint32_t channel = cpu->list.normal_channel;

    cpu->refresh_age = REFRESH_MIN - 1;
    assert(list_bench_step(&bench, NULL) == CONS32_ADVANCED);
    assert(cpu->refresh_age == 0 && port_idle(&bench));
    assert(cpu->list.normal_grants == grants && cpu->list.normal_channel == channel);
    assert(list_bench_step(&bench, NULL) == CONS32_ADVANCED);
    assert(cpu->refresh_age == 1);
    list_bench_expect_port(&bench, next.command, next.address, 2);

    /* Two more passes of the copy: every word lands with its value. */
    for (uint32_t i = 0; i < 2000; i++) {
        list_bench_step(&bench, NULL);
        assert(cpu->refresh_age <= REFRESH_MIN + 2);
    }
    assert(cpu->list.channels[0].state == LIST_RUNNING);
    for (uint32_t i = 0; i < COPY_WORDS; i++) {
        assert(glyph_word(&bench, i) == UINT32_C(0xc0de0000) + 7 * i);
    }
    bench_free(&bench);
}

/* Steps until the timed write completes. Returns the clock of its completion edge. */
static uint64_t timed_completion(uint32_t age, uint64_t *eligible)
{
    Program program;
    list_loop(&program);
    Bench bench;
    v2_bench(&bench, &program);
    Cpu *cpu = bench.cpu;
    *eligible = cpu->exec.clocks + 1;
    list_bench_timed(cpu, 0, *eligible);
    cpu->refresh_age = age;
    list_bench_step(&bench, NULL);
    if (age + 1 >= REFRESH_DEADLINE) {
        assert(cpu->refresh_age == 0 && port_idle(&bench));
        list_bench_step(&bench, NULL);
    }
    list_bench_expect_port(&bench, CONS32_BUS_WRITE, VOICE, 2);
    for (uint32_t i = 0; i < 16 && cpu->list.timed_channel != 0; i++) {
        list_bench_step(&bench, NULL);
    }
    assert(cpu->list.timed_channel == 0 && cpu->list.channels[0].error == 0);
    uint64_t done = cpu->exec.clocks;
    bench_free(&bench);
    return done;
}

static void refresh_forced_denies_priority(void)
{
    uint64_t eligible, forced_eligible;
    uint64_t plain = timed_completion(0, &eligible);
    uint64_t forced = timed_completion(REFRESH_DEADLINE - 1, &forced_eligible);
    assert(forced_eligible == eligible && forced == plain + 1);
    /* The public bound: 12 advancing edges from the eligible edge, inclusive. */
    assert(forced - eligible + 1 <= 12);
}

static void stream_bench(Bench *bench)
{
    Program program;
    list_loop(&program);
    v2_bench(bench, &program);
    Cpu *cpu = bench->cpu;
    cpu->list.channels[0].config = (ListConfig){
        .list_base = LIST_WORD, .list_count = 1, .desc_base = COPY_DESC, .desc_count = 1,
        .data_base = RING, .data_bytes = 256, .authority = LIST_SOUND,
    };
    le_write(bench->ram + LIST_WORD, UINT32_C(0x40000000));
    le_write(bench->ram + COPY_DESC, RING);
    le_write(bench->ram + COPY_DESC + 4, 64);
    le_write(bench->ram + COPY_DESC + 8, 0);
    assert(control(bench, 0x24, 1) == CONS32_BUS_READY);
    for (uint32_t i = 0; i < 18; i++) {
        list_bench_step(bench, NULL);
    }
    assert(cpu->list.channels[0].state == LIST_STREAM_BOUND && cpu->list.stream_channel == 1);
}

/* Publishes two words and steps until the first reaches the FIFO. Returns its edge's clock. */
static uint64_t refill_completion(uint32_t age, uint64_t *eligible)
{
    Bench bench;
    stream_bench(&bench);
    Cpu *cpu = bench.cpu;
    ListChannel *channel = &cpu->list.channels[0];
    le_write(bench.ram + RING, UINT32_C(0x01230456));
    assert(control(&bench, 0x48, 2) == CONS32_BUS_READY);
    *eligible = cpu->exec.clocks + 1;
    cpu->refresh_age = age;
    list_bench_step(&bench, NULL);
    if (age + 1 >= REFRESH_DEADLINE) {
        assert(cpu->refresh_age == 0 && port_idle(&bench) && channel->pcm_slot_reserved == 0);
        list_bench_step(&bench, NULL);
    }
    assert(channel->pcm_slot_reserved == 1);
    list_bench_expect_port(&bench, CONS32_BUS_READ, RING, 2);
    for (uint32_t i = 0; i < 16 && sound_pcm_occupancy(bench.devices) == 0; i++) {
        list_bench_step(&bench, NULL);
    }
    assert(sound_pcm_occupancy(bench.devices) == 1 && channel->pcm_head == 1);
    assert(sound_pcm_pop(bench.devices) == UINT32_C(0x01230456));
    uint64_t done = cpu->exec.clocks;
    bench_free(&bench);
    return done;
}

static void refresh_forced_denies_critical(void)
{
    uint64_t eligible, forced_eligible;
    uint64_t plain = refill_completion(0, &eligible);
    uint64_t forced = refill_completion(REFRESH_DEADLINE - 1, &forced_eligible);
    assert(forced_eligible == eligible && forced == plain + 1);
    assert(forced - eligible + 1 <= 12);
}

/* The first and last word of every range of the v9 map, and some device registers. */
static const uint32_t probes[] = {
    0, CONS32_RAM_BYTES - 4, CONS32_RAM_BYTES, 0xeffffffc, 0xf0000000, 0xf004affc, 0xf004b000,
    VOICE, CONS32_VIDEO_BASE, CONS32_VIDEO_BASE + 0x340, 0xf005fffc, 0xf0060000, 0xf00ffffc,
    0xf0100000, 0xf024fffc, 0xf0250000, 0xf0251ffc, 0xf0252000, 0xf02523fc, 0xf0252400, 0xf0253ffc,
    0xf0254000, 0xf0257ffc, 0xf0258000, 0xf025bffc, 0xf025c000, 0xf025fffc, 0xf0260000, 0xf0263ffc,
    0xf0264000, 0xf0264ffc, 0xf0265000, 0xf026fffc, 0xf0270000, 0xf027fffc, 0xf0280000, 0xf029fffc,
    0xf02a0000, 0xf02abffc, 0xf02ac000, 0xf02afffc, 0xf02b0000, 0xf02b7ffc, 0xf02b8000, 0xf02bfffc,
    0xf02c0000, 0xf02ffffc, 0xf0300000, 0xfffdfffc, CONS32_ROM_BASE, 0xfffffffc,
};

/* Every reply the machine's CPU path and both host profiles give for one access. */
static void expect_no_lock_wait(Bench *bench, uint32_t command, uint32_t address, uint32_t waited)
{
    uint8_t *devices = bench->devices;
    if (!machine_device_address(address)) {
        uint64_t reply = cons32_memory_cycle(bench->ram, bench->rom, CONS32_RAM_BYTES, command,
                                             address, 0, 15, waited);
        assert(reply != CONS32_BUS_LOCK_WAIT);
        return;
    }
    const uint32_t profiles[] = {CONS32_BUS_PROFILE_LEGACY, CONS32_BUS_PROFILE_V5_1};
    for (uint32_t p = 0; p < 2; p++) {
        uint64_t reply = address < CONS32_MMIO_END ?
            cons32_devices_bus_profile(devices, command, address, 0, 15, profiles[p]) :
            cons32_video_bus_profile(devices, command, address, 0, 15, waited, profiles[p]);
        assert(reply != CONS32_BUS_LOCK_WAIT);
    }
    uint64_t reply = address < CONS32_MMIO_END ?
        cons32_devices_bus_v8(devices, command, address, 0, 15, false) :
        cons32_video_bus_v8(devices, command, address, 0, 15, waited, false);
    assert(reply != CONS32_BUS_LOCK_WAIT);
}

/* Whether a CPU write answered LOCK_WAIT parks under an eligible timed write. */
static bool lock_wait_parks(uint32_t contract)
{
    Program program;
    list_loop(&program);
    Bench bench;
    v2_bench(&bench, &program);
    Cpu *cpu = bench.cpu;
    assert(cons32_cpu_configure(cpu, contract) == 1);
    cpu->list.graphics_v2 = true;
    cpu->bus = (BusState){.command = CONS32_BUS_WRITE, .address = CONS32_GLYPH_RAM_BASE,
                          .lanes = 15, .purpose = BUS_OWN};
    list_bench_timed(cpu, 0, cpu->exec.clocks + 1);
    ListPcmView pcm = list_pcm_view(&cpu->list, bench.devices);
    uint32_t armed = 0;
    (void)list_bus_edge(cpu, CONS32_BUS_LOCK_WAIT, CONS32_RAM_BYTES, true, &armed, bench.devices,
                        &pcm);
    assert(cpu->bus.command == CONS32_BUS_WRITE && cpu->bus.waited == 1);
    bool parked = list_bus_occupied(cpu);
    bench_free(&bench);
    return parked;
}

static void no_lock_wait_on_v2(void)
{
    Program program;
    list_loop(&program);
    Bench bench;
    v2_bench(&bench, &program);
    for (uint32_t i = 0; i < sizeof probes / sizeof *probes; i++) {
        for (uint32_t waited = 0; waited <= 2; waited++) {
            expect_no_lock_wait(&bench, CONS32_BUS_READ, probes[i], waited);
            expect_no_lock_wait(&bench, CONS32_BUS_WRITE, probes[i], waited);
        }
    }
    bench_free(&bench);
    assert(lock_wait_parks(8));
    assert(!lock_wait_parks(9));
}

void test_cpu_refresh_list(void)
{
    refresh_displaces_normal();
    refresh_forced_denies_priority();
    refresh_forced_denies_critical();
    no_lock_wait_on_v2();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
