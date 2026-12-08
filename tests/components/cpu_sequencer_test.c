/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cpu_test.h"
#include "microword.h"
#include <string.h>

typedef struct {
    uint64_t control[CONS32_CONTROL_WORDS];
    uint16_t dispatch[CONS32_DISPATCH_WORDS];
    void *cpu;
} Fixture;

/* The default microword is PASS_L A0 ZERO with no destination and NEXT. */
static Microinstruction base(void)
{
    return (Microinstruction){.m = M_ZERO, .width = 1};
}

static Microinstruction add(uint32_t a, uint32_t m, uint32_t dest_kind, uint32_t dest)
{
    Microinstruction i = base();
    i.alu = ALU_ADD;
    i.a = a;
    i.m = m;
    i.dest_kind = dest_kind;
    i.dest = dest;
    return i;
}

static Microinstruction seq(uint32_t kind, uint32_t cond, uint32_t target)
{
    Microinstruction i = base();
    i.seq = kind;
    i.cond = cond;
    i.target = target;
    return i;
}

static void fixture_init(Fixture *f)
{
    for (uint32_t i = 0; i < CONS32_CONTROL_WORDS; i++) {
        f->control[i] = MICRO_HALT_WORD;
    }
    for (uint32_t i = 0; i < CONS32_DISPATCH_WORDS; i++) {
        f->dispatch[i] = CONS32_DISPATCH_UNSET;
    }
    if (f->cpu == NULL) {
        f->cpu = calloc(1, cons32_cpu_size());
    }
    assert(f->cpu != NULL);
}

static void fixture_load(Fixture *f)
{
    cons32_cpu_init(f->cpu);
    assert(cons32_cpu_load_program(f->cpu, f->control, f->dispatch) == 1);
}

static void fixture_free(Fixture *f)
{
    free(f->cpu);
}

static uint64_t observe(const Fixture *f, enum cons32_signal signal)
{
    return cons32_cpu_observe(f->cpu, signal);
}

static void expect_fault(Fixture *f, uint32_t fault, uint32_t pc, uint64_t clocks)
{
    for (uint32_t edge = 0; edge < 100 && observe(f, CONS32_PHASE) != CONS32_FAULTED; edge++) {
        cons32_cpu_tick(f->cpu);
    }
    assert(observe(f, CONS32_PHASE) == CONS32_FAULTED);
    assert(observe(f, CONS32_FAULT) == fault);
    assert(observe(f, CONS32_MICRO_PC) == pc);
    assert(observe(f, CONS32_CLOCKS) == clocks);
    assert(cons32_cpu_tick(f->cpu) == CONS32_IDLE);
    assert(observe(f, CONS32_CLOCKS) == clocks);
}

static void straight_line_retires_one_per_edge(void)
{
    Fixture f = {0};
    fixture_init(&f);
    Microinstruction second = add(0, M_ONE, DEST_A, 0);
    second.flags = 1;
    f.control[0] = mw(add(0, M_ONE, DEST_A, 0));
    f.control[1] = mw(second);
    fixture_load(&f);

    assert(cons32_cpu_tick(f.cpu) == CONS32_ADVANCED);
    assert(observe(&f, CONS32_PHASE) == CONS32_EXECUTE);
    assert(cons32_cpu_tick(f.cpu) == CONS32_RETIRED);
    assert(cons32_cpu_tick(f.cpu) == CONS32_RETIRED);
    assert(cons32_cpu_tick(f.cpu) == CONS32_RETIRED);
    assert(observe(&f, CONS32_PHASE) == CONS32_HALTED);
    assert(observe(&f, CONS32_MICRO_PC) == 2);
    assert(observe(&f, CONS32_CLOCKS) == 4);
    assert(cons32_cpu_read_scratch(f.cpu, CONS32_A, 0) == 2);
    assert(observe(&f, CONS32_FLAGS) == 0);
    assert(observe(&f, CONS32_INSTRUCTION) == MICRO_HALT_WORD);
    assert(cons32_cpu_tick(f.cpu) == CONS32_IDLE);
    assert(observe(&f, CONS32_CLOCKS) == 4);
    fixture_free(&f);
}

