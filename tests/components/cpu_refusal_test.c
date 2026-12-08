/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "native_program.h"


#define IRQ_ACK UINT32_C(0xf005a008)
#define IRQ_PENDING UINT32_C(0xf005a000)
#define RAM_SIZE_REG UINT32_C(0xf005d000)

enum {
    OP_LOAD_WORD = 0x0c,
    OP_VECTOR_ON = 0x44,
    OP_CONTROL_OFF = 0x45,
    OP_SET_DSP = 0x34, /* LEAL: 2D is PICK, whose depths above 62 dispatch 0x22D (ADR 0033) */
    OP_PEEK_TOS = 0x46,
    OP_SET_RSP = 0x32,
    OP_POP_RSP = 0x47,
    OP_SET_DS_BASE = 0x30,
    OP_SET_RS_BASE = 0x33,
    CTX_READ_SELECTOR = 30,
    CTX_WRITE_DESTINATION = 29
};

static Microinstruction write_context(uint32_t selector, uint32_t source)
{
    return to(word(ALU_PASS_M, L_A, selector, source), DEST_M_SPACE, CTX_WRITE_DESTINATION);
}

static Microinstruction read_context(uint32_t selector, uint32_t destination)
{
    return to(word(ALU_PASS_M, L_A, selector, CTX_READ_SELECTOR), DEST_A, destination);
}

static Microinstruction load_word(uint32_t l, uint32_t a, uint32_t kind, uint32_t dest)
{
    Microinstruction load = to(word(ALU_PASS_L, l, a, M_ZERO), kind, dest);
    load.mem = MEM_LOAD;
    return load;
}

static void flagged_reply_and_saturation(void)
{
    Program program;
    program_init(&program);
    emit(&program, to(word(ALU_NOT, L_A, 255, M_ZERO), DEST_M_SPACE, 15));
    emit_constant(&program, 1, IRQ_ACK);
    emit_constant(&program, 2, RAM_SIZE_REG);
    emit(&program, write_context(14, M_ZERO));
    uint32_t refused = emit(&program, load_word(L_A, 1, DEST_A, 3));
    emit(&program, read_context(18, 4));
    emit(&program, write_context(11, 15));
    emit(&program, load_word(L_A, 2, DEST_A, 5));
    emit(&program, read_context(18, 6));
    emit(&program, load_word(L_A, 1, DEST_A, 7));
    emit(&program, read_context(11, 8));
    emit(&program, read_context(12, 9));
    emit(&program, read_context(13, 10));
    emit(&program, write_context(11, M_ZERO));

    Bench bench;
    bench_init_profile(&bench, &program, CONS32_BUS_PROFILE_V5_1);
    uint64_t *words = calloc(CONS32_CPU_SNAPSHOT_WORDS, sizeof *words);
    assert(words);
    cons32_cpu_save(bench.cpu, words);
    assert(cons32_cpu_restore(bench.cpu, words) == 1);
    assert(bench_observe(&bench, CONS32_FAULT_CONTROL) == 1);
    /* A peripheral refusal retires on the first response edge, after one issue edge. */
    assert(run_edges(&bench, refused + 2) == refused + 2);
    assert(bench_observe(&bench, CONS32_FAULT_COUNT) == 0);
    assert(bench_observe(&bench, CONS32_MICRO_PC) == refused);
    assert(run_edges(&bench, 1) == 1);
    assert(bench_observe(&bench, CONS32_MICRO_PC) == refused + 1);
    assert(bench_observe(&bench, CONS32_FAULT_COUNT) == 1);
    assert(bench.log[0].response & CONS32_BUS_REFUSED);
    assert(bench.log[0].waited == 0);
    assert(bench_a(&bench, 3) == UINT32_MAX);

    cons32_cpu_save(bench.cpu, words);
    assert(words[41] == 1 && words[42] == 1 && words[43] == IRQ_ACK);
    assert(run_edges(&bench, 100) < 100);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_HALTED);
    assert(bench_a(&bench, 4) == CONS32_REFUSAL_DIRECTION);
    assert(bench_a(&bench, 5) == CONS32_RAM_BYTES && bench_a(&bench, 6) == 0);
    assert(bench_a(&bench, 7) == UINT32_MAX && bench_a(&bench, 8) == UINT32_MAX);
    assert(bench_a(&bench, 9) == IRQ_ACK && bench_a(&bench, 10) == CONS32_REFUSAL_DIRECTION);
    assert(bench_observe(&bench, CONS32_FAULT_COUNT) == 0);
    assert(bench_observe(&bench, CONS32_FAULT_FIRST) == 0);
    assert(bench_observe(&bench, CONS32_FAULT_KIND) == 0);

    assert(cons32_cpu_restore(bench.cpu, words) == 1);
    assert(bench_observe(&bench, CONS32_FAULT_REPLY) == CONS32_REFUSAL_DIRECTION);
    words[46] = 0x108; /* Not a defined cause. */
    assert(cons32_cpu_restore(bench.cpu, words) == 0);
    assert(bench_observe(&bench, CONS32_FAULT_REPLY) == CONS32_REFUSAL_DIRECTION);
    cons32_cpu_reset(bench.cpu);
    assert(bench_observe(&bench, CONS32_BUS_PROFILE) == 1);
    assert(bench_observe(&bench, CONS32_FAULT_CONTROL) == 1);
    assert(bench_observe(&bench, CONS32_FAULT_REPLY) == 0);
    free(words);
    bench_free(&bench);
}

