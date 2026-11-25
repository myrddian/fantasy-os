#include "cpu_test.h"
#include "microword.h"
#include <string.h>

#define STACK_BASE UINT32_C(0x3F0000)
#define STACK_LIMIT UINT32_C(0x300000)
#define PROGRAM_START 8u

static const uint64_t READY = CONS32_BUS_READY;

static Microinstruction word(uint32_t alu, uint32_t l, uint32_t a, uint32_t m)
{
    return (Microinstruction){.alu = alu, .l = l, .a = a, .m = m};
}

static Microinstruction to(Microinstruction w, uint32_t dest_kind, uint32_t dest)
{
    w.dest_kind = dest_kind;
    w.dest = dest;
    return w;
}

static Microinstruction with_stack(Microinstruction w, uint32_t stack)
{
    w.stack = stack;
    return w;
}

static Microinstruction deposit_ones(uint32_t position, uint32_t width, uint32_t dest)
{
    Microinstruction w = word(ALU_DEPOSIT, L_A, 0, 15);
    w.position = position;
    w.width = width;
    return to(w, DEST_M_SPACE, dest);
}

/*
 * Vectors 1-7 hold HALT. Address 0 jumps to the prelude at 8, which makes M15 all ones and sets
 * DS_LIMIT to the field (position, width) of ones, DS_BASE and DSP to 0x3F0000. The prelude
 * retires on edges 2 to 6.
 */
static void prelude(Program *program, uint32_t limit_position, uint32_t limit_width)
{
    program_init(program);
    program->control[0] = mw((Microinstruction){.seq = SEQ_JUMP, .target = PROGRAM_START});
    program->next = PROGRAM_START;
    emit(program, to(word(ALU_NOT, L_A, 255, M_ZERO), DEST_M_SPACE, 15));
    emit(program, deposit_ones(limit_position, limit_width, DEST_DS_LIMIT));
    emit(program, deposit_ones(16, 6, DEST_DS_BASE));
    emit(program, deposit_ones(16, 6, DEST_DSP));
}

static Microinstruction push_m(uint32_t m)
{
    return with_stack(to(word(ALU_PASS_M, L_A, 0, m), DEST_M_SPACE, DEST_TOS), STACK_PUSH);
}

static Microinstruction push_a(uint32_t a)
{
    return with_stack(to(word(ALU_PASS_L, L_A, a, M_ZERO), DEST_M_SPACE, DEST_TOS), STACK_PUSH);
}

static Microinstruction add_nos_tos_pop(void)
{
    return with_stack(to(word(ALU_ADD, L_NOS, 0, M_TOS), DEST_M_SPACE, DEST_TOS), STACK_POP);
}

static void stack_push_pop_basic(void)
{
    Program program;
    prelude(&program, 20, 2);
    emit(&program, push_m(M_ONE));
    emit(&program, push_m(M_ONE));
    emit(&program, add_nos_tos_pop());
    Bench bench;
    bench_init(&bench, &program);

    run_edges(&bench, 100);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_HALTED);
    assert(bench_observe(&bench, CONS32_CLOCKS) == 10);
    assert(bench_observe(&bench, CONS32_DS_LIMIT) == STACK_LIMIT);
    assert(bench_observe(&bench, CONS32_DS_BASE) == STACK_BASE);
    assert(bench_observe(&bench, CONS32_TOS) == 2);
    assert(bench_observe(&bench, CONS32_NOS) == 0);
    assert(bench_observe(&bench, CONS32_DSP) == 0x3EFFFC);
    assert(bench_observe(&bench, CONS32_BUFFERED) == 1);
    assert(bench.logged == 0);
    bench_free(&bench);
}

/* Pushes 100, 99, ..., 1, pops 99 of them into A5, then adds the last TOS without popping. */
static void deep_push_spills_and_refills(void)
{
    Program program;
    prelude(&program, 20, 2);
    emit_constant(&program, 2, 100);
    emit_constant(&program, 1, 99);
    uint32_t push_loop = emit(&program, push_a(2));
    Microinstruction count = to(word(ALU_SUB, L_A, 2, M_ONE), DEST_A, 2);
    count.flags = 1;
    emit(&program, count);
    emit(&program, (Microinstruction){.seq = SEQ_JUMP, .cond = COND_NZ, .target = push_loop});
    uint32_t pop_loop =
        emit(&program, with_stack(to(word(ALU_ADD, L_A, 5, M_TOS), DEST_A, 5), STACK_POP));
    count.a = 1;
    count.dest = 1;
    emit(&program, count);
    emit(&program, (Microinstruction){.seq = SEQ_JUMP, .cond = COND_NZ, .target = pop_loop});
    emit(&program, to(word(ALU_ADD, L_A, 5, M_TOS), DEST_A, 5));
    Bench bench;
    bench_init(&bench, &program);

    run_edges(&bench, 5000);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_HALTED);
    assert(bench_a(&bench, 5) == 5050);
    assert(bench_observe(&bench, CONS32_DSP) == 0x3EFFFC);
    assert(bench_observe(&bench, CONS32_BUFFERED) == 1);
    assert(bench_observe(&bench, CONS32_TOS) == 100);

    BusEvent events[40];
    assert(bench_ready(&bench, CONS32_BUS_WRITE, events, 40) == 36);
    for (uint32_t i = 0; i < 36; i++) {
        assert(events[i].address == 0x3EFFFC - 4 * i);
        assert(events[i].data == 100 - i);
        assert(events[i].lanes == 0xF);
    }
    assert(bench_ready(&bench, CONS32_BUS_READ, events, 40) == 36);
    for (uint32_t i = 0; i < 36; i++) {
        assert(events[i].address == 0x3EFF70 + 4 * i);
        assert((uint32_t)events[i].response == 65 + i);
    }
    for (uint32_t i = 0; i < 36; i++) {
        uint32_t home = 0x3EFF70 + 4 * i;
        assert(bench.ram[home] == 65 + i);
    }
    bench_free(&bench);
}