static void dispatch_call_and_return_bit(void)
{
    Fixture f = {0};
    fixture_init(&f);
    Microinstruction pass = base();
    pass.alu = ALU_PASS_M;
    pass.m = M_ONE;
    pass.dest_kind = DEST_M_SPACE;
    Microinstruction dispatch = seq(SEQ_DISPATCH, COND_ALWAYS, 0x20);
    dispatch.m = 0;
    dispatch.width = 1;
    Microinstruction sub = add(2, M_ONE, DEST_NONE, 0);
    sub.alu = ALU_SUB;
    sub.flags = 1;
    Microinstruction ret = add(2, M_ONE, DEST_A, 2);
    ret.seq = SEQ_RET;
    f.control[0] = mw(pass);
    f.control[1] = mw(dispatch);
    f.control[3] = mw(seq(SEQ_CALL, COND_ALWAYS, 7));
    f.control[4] = mw(sub);
    f.control[5] = mw(seq(SEQ_JUMP, COND_NZ, 2));
    f.control[7] = mw(ret);
    f.dispatch[0x20] = 2;
    f.dispatch[0x21] = 3;
    fixture_load(&f);

    uint32_t retired = 0;
    for (uint32_t edge = 0; edge < 20 && observe(&f, CONS32_PHASE) != CONS32_HALTED; edge++) {
        retired += cons32_cpu_tick(f.cpu) == CONS32_RETIRED;
    }
    assert(observe(&f, CONS32_PHASE) == CONS32_HALTED);
    assert(observe(&f, CONS32_MICRO_PC) == 6);
    assert(observe(&f, CONS32_CLOCKS) == 8);
    assert(retired == 7);
    assert(cons32_cpu_read_scratch(f.cpu, CONS32_A, 2) == 1);
    assert(observe(&f, CONS32_DISPATCH_INDEX) == 0x21);
    assert(observe(&f, CONS32_RETURN_DEPTH) == 0);
    fixture_free(&f);
}

static void boot_program_v1(void)
{
    Fixture f = {0};
    fixture_init(&f);
    Microinstruction deposit = base();
    deposit.alu = ALU_DEPOSIT;
    deposit.m = 0;
    deposit.dest_kind = DEST_M_SPACE;
    deposit.dest = 1;
    deposit.position = 4;
    deposit.width = 3;
    Microinstruction extract = deposit;
    extract.alu = ALU_EXTRACT;
    extract.m = 1;
    extract.dest_kind = DEST_A;
    extract.dest = 1;
    Microinstruction compare = add(1, 0, DEST_NONE, 0);
    compare.alu = ALU_SUB;
    compare.flags = 1;
    Microinstruction fail = base();
    fail.alu = ALU_PASS_M;
    fail.m = M_ONE;
    fail.dest_kind = DEST_A;
    fail.dest = 2;
    f.control[0] = mw(add(0, M_ONE, DEST_A, 0));
    f.control[1] = mw(add(0, M_ONE, DEST_M_SPACE, 0));
    f.control[2] = mw(deposit);
    f.control[3] = mw(extract);
    f.control[4] = mw(compare);
    f.control[5] = mw(seq(SEQ_JUMP, COND_Z, 8));
    f.control[6] = mw(fail);
    f.control[8] = mw(add(1, M_ONE, DEST_A, 2));
    fixture_load(&f);

    const uint32_t expected[] = {0, 1, 2, 3, 4, 5, 8, 9};
    uint32_t seen = 0;
    while (observe(&f, CONS32_PHASE) != CONS32_HALTED) {
        uint32_t pc = (uint32_t)observe(&f, CONS32_MICRO_PC);
        if (cons32_cpu_tick(f.cpu) == CONS32_RETIRED) {
            assert(seen < 8 && pc == expected[seen]);
            seen++;
        }
    }
    assert(seen == 8);
    assert(observe(&f, CONS32_MICRO_PC) == 9);
    assert(observe(&f, CONS32_CLOCKS) == 9);
    assert(cons32_cpu_read_scratch(f.cpu, CONS32_A, 0) == 1);
    assert(cons32_cpu_read_scratch(f.cpu, CONS32_A, 1) == 2);
    assert(cons32_cpu_read_scratch(f.cpu, CONS32_A, 2) == 3);
    assert(cons32_cpu_read_scratch(f.cpu, CONS32_M, 0) == 2);
    assert(cons32_cpu_read_scratch(f.cpu, CONS32_M, 1) == 0x21);
    fixture_free(&f);
}