static void native_fixture(Program *program)
{
    native_init(program, true, false);
    lit_handler(program);
    jmp_handler(program);
    halt_handler(program);
    Microinstruction arm = to(word(ALU_PASS_M, L_A, 0, M_ONE), DEST_M_SPACE, DEST_FAULT_VECTOR);
    handler(program, OP_VECTOR_ON, native(arm));
    handler(program, OP_LOAD_WORD, native(load_word(L_TOS, 0, DEST_M_SPACE, DEST_TOS)));
    handler(program, OP_CONTROL_OFF, native(write_context(14, M_ZERO)));
    Microinstruction set_dsp = to(word(ALU_PASS_M, L_A, 0, M_NEXT_WORD), DEST_M_SPACE, DEST_DSP);
    handler(program, OP_SET_DSP, native(set_dsp));
    Microinstruction set_base = to(word(ALU_PASS_M, L_A, 0, M_NEXT_WORD), DEST_M_SPACE, DEST_DS_BASE);
    handler(program, OP_SET_DS_BASE, native(set_base));
    handler(program, OP_PEEK_TOS, native(to(word(ALU_PASS_L, L_TOS, 0, M_ZERO), DEST_A, 3)));
    handler(program, OP_SET_RSP,
            native(to(word(ALU_PASS_M, L_A, 0, M_NEXT_WORD), DEST_M_SPACE, DEST_RSP)));
    handler(program, OP_SET_RS_BASE,
            native(to(word(ALU_PASS_M, L_A, 0, M_NEXT_WORD), DEST_M_SPACE, DEST_RS_BASE)));
    handler(program, OP_POP_RSP, native(to(word(ALU_PASS_M, L_A, 0, M_RPOP), DEST_A, 3)));

    Microinstruction vector = read_context(19, 2);
    vector.seq = SEQ_JUMP;
    vector.target = program->next;
    program->control[7] = mw(vector);
    /* The latest reply is cleared by this accepted explicit transaction. */
    emit(program, load_word(L_A, 255, DEST_A, 6));
    emit(program, read_context(19, 7));
    emit(program, with_seq(word(ALU_PASS_L, L_A, 0, 0), SEQ_HALT));
}

