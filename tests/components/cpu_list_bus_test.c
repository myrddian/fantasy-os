/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cpu_list_bus_test.h"

#include "../../hardware/devices/video_blit.h"

#define SCRATCH UINT32_C(0xf0260000)
#define FB640 UINT32_C(0xf0000000)
#define COPY_VALUE UINT32_C(0xe13579bd)

static uint32_t blit_fill(Bench *bench, uint32_t address)
{
    uint8_t *devices = bench->devices;
    if (address == FB640) {
        video_extension_write(devices, VIDEO_BUFFER_ACTIVE, 1);
    }
    video_extension_write(devices, VIDEO_BLIT_DST, address);
    video_extension_write(devices, VIDEO_BLIT_DST_STRIDE, address == FB640 ? 0 : 4);
    video_extension_write(devices, VIDEO_BLIT_SIZE, 0x00010004);
    video_extension_write(devices, VIDEO_BLIT_COLOR, 0x5a);
    assert(video_blit_start(devices, VIDEO_BLIT_FILL) == CONS32_BUS_READY);
    assert(video_blit_status_busy(devices));
    uint32_t relative = 0;
    enum video_surface surface = video_surface_resolve(devices, address, &relative);
    return video_surface_region(surface).offset + relative;
}

static void locked_store(uint32_t address)
{
    Program program;
    program_init(&program);
    emit(&program, (Microinstruction){.alu = ALU_PASS_L, .mem = MEM_STORE});
    Bench bench;
    list_bench_init(&bench, &program);
    Cpu *cpu = bench.cpu;
    uint32_t surface = blit_fill(&bench, address);
    cpu->exec.a[0] = address;
    cpu->exec.m[0] = COPY_VALUE;
    assert(list_bench_step(&bench, NULL) == CONS32_ADVANCED);
    list_bench_expect_port(&bench, CONS32_BUS_WRITE, address, 1);

    list_bench_timed(cpu, 0, cpu->exec.clocks + 1);
    uint32_t words[8];
    if (address != FB640) {
        assert(list_bench_step(&bench, words) == CONS32_ADVANCED);
        assert(words[5] == 1 && words[4] == 0 && words[7] == 0);
        list_bench_expect_port(&bench, CONS32_BUS_WRITE, address, 1);
    }
    /* The certified wait happens before the device retires its fill on this same edge. */
    video_extension_write(bench.devices, VIDEO_BLIT_REMAINING, 1);
    assert(list_bench_step(&bench, words) == CONS32_ADVANCED);
    assert(words[1] == address && words[5] == 1 && words[6] == 0 && words[7] == 2);
    assert(le_read(bench.devices + surface) == 0x5a5a5a5a);
    list_bench_expect_port(&bench, CONS32_BUS_WRITE, VOICE, 2);
    uint32_t logical_address, data, lanes, waited;
    assert(cons32_cpu_bus_request(cpu, &logical_address, &data, &lanes, &waited) ==
           CONS32_BUS_WRITE);
    assert(logical_address == address && data == COPY_VALUE && lanes == 15);
    assert(waited == (address == FB640 ? 1u : 2u));
    /* Block word 5,552 bit 0: a CPU request parked behind the list request. Only contract 8. */
    snapshot_contract_9_refuses(&bench, 5552, 3);
    list_snapshot_replay(&bench, 1);
    assert(le_read(bench.devices + surface) == 0x5a5a5a5a);
    list_bench_expect_port(&bench, CONS32_BUS_WRITE, address, 1);
    assert(list_bench_step(&bench, words) == CONS32_RETIRED);
    assert(words[4] == waited + 1 && words[5] == 1 && words[7] == 1);
    assert(le_read(bench.devices + surface) == COPY_VALUE);
    assert(list_bench_step(&bench, NULL) == CONS32_RETIRED);
    assert(list_bench_step(&bench, words) == CONS32_IDLE);
    assert(words[0] == 0 && words[5] == 0 && words[7] == 0);
    bench_free(&bench);
}