static void fault_cases(void)
{
    Fixture f = {0};
    fixture_init(&f);
    f.control[0] = mw(seq(SEQ_JUMP, COND_ALWAYS, 4095));
    f.control[4095] = mw(base());
    fixture_load(&f);
    expect_fault(&f, CONS32_PC_OVERFLOW, 4095, 3);

    fixture_init(&f);
    for (uint32_t i = 0; i < 33; i++) {
        f.control[i] = mw(seq(SEQ_CALL, COND_ALWAYS, i + 1));
    }
    fixture_load(&f);
    expect_fault(&f, CONS32_RETURN_OVERFLOW, 32, 34);
    assert(observe(&f, CONS32_RETURN_DEPTH) == 32);

    fixture_init(&f);
    f.control[0] = mw(seq(SEQ_RET, COND_ALWAYS, 0));
    fixture_load(&f);
    expect_fault(&f, CONS32_RETURN_UNDERFLOW, 0, 2);

    fixture_init(&f);
    Microinstruction dispatch = seq(SEQ_DISPATCH, COND_ALWAYS, 0);
    f.control[0] = mw(dispatch);
    fixture_load(&f);
    expect_fault(&f, CONS32_DISPATCH_MISSING, 0, 2);

    fixture_init(&f);
    dispatch.m = M_ONE;
    dispatch.target = 1023;
    f.control[0] = mw(dispatch);
    fixture_load(&f);
    expect_fault(&f, CONS32_DISPATCH_OVERFLOW, 0, 2);

    fixture_init(&f);
    f.control[0] = mw(seq(SEQ_TRAP, COND_ALWAYS, 7));
    fixture_load(&f);
    expect_fault(&f, CONS32_MICRO_TRAP, 0, 2);
    assert(((observe(&f, CONS32_INSTRUCTION) >> 45) & 255) == 7);
    fixture_free(&f);
}

static void faults_suppress_every_effect(void)
{
    Fixture f = {0};
    fixture_init(&f);
    /* A faulting DISPATCH and TRAP write no destination and commit no flags. */
    Microinstruction dispatch = add(0, M_ONE, DEST_A, 0);
    dispatch.seq = SEQ_DISPATCH;
    dispatch.flags = 1;
    dispatch.width = 1;
    f.control[0] = mw(dispatch);
    fixture_load(&f);
    expect_fault(&f, CONS32_DISPATCH_MISSING, 0, 2);
    assert(cons32_cpu_read_scratch(f.cpu, CONS32_A, 0) == 0);
    assert(observe(&f, CONS32_FLAGS) == 0);
    assert(observe(&f, CONS32_DISPATCH_INDEX) == 0);

    /* A false condition falls through, so a conditional TRAP and RET do not fault. */
    fixture_init(&f);
    f.control[0] = mw(seq(SEQ_TRAP, COND_Z, 9));
    f.control[1] = mw(seq(SEQ_RET, COND_C, 0));
    fixture_load(&f);
    for (uint32_t edge = 0; edge < 4; edge++) {
        cons32_cpu_tick(f.cpu);
    }
    assert(observe(&f, CONS32_PHASE) == CONS32_HALTED);
    assert(observe(&f, CONS32_MICRO_PC) == 2);

    /* A false-condition branch at the last address needs the next address. */
    fixture_init(&f);
    f.control[0] = mw(seq(SEQ_JUMP, COND_ALWAYS, 4095));
    f.control[4095] = mw(seq(SEQ_JUMP, COND_Z, 0));
    fixture_load(&f);
    expect_fault(&f, CONS32_PC_OVERFLOW, 4095, 3);
    fixture_free(&f);
}

