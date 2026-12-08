/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cpu_list_bus_test.h"

#include "../../hardware/devices/internal.h"
#include "list_internal.h"

#include <string.h>

static void fairness_fixture(Bench *bench, const Program *program)
{
    list_bench_init(bench, program);
    Cpu *cpu = bench->cpu;
    for (uint32_t i = 0; i < LIST_CHANNEL_COUNT; i++) {
        uint32_t base = LIST_WORD + 8 * i;
        le_write(bench->ram + base, 0x70000000);
        cpu->list.channels[i] = (ListChannel){
            .config = {.list_base = base, .list_count = 1},
            .phase = LIST_PHASE_PAIR0, .generation = 1, .state = LIST_ACCEPTED,
        };
    }
}

static void fair_scalar_and_batched(void)
{
    Program program;
    list_loop(&program);
    Bench scalar, batch;
    fairness_fixture(&scalar, &program);
    fairness_fixture(&batch, &program);

    for (uint32_t grant = 0; grant < 36; grant++) {
        uint32_t words[8], channel = (grant / 8) % 4;
        assert(list_bench_step(&scalar, words) == CONS32_RETIRED && words[0] == CONS32_BUS_IDLE);
        assert(list_bench_step(&scalar, words) == CONS32_RETIRED && words[5] == channel + 2 && words[7] == 0);
        assert(list_bench_step(&scalar, words) == CONS32_RETIRED && words[5] == channel + 2 && words[7] == 1);
    }
    uint32_t retired, clocks;
    for (uint32_t i = 0; i < 4; i++) {
        assert(cons32_machine_run(batch.cpu, batch.ram, batch.rom, CONS32_RAM_BYTES, batch.devices,
                                   27, 1, &clocks, &retired) == CONS32_RETIRED);
        assert(clocks == 27 && retired == 27);
    }
    Cpu *a = scalar.cpu, *b = batch.cpu;
    assert(a->exec.clocks == 109 && b->exec.clocks == 109);
    assert(a->idle.empty == 1 && b->idle.empty == 1);
    assert(memcmp(&a->list, &b->list, sizeof(a->list)) == 0);
    assert(memcmp(scalar.devices, batch.devices, CONS32_DEVICE_BYTES) == 0);
    bench_free(&batch);
    bench_free(&scalar);
}

static void ready_urgent(Cpu *cpu)
{
    cpu->list.channels[1] = (ListChannel){
        .config = {.list_base = LIST_WORD, .list_count = 2, .authority = LIST_SOUND | 0x100},
        .phase = LIST_PHASE_DECODE, .generation = 1, .state = LIST_RUNNING,
        .pair = {UINT32_C(0x1005b400), 0x123456}, .flags = LIST_WAIT_URGENT,
    };
}

static void own_and_prefetch_priority(void)
{
    Program program;
    program_init(&program);
    emit(&program, (Microinstruction){.alu = ALU_PASS_L, .mem = MEM_LOAD});
    emit(&program, (Microinstruction){.seq = SEQ_JUMP, .cond = COND_ALWAYS, .target = 1});
    Bench bench;
    list_bench_init(&bench, &program);
    Cpu *cpu = bench.cpu;
    cpu->fetch.native_mode = 1;
    cpu->fetch.npc = 0x2000;
    ready_urgent(cpu);

    assert(list_bench_step(&bench, NULL) == CONS32_ADVANCED);
    list_bench_expect_port(&bench, CONS32_BUS_READ, 0, 1);
    assert(list_bench_step(&bench, NULL) == CONS32_ADVANCED);
    assert(list_bench_step(&bench, NULL) == CONS32_RETIRED);
    list_bench_expect_port(&bench, CONS32_BUS_WRITE, VOICE, 3);
    uint32_t words[8];
    assert(list_bench_step(&bench, words) == CONS32_RETIRED && words[5] == 3);
    list_bench_expect_port(&bench, CONS32_BUS_READ, 0x2000, 1);
    bench_free(&bench);
}

static void timed_move_waits_for_rom(void)
{
    Program program;
    program_init(&program);
    emit(&program, (Microinstruction){.alu = ALU_PASS_L, .mem = MEM_LOAD});
    Bench bench;
    list_bench_init(&bench, &program);
    Cpu *cpu = bench.cpu;
    cpu->exec.a[0] = CONS32_ROM_BASE;
    assert(list_bench_step(&bench, NULL) == CONS32_ADVANCED);
    list_bench_timed(cpu, 0, 3);
    uint32_t words[8];
    for (uint32_t offset = 0; offset < 2; offset++) {
        assert(list_bench_step(&bench, words) == CONS32_ADVANCED);
        assert(words[1] == CONS32_ROM_BASE && words[4] == offset && words[5] == 1);
        assert(words[7] == 0);
    }
    assert(list_bench_step(&bench, words) == CONS32_RETIRED);
    assert(words[1] == CONS32_ROM_BASE && words[4] == 2 && words[5] == 1 && words[7] == 1);
    assert(list_bench_step(&bench, words) == CONS32_RETIRED);
    assert(words[1] == VOICE && words[5] == 2 && words[7] == 1 && cpu->exec.clocks == 6);
    assert(cpu->exec.phase == CONS32_HALTED && cpu->list.timed_channel == 0);
    bench_free(&bench);
}

static void unfinished_list_freezes(void)
{
    Program program;
    program_init(&program);
    emit(&program, (Microinstruction){0});
    Bench bench;
    list_bench_init(&bench, &program);
    Cpu *cpu = bench.cpu;
    cpu->list.channels[0] = (ListChannel){
        .config = {.list_base = LIST_WORD, .list_count = 1},
        .phase = LIST_PHASE_PAIR0, .generation = 1, .state = LIST_ACCEPTED,
    };
    assert(list_bench_step(&bench, NULL) == CONS32_RETIRED);
    uint32_t words[8];
    assert(list_bench_step(&bench, words) == CONS32_RETIRED);
    assert(words[1] == LIST_WORD && words[5] == 2 && words[7] == 0);
    assert(list_bench_step(&bench, words) == CONS32_IDLE);
    assert(words[0] == 0 && words[5] == 0 && words[7] == 0);
    assert(cpu->list.channels[0].phase == LIST_PHASE_PAIR0 && cpu->list_bus.waited == 1);
    list_bench_expect_port(&bench, CONS32_BUS_READ, LIST_WORD, 2);
    cons32_cpu_reset(cpu);
    assert(!cpu->list_bus.enabled);
    list_bench_expect_port(&bench, CONS32_BUS_IDLE, 0, 0);
    bench_free(&bench);
}

void test_cpu_list_schedule(void)
{
    fair_scalar_and_batched();
    own_and_prefetch_priority();
    timed_move_waits_for_rom();
    unfinished_list_freezes();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