static void cancel_parked_prefetch(bool waitirq)
{
    Program program;
    program_init(&program);
    emit(&program, (Microinstruction){0});
    emit(&program, (Microinstruction){.alu = ALU_PASS_M, .m = M_FOUR,
                                      .dest_kind = DEST_M_SPACE, .dest = DEST_NPC});
    if (waitirq) {
        program.control[1] = MICRO_WAIT_IRQ_WORD;
    }
    Bench bench;
    list_bench_init(&bench, &program);
    Cpu *cpu = bench.cpu;
    (void)blit_fill(&bench, FB640);
    cpu->exec.ie = 1;
    cpu->fetch.native_mode = 1;
    cpu->fetch.npc = FB640;
    cpu->bus = (BusState){.command = CONS32_BUS_READ, .address = FB640, .lanes = 15,
                          .purpose = BUS_PREFETCH};
    list_bench_timed(cpu, 2, 2);
    uint32_t words[8];
    assert(list_bench_step(&bench, words) == CONS32_RETIRED && words[7] == 2);
    list_bench_expect_port(&bench, CONS32_BUS_WRITE, VOICE, 4);
    assert(cpu->bus.purpose == BUS_PREFETCH && cpu->bus.address == FB640);
    assert(list_bench_step(&bench, words) == CONS32_RETIRED);
    assert(words[1] == VOICE && words[5] == 4 && words[7] == 1);
    assert(cpu->list.timed_channel == 0);
    if (waitirq) {
        assert(cpu->exec.phase == CONS32_INTERRUPT_WAIT && cpu->bus.command == CONS32_BUS_IDLE);
    } else {
        list_bench_expect_port(&bench, CONS32_BUS_READ, 4, 1);
    }
    bench_free(&bench);
}

static void denied_spill_preserves_cursor(void)
{
    Program program;
    program_init(&program);
    emit(&program, (Microinstruction){.alu = ALU_PASS_L, .mem = MEM_LOAD, .dest_kind = DEST_A,
                                      .dest = 1});
    Bench bench;
    list_bench_init(&bench, &program);
    Cpu *cpu = bench.cpu;
    cpu->exec.a[0] = 0x2000;
    cpu->stack.dsp = 0x2000;
    cpu->stack.ds_base = 0x2008;
    cpu->stack.count = 2;
    cpu->stack.entries[stack_slot(&cpu->stack, 0)] = 5;
    cpu->stack.entries[stack_slot(&cpu->stack, 1)] = 6;
    list_bench_timed(cpu, 0, 2);
    assert(list_bench_step(&bench, NULL) == CONS32_ADVANCED);
    assert(cpu->stack.write_back == WRITE_BACK_PENDING && cpu->stack.count == 2);
    list_bench_expect_port(&bench, CONS32_BUS_WRITE, VOICE, 2);
    assert(list_bench_step(&bench, NULL) == CONS32_ADVANCED);
    assert(cpu->stack.write_back == WRITE_BACK_ACTIVE && cpu->stack.count == 2);
    list_bench_expect_port(&bench, CONS32_BUS_WRITE, 0x2004, 1);
    assert(list_bench_step(&bench, NULL) == CONS32_ADVANCED);
    assert(list_bench_step(&bench, NULL) == CONS32_ADVANCED);
    assert(le_read(bench.ram + 0x2004) == 6);
    list_bench_expect_port(&bench, CONS32_BUS_WRITE, 0x2000, 1);
    bench_free(&bench);
}