typedef struct {
    uint64_t signals[CONS32_IR_ADDRESS + 1];
    uint32_t a[CONS32_A_WORDS], m[CONS32_M_WORDS];
} Visible;

static void capture(const Bench *bench, Visible *out)
{
    for (uint32_t s = 0; s <= CONS32_IR_ADDRESS; s++) {
        bool moves = s == CONS32_MICRO_PC || s == CONS32_CLOCKS || s == CONS32_INSTRUCTION;
        out->signals[s] = moves ? 0 : bench_observe(bench, s);
    }
    for (uint32_t i = 0; i < CONS32_A_WORDS; i++) {
        out->a[i] = cons32_cpu_read_scratch(bench->cpu, CONS32_A, i);
    }
    for (uint32_t i = 0; i < CONS32_M_WORDS; i++) {
        out->m[i] = cons32_cpu_read_scratch(bench->cpu, CONS32_M, i);
    }
}

static void expect_vector(Program *program, uint32_t vector, uint64_t edges_before)
{
    Bench bench;
    bench_init(&bench, program);
    assert(run_edges(&bench, (uint32_t)edges_before) == edges_before);
    Visible before, after;
    capture(&bench, &before);
    assert(run_edges(&bench, 1) == 1);
    capture(&bench, &after);
    assert(bench_observe(&bench, CONS32_MICRO_PC) == vector);
    assert(bench_observe(&bench, CONS32_CLOCKS) == edges_before + 1);
    assert(memcmp(&before, &after, sizeof before) == 0);
    run_edges(&bench, 10);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_HALTED);
    assert(bench_observe(&bench, CONS32_MICRO_PC) == vector);
    assert(bench.logged == 0);
    bench_free(&bench);
}

static void stack_limits_enter_vectors(void)
{
    Program program;
    /* DS_LIMIT equals DSP, so a PUSH overflows. */
    prelude(&program, 16, 6);
    emit(&program, push_m(M_ONE));
    expect_vector(&program, 2, 6);

    /* Underflow is checked before overflow. */
    prelude(&program, 16, 6);
    emit(&program, push_m(M_NOS));
    expect_vector(&program, 1, 6);

    /* Depth 1: reading NOS underflows. */
    prelude(&program, 20, 2);
    emit(&program, push_m(M_ONE));
    emit(&program, add_nos_tos_pop());
    expect_vector(&program, 1, 7);

    /* Depth 1: writing NOS is checked against the depth after the stack operation. */
    prelude(&program, 20, 2);
    emit(&program, push_m(M_ONE));
    emit(&program, to(word(ALU_PASS_M, L_A, 0, M_ONE), DEST_M_SPACE, DEST_NOS));
    expect_vector(&program, 1, 7);
}

static void expect_event(const BusEvent *event, uint64_t clock, uint32_t command, uint32_t address,
                         uint32_t data, uint32_t waited, uint64_t response)
{
    assert(event->clock == clock);
    assert(event->command == command);
    assert(event->address == address);
    assert(event->lanes == 0xF);
    assert(event->data == data);
    assert(event->waited == waited);
    assert(event->response == response);
}