/* COND tests the flags from before the edge, not the ones the same microword commits. */
static void branch_tests_flags_before_the_edge(void)
{
    Fixture f = {0};
    fixture_init(&f);
    Microinstruction zero = base();
    zero.flags = 1;
    f.control[0] = mw(zero);
    Microinstruction branch = add(0, M_ONE, DEST_A, 0);
    branch.flags = 1;
    branch.seq = SEQ_JUMP;
    branch.cond = COND_Z;
    branch.target = 5;
    f.control[1] = mw(branch);
    f.control[2] = mw(add(1, M_ONE, DEST_A, 1));
    fixture_load(&f);
    for (uint32_t edge = 0; edge < 10; edge++) {
        cons32_cpu_tick(f.cpu);
    }
    assert(observe(&f, CONS32_PHASE) == CONS32_HALTED);
    assert(observe(&f, CONS32_MICRO_PC) == 5);
    assert(observe(&f, CONS32_FLAGS) == 0);
    assert(cons32_cpu_read_scratch(f.cpu, CONS32_A, 0) == 1);
    assert(cons32_cpu_read_scratch(f.cpu, CONS32_A, 1) == 0);
    fixture_free(&f);
}

static void invalid_word_is_rejected(void)
{
    Fixture f = {0};
    fixture_init(&f);
    f.control[0] = mw(add(0, M_ONE, DEST_A, 0));
    fixture_load(&f);
    cons32_cpu_tick(f.cpu);
    cons32_cpu_tick(f.cpu);
    size_t size = cons32_cpu_size();
    unsigned char *before = malloc(size);
    assert(before != NULL);
    memcpy(before, f.cpu, size);
    f.control[5] = UINT64_C(0x6000000000000001);
    assert(cons32_cpu_load_program(f.cpu, f.control, f.dispatch) == 0);
    assert(memcmp(before, f.cpu, size) == 0);
    free(before);
    fixture_free(&f);
}

static void reset_fetches_rewritten_control_word(void)
{
    Fixture f = {0};
    fixture_init(&f);
    fixture_load(&f);
    cons32_cpu_tick(f.cpu);
    assert(cons32_cpu_tick(f.cpu) == CONS32_RETIRED);
    assert(observe(&f, CONS32_PHASE) == CONS32_HALTED);

    uint64_t replacement = mw(add(0, M_ONE, DEST_A, 0));
    assert(cons32_cpu_write_control(f.cpu, 0, replacement));
    assert(!cons32_cpu_write_control(f.cpu, 0, MICRO_HALT_WORD | 1));
    assert(observe(&f, CONS32_INSTRUCTION) == MICRO_HALT_WORD);
    cons32_cpu_reset(f.cpu);
    cons32_cpu_tick(f.cpu);
    assert(observe(&f, CONS32_INSTRUCTION) == replacement);
    assert(cons32_cpu_tick(f.cpu) == CONS32_RETIRED);
    assert(cons32_cpu_read_scratch(f.cpu, CONS32_A, 0) == 1);
    fixture_free(&f);
}

void test_sequencer(void)
{
    straight_line_retires_one_per_edge();
    dispatch_call_and_return_bit();
    boot_program_v1();
    fault_cases();
    faults_suppress_every_effect();
    branch_tests_flags_before_the_edge();
    invalid_word_is_rejected();
    reset_fetches_rewritten_control_word();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