static void ram_copy_snoops_before_cpu(void)
{
    Program program;
    program_init(&program);
    emit(&program, (Microinstruction){.alu = ALU_PASS_M, .m = M_TOS, .dest_kind = DEST_A,
                                      .dest = 0});
    Bench bench;
    list_bench_init(&bench, &program);
    Cpu *cpu = bench.cpu;
    cpu->stack.dsp = 0x2000;
    cpu->stack.ds_base = 0x2004;
    cpu->stack.count = 1;
    cpu->stack.entries[stack_slot(&cpu->stack, 0)] = 41;
    cpu->fetch.npc = 0x2000;
    cpu->fetch.native_mode = 1;
    cpu->fetch.queued = 1;
    cpu->fetch.words[0] = 51;
    cpu->list.channels[0] = (ListChannel){
        .config = {.list_base = LIST_WORD, .list_count = 3, .data_base = 0x2000, .data_bytes = 4,
                   .authority = LIST_GRAPHICS, .graphics_base = SCRATCH, .graphics_bytes = 4},
        .phase = LIST_PHASE_COPY_WRITE, .generation = 1, .state = LIST_RUNNING,
        .desc = {0x2000, SCRATCH, 1, 1}, .copy_word = COPY_VALUE,
    };
    assert(list_request(&cpu->list, 0, &cpu->list_bus.request));
    cpu->list_bus.waited = 1;
    uint32_t words[8];
    assert(list_bench_step(&bench, words) == CONS32_RETIRED && words[5] == 2 && words[7] == 1);
    assert(cpu->exec.a[0] == COPY_VALUE && le_read(bench.ram + 0x2000) == COPY_VALUE);
    assert(cpu->fetch.queued == 0 && cpu->fetch.words[0] == 0);
    list_bench_expect_port(&bench, CONS32_BUS_READ, 0x2000, 1);
    bench_free(&bench);
}

static void locked_list_read_fails(void)
{
    Program program;
    list_loop(&program);
    Bench bench;
    list_bench_init(&bench, &program);
    Cpu *cpu = bench.cpu;
    (void)blit_fill(&bench, SCRATCH);
    cpu->list.channels[0] = (ListChannel){
        .config = {.list_base = LIST_WORD, .list_count = 1, .data_base = 0x2000, .data_bytes = 4,
                   .authority = LIST_GRAPHICS, .graphics_base = SCRATCH, .graphics_bytes = 4},
        .phase = LIST_PHASE_COPY_READ, .generation = 1, .state = LIST_RUNNING,
        .desc = {0x2000, SCRATCH, 1, 1},
    };
    assert(list_bench_step(&bench, NULL) == CONS32_RETIRED);
    list_bench_expect_port(&bench, CONS32_BUS_READ, SCRATCH, 2);
    uint32_t words[8];
    assert(list_bench_step(&bench, words) == CONS32_RETIRED);
    assert(words[4] == 0 && words[7] == 0);
    assert(list_bench_step(&bench, words) == CONS32_RETIRED);
    assert(words[4] == 1 && words[5] == 2 && words[6] == UINT32_MAX);
    assert(words[7] == (CONS32_REFUSAL_LOCKED << 8 | 5));
    assert(cpu->list.channels[0].state == LIST_ERROR &&
           cpu->list.channels[0].error == LIST_ENDPOINT);
    assert(le_read(bench.ram + 0x2000) == 0 && cpu->exec.fault_count == 0);
    bench_free(&bench);
}

static void frozen_terminal_request(void)
{
    Program program;
    program_init(&program);
    program.control[0] = MICRO_HALT_WORD;
    Bench bench;
    bench_init(&bench, &program);
    cons32_machine_seq_reset(bench.cpu, bench.devices);
    Cpu *cpu = bench.cpu;
    cpu->list.channels[0].config = (ListConfig){.list_base = LIST_WORD, .list_count = 1};
    const ListDeviceView view = {.ram_bytes = CONS32_RAM_BYTES};
    assert(list_control_access(&cpu->list, bench.devices, &view, CONS32_BUS_WRITE,
                               LIST_CONTROL_BASE + 0x124, 1, 15, CONS32_BUS_PROFILE_V5_1) ==
           CONS32_BUS_READY);
    assert(list_bench_step(&bench, NULL) == CONS32_ADVANCED);
    list_bench_expect_port(&bench, CONS32_BUS_READ, LIST_WORD, 2);
    assert(list_bench_step(&bench, NULL) == CONS32_RETIRED);
    assert(cpu->exec.phase == CONS32_HALTED && cpu->list_bus.waited == 1);
    list_snapshot_replay(&bench, 3);
    list_bench_expect_port(&bench, CONS32_BUS_READ, LIST_WORD, 2);
    bench_free(&bench);
}

void test_cpu_list_bus(void)
{
    frozen_terminal_request();
    locked_store(FB640);
    locked_store(SCRATCH);
    cancel_parked_prefetch(false);
    cancel_parked_prefetch(true);
    denied_spill_preserves_cursor();
    ram_copy_snoops_before_cpu();
    locked_list_read_fails();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