static void run_native_case(const uint16_t *code, uint32_t count, uint32_t expected_address,
                            uint32_t expected_cause)
{
    Program program;
    native_fixture(&program);
    Bench bench;
    bench_init_profile(&bench, &program, CONS32_BUS_PROFILE_V5_1);
    poke_slots(&bench, 0, code, count);
    assert(run_edges(&bench, 120) < 120);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_HALTED);
    assert(bench_observe(&bench, CONS32_FAULT_ADDRESS) == expected_address);
    assert(bench_observe(&bench, CONS32_FAULT_CAUSE) == expected_cause);
    assert(bench_observe(&bench, CONS32_FAULT_COUNT) == (expected_cause != 0));
    assert(bench_observe(&bench, CONS32_FAULT_REPLY) == 0);
    assert(bench_a(&bench, 2) == expected_cause && bench_a(&bench, 7) == expected_cause);
    if (expected_cause != 0) {
        assert(bench_observe(&bench, CONS32_TOS) == expected_address);
    }
    bench_free(&bench);
}

static void strict_vector_and_implicit_refusals(void)
{
    const uint16_t strict[] = {OP_VECTOR_ON, LONG_SLOTS(OP_LIT, IRQ_ACK), OP_LOAD_WORD, OP_HALT};
    const uint16_t ordinary[] = {OP_VECTOR_ON, LONG_SLOTS(OP_LIT, 0x1000000), OP_LOAD_WORD, OP_HALT};
    const uint16_t prefetch[] = {OP_CONTROL_OFF, OP_VECTOR_ON, LONG_SLOTS(OP_JMP, IRQ_ACK)};
    const uint16_t stack_fill[] = {
        OP_CONTROL_OFF, OP_VECTOR_ON, LONG_SLOTS(OP_SET_DS_BASE, IRQ_ACK + 4),
        LONG_SLOTS(OP_SET_DSP, IRQ_ACK), OP_PEEK_TOS, OP_HALT,
    };
    const uint16_t return_pop[] = {
        OP_CONTROL_OFF, OP_VECTOR_ON, LONG_SLOTS(OP_SET_RS_BASE, IRQ_ACK + 4),
        LONG_SLOTS(OP_SET_RSP, IRQ_ACK), OP_POP_RSP, OP_HALT,
    };
    run_native_case(strict, sizeof strict / sizeof *strict, IRQ_ACK, CONS32_REFUSAL_DIRECTION);
    run_native_case(ordinary, sizeof ordinary / sizeof *ordinary, 0x1000000, 0);
    run_native_case(prefetch, sizeof prefetch / sizeof *prefetch, IRQ_ACK, 0);
    run_native_case(stack_fill, sizeof stack_fill / sizeof *stack_fill, IRQ_ACK, 0);
    run_native_case(return_pop, sizeof return_pop / sizeof *return_pop, IRQ_ACK, 0);
}

static void profile_validation(void)
{
    Program program;
    program_init(&program);
    uint64_t indexed = mw(read_context(18, 0));
    program.control[0] = indexed;
    Microinstruction decoded;
    assert(cons32_decode(indexed, &decoded));
    assert(!cons32_decode(mw(read_context(10, 0)), &decoded));
    assert(!cons32_decode(mw(write_context(18, M_ZERO)), &decoded));
    void *cpu = calloc(1, cons32_cpu_size());
    assert(cpu);
    cons32_cpu_init(cpu);
    assert(cons32_cpu_load_program(cpu, program.control, program.dispatch));
    assert(!cons32_cpu_load_program_profile(cpu, program.control, program.dispatch, 0));
    assert(!cons32_cpu_load_program_profile(cpu, program.control, program.dispatch, 2));
    assert(cons32_cpu_load_program_profile(cpu, program.control, program.dispatch, 1));
    assert(cons32_cpu_write_control(cpu, 0, indexed));
    free(cpu);
}

void test_cpu_refusal(void)
{
    profile_validation();
    flagged_reply_and_saturation();
    strict_vector_and_implicit_refusals();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