static void load_aliasing_buffer_writes_back(void)
{
    Program program;
    prelude(&program, 20, 2);
    emit_constant(&program, 1, 0xAAAA);   /* edges 7-14 */
    emit_constant(&program, 2, 0x3EFFFC); /* edges 15-16 */
    emit(&program, push_a(1)); /* 17 */
    Microinstruction load = to(word(ALU_PASS_L, L_A, 2, M_ZERO), DEST_A, 5);
    load.mem = MEM_LOAD;
    emit(&program, load);
    uint32_t read_tos = emit(&program, to(word(ALU_PASS_M, L_A, 0, M_TOS), DEST_A, 6));
    Bench bench;
    bench_init(&bench, &program);

    /*
     * The PUSH retires on 17. The LOAD latches the coherence spill on 18, which waits on 19 and
     * is ready on 20. The LOAD latches its own read on 21, waits on 22 and retires on 23.
     */
    assert(run_edges(&bench, 23) == 23);
    assert(bench_observe(&bench, CONS32_MICRO_PC) == read_tos);
    assert(bench_a(&bench, 5) == 0xAAAA);
    assert(bench_observe(&bench, CONS32_BUFFERED) == 0);
    assert(bench_observe(&bench, CONS32_DSP) == 0x3EFFFC);
    assert(bench.ram[0x3EFFFC] == 0xAA && bench.ram[0x3EFFFD] == 0xAA);

    /* The TOS read fills on 24-26 and retires on 27. HALT retires on 28. */
    run_edges(&bench, 100);
    assert(bench_observe(&bench, CONS32_CLOCKS) == 28);
    assert(bench_a(&bench, 6) == 0xAAAA);
    assert(bench_observe(&bench, CONS32_TOS) == 0xAAAA);
    assert(bench_observe(&bench, CONS32_BUFFERED) == 1);
    assert(bench.logged == 6);
    expect_event(&bench.log[0], 19, CONS32_BUS_WRITE, 0x3EFFFC, 0xAAAA, 0, 0);
    expect_event(&bench.log[1], 20, CONS32_BUS_WRITE, 0x3EFFFC, 0xAAAA, 1, READY);
    expect_event(&bench.log[2], 22, CONS32_BUS_READ, 0x3EFFFC, 0, 0, 0);
    expect_event(&bench.log[3], 23, CONS32_BUS_READ, 0x3EFFFC, 0, 1, READY | 0xAAAA);
    expect_event(&bench.log[4], 25, CONS32_BUS_READ, 0x3EFFFC, 0, 0, 0);
    expect_event(&bench.log[5], 26, CONS32_BUS_READ, 0x3EFFFC, 0, 1, READY | 0xAAAA);
    bench_free(&bench);
}

/* Writes back two entries deepest first, then fills both shallowest first. */
static void aliasing_tos_spills_and_fills_two(void)
{
    Program program;
    prelude(&program, 20, 2);
    emit_constant(&program, 2, 0x3EFFF8); /* edges 7-8 */
    emit(&program, push_m(M_ONE));        /* 9 */
    emit(&program, push_m(M_FOUR));       /* 10 */
    Microinstruction load = to(word(ALU_PASS_L, L_A, 2, M_ZERO), DEST_A, 5);
    load.mem = MEM_LOAD;
    emit(&program, load);
    emit(&program, add_nos_tos_pop());
    Bench bench;
    bench_init(&bench, &program);

    run_edges(&bench, 100);
    /*
     * LOAD: spill depth 2 latched on 11, ready on 13, where the depth 1 spill latches. It is ready
     * on 15. The read latches on 16 and retires on 18. ADD: fill depth 1 latched on 19, ready on
     * 21, where the depth 2 fill latches. It is ready on 23 and the ADD retires on 24. HALT on 25.
     */
    assert(bench_observe(&bench, CONS32_CLOCKS) == 25);
    assert(bench_a(&bench, 5) == 4);
    assert(bench_observe(&bench, CONS32_TOS) == 5);
    assert(bench_observe(&bench, CONS32_DSP) == 0x3EFFFC);
    assert(bench_observe(&bench, CONS32_BUFFERED) == 1);
    assert(bench.logged == 10);
    expect_event(&bench.log[0], 12, CONS32_BUS_WRITE, 0x3EFFFC, 1, 0, 0);
    expect_event(&bench.log[1], 13, CONS32_BUS_WRITE, 0x3EFFFC, 1, 1, READY);
    expect_event(&bench.log[2], 14, CONS32_BUS_WRITE, 0x3EFFF8, 4, 0, 0);
    expect_event(&bench.log[3], 15, CONS32_BUS_WRITE, 0x3EFFF8, 4, 1, READY);
    expect_event(&bench.log[4], 17, CONS32_BUS_READ, 0x3EFFF8, 0, 0, 0);
    expect_event(&bench.log[5], 18, CONS32_BUS_READ, 0x3EFFF8, 0, 1, READY | 4);
    expect_event(&bench.log[6], 20, CONS32_BUS_READ, 0x3EFFF8, 0, 0, 0);
    expect_event(&bench.log[7], 21, CONS32_BUS_READ, 0x3EFFF8, 0, 1, READY | 4);
    expect_event(&bench.log[8], 22, CONS32_BUS_READ, 0x3EFFFC, 0, 0, 0);
    expect_event(&bench.log[9], 23, CONS32_BUS_READ, 0x3EFFFC, 0, 1, READY | 1);
    bench_free(&bench);
}

void test_stack(void)
{
    stack_push_pop_basic();
    deep_push_spills_and_refills();
    stack_limits_enter_vectors();
    load_aliasing_buffer_writes_back();
    aliasing_tos_spills_and_fills_two();
}
