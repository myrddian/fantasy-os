/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cpu_refresh_test.h"

#include <string.h>

/*
 * Refresh spacing over long mixed programs: a microcode loop of RAM loads, a store, a ROM read
 * and plain words, and a native loop whose prefetch stream shares the bus with its loads. The
 * edge-by-edge machine step and a batched run end in identical CPU and RAM state.
 */

#define EDGES UINT32_C(100000)
#define OP_LOAD 0x0c
#define DATA_WORD UINT32_C(0x40)
#define STORE_WORD UINT32_C(0x200)

static Microinstruction memory_word(uint32_t a, uint32_t m, uint32_t mem, uint32_t dest)
{
    Microinstruction w = to(word(ALU_PASS_L, L_A, a, m), DEST_A, dest);
    w.mem = mem;
    return w;
}

static void microcode_mix(Program *program)
{
    program_init(program);
    emit(program, to(word(ALU_NOT, L_A, 255, M_ZERO), DEST_M_SPACE, 15));
    emit_constant(program, 0, DATA_WORD);
    emit_constant(program, 2, CONS32_ROM_BASE);
    emit_constant(program, 3, STORE_WORD);
    uint32_t loop = emit(program, memory_word(0, M_ZERO, MEM_LOAD, 1));
    emit(program, to(word(ALU_ADD, L_A, 1, M_ONE), DEST_A, 1));
    emit(program, memory_word(3, M_ONE, MEM_STORE, 4));
    emit(program, memory_word(2, M_ZERO, MEM_LOAD, 5));
    emit(program, to(word(ALU_PASS_L, L_A, 1, M_ZERO), DEST_A, 6));
    emit(program, (Microinstruction){.seq = SEQ_JUMP, .cond = COND_ALWAYS, .target = loop});
}

static void native_mix(Program *program)
{
    native_init(program, false, false);
    lit_handler(program);
    add_handler(program);
    jmp_handler(program);
    Microinstruction load = to(word(ALU_PASS_L, L_TOS, 0, M_ZERO), DEST_M_SPACE, DEST_TOS);
    load.mem = MEM_LOAD;
    handler(program, OP_LOAD, native(load));
    halt_handler(program);
}

static void native_code(Bench *bench)
{
    const uint16_t code[] = {SHORT_SLOT(OP_LIT, 0), SHORT_SLOT(OP_LIT, DATA_WORD), OP_LOAD, OP_ADD,
                             LONG_SLOTS(OP_JMP, 2)};
    poke_slots(bench, 0, code, sizeof code / sizeof *code);
    poke(bench, DATA_WORD, 3);
}

/* Steps EDGES edges and checks every refresh edge against the last one. Returns the count. */
static uint32_t spacing(Bench *bench)
{
    uint32_t refreshes = 0;
    uint32_t last = 0;
    for (uint32_t edge = 1; edge <= EDGES; edge++) {
        refresh_edge(bench, true);
        uint32_t age = refresh_age(bench);
        assert(age <= 114);
        if (age == 0) {
            assert(refreshes == 0 || edge - last >= REFRESH_MIN);
            last = edge;
            refreshes++;
        }
    }
    return refreshes;
}

static void batched(Bench *bench)
{
    uint32_t done = 0;
    for (uint32_t chunk = 1; done < EDGES; chunk = chunk * 3 + 1) {
        uint32_t span = chunk < EDGES - done ? chunk : EDGES - done;
        uint32_t clocks = 0, retired = 0;
        (void)cons32_machine_run(bench->cpu, bench->ram, bench->rom, CONS32_RAM_BYTES,
                                 bench->devices, span, 1, &clocks, &retired);
        assert(clocks == span);
        done += span;
    }
}

static void mixed(const Program *program, bool with_native)
{
    Bench step, run;
    refresh_bench(&step, program, 9);
    refresh_bench(&run, program, 9);
    if (with_native) {
        native_code(&step);
        native_code(&run);
    }
    uint32_t refreshes = spacing(&step);
    assert(refreshes >= EDGES / 115);
    uint32_t phase = refresh_cpu(&step)->exec.phase;
    assert(phase != CONS32_HALTED && phase != CONS32_FAULTED);
    batched(&run);
    assert(memcmp(step.cpu, run.cpu, cons32_cpu_size()) == 0);
    assert(memcmp(step.ram, run.ram, CONS32_RAM_BYTES) == 0);
    bench_free(&step);
    bench_free(&run);
}

static void refresh_min_spacing(void)
{
    Program program;
    microcode_mix(&program);
    mixed(&program, false);
    native_mix(&program);
    mixed(&program, true);
}

void test_cpu_refresh_mixed(void)
{
    refresh_min_spacing();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
