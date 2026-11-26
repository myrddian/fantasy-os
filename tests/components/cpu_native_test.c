#include "native_program.h"

/*
 * Timing notes for every test below. A prefetch latched on edge L is presented on L + 1 (RAM
 * wait) and is ready on L + 2. Its word is usable from L + 3, so NEXT_WORD and NATIVE cannot use
 * it on its ready edge. The next prefetch latches on that ready edge (step 5).
 */

static uint32_t ready_reads(const Bench *bench, BusEvent *events, uint32_t capacity)
{
    return bench_ready(bench, CONS32_BUS_READ, events, capacity);
}

/*
 * Edge 6 writes NPC and waits. Prefetches of 0, 4, ..., 0x18 are ready on edges 8, 10, ..., 20.
 * Dispatches: LIT on 9 (wait), its handler stalls on 10 (word at 4 arrives) and retires on 11.
 * LIT on 13, handler 14-15. ADD on 17, retires on 18. HALT dispatches on 19 and retires on 20.
 * Exactly 20 clocks, within the brief's bound of 20.
 */
static void native_dispatch_and_lit(void)
{
    Program program;
    uint32_t start = native_init(&program, false, false);
    lit_handler(&program);
    add_handler(&program);
    halt_handler(&program);
    Bench bench;
    bench_init(&bench, &program);
    const uint32_t code[] = {OP_LIT, 2, OP_LIT, 3, OP_ADD, OP_HALT};
    poke_words(&bench, 0, code, 6);

    assert(run_edges(&bench, 6) == 6);
    assert(bench_observe(&bench, CONS32_NATIVE_MODE) == 1);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_FETCH);
    assert(bench_observe(&bench, CONS32_MICRO_PC) == start);
    /* Fetch wait: the NATIVE word does not retire again. */
    assert(run_edges(&bench, 2) == 2);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_FETCH);
    assert(bench_observe(&bench, CONS32_MICRO_PC) == start);
    assert(bench_observe(&bench, CONS32_PREFETCHED) == 1);
    assert(bench_observe(&bench, CONS32_NATIVE_COUNT) == 0);
    assert(run_edges(&bench, 1) == 1);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_EXECUTE);
    assert(bench_observe(&bench, CONS32_IR) == OP_LIT);
    assert(bench_observe(&bench, CONS32_NPC) == 4);
    assert(run_edges(&bench, 1) == 1);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_BUS_WAIT);

    run_edges(&bench, 100);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_HALTED);
    assert(bench_observe(&bench, CONS32_CLOCKS) == 20);
    assert(bench_observe(&bench, CONS32_TOS) == 5);
    assert(bench_observe(&bench, CONS32_NPC) == 0x18);
    assert(bench_observe(&bench, CONS32_NATIVE_COUNT) == 4);
    assert(bench_observe(&bench, CONS32_IR) == OP_HALT);
    assert(bench_observe(&bench, CONS32_IR_ADDRESS) == 0x14);
    assert(bench_observe(&bench, CONS32_DSP) == 0x3EFFFC);
    assert(bench_observe(&bench, CONS32_PREFETCHED) == 1);
    BusEvent events[8];
    assert(ready_reads(&bench, events, 8) == 7);
    for (uint32_t i = 0; i < 7; i++) {
        assert(events[i].address == 4 * i);
        assert(events[i].clock == 8 + 2 * i);
        assert(events[i].waited == 1);
    }
    assert(bench.logged == 14);
    bench_free(&bench);
}

/* Store writes are refused during a NATIVE Fetch wait and accepted after reset (ruling R18). */
static void store_writes_refused_while_waiting(void)
{
    Program program;
    native_init(&program, false, false);
    halt_handler(&program);
    Bench bench;
    bench_init(&bench, &program);
    const uint32_t code[] = {OP_HALT};
    poke_words(&bench, 0, code, 1);

    assert(run_edges(&bench, 7) == 7);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_FETCH);
    assert(cons32_cpu_write_control(bench.cpu, 100, MICRO_HALT_WORD) == 0);
    assert(cons32_cpu_write_dispatch(bench.cpu, 100, 5) == 0);
    assert(cons32_cpu_read_control(bench.cpu, 100) == program.control[100]);
    assert(cons32_cpu_read_dispatch(bench.cpu, 100) == program.dispatch[100]);

    run_edges(&bench, 100);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_HALTED);
    assert(cons32_cpu_write_control(bench.cpu, 100, MICRO_HALT_WORD) == 1);
    cons32_cpu_reset(bench.cpu);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_FETCH);
    assert(cons32_cpu_write_control(bench.cpu, 101, MICRO_HALT_WORD) == 1);
    assert(cons32_cpu_write_dispatch(bench.cpu, 100, 5) == 1);
    assert(cons32_cpu_read_dispatch(bench.cpu, 100) == 5);
    bench_free(&bench);
}

/* NOP (opcode 2) is PASS_L A0 ZERO NATIVE. Opcode 3 is PASS_L A0 ZERO, ADD A1 ONE -> A1 NATIVE. */
static uint32_t bad_opcode_program(Program *program)
{
    native_init(program, false, false);
    handler(program, OP_DUP, native(word(ALU_PASS_L, L_A, 0, M_ZERO)));
    handler(program, 3, word(ALU_PASS_L, L_A, 0, M_ZERO));
    return emit(program, native(to(word(ALU_ADD, L_A, 1, M_ONE), DEST_A, 1)));
}

static void run_bad_opcode(Bench *bench, uint32_t first, uint32_t second)
{
    Program program;
    bad_opcode_program(&program);
    bench_init(bench, &program);
    poke(bench, 0, first);
    poke(bench, 4, second);
}

/*
 * From the Fetch wait: NOP dispatches on 9 and retires on 10, when the word at 4 arrives, so its
 * NATIVE waits. Edge 11 enters vector 5 and HALT at 5 retires on 12. IR and NPC keep NOP's
 * values (spec: vector 5 leaves NPC and IR unchanged).
 */
static void native_bad_opcode_vector(void)
{
    Bench bench;
    run_bad_opcode(&bench, OP_DUP, 0x105);
    assert(run_edges(&bench, 10) == 10);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_FETCH);
    assert(run_edges(&bench, 1) == 1);
    assert(bench_observe(&bench, CONS32_MICRO_PC) == 5);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_EXECUTE);
    run_edges(&bench, 100);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_HALTED);
    assert(bench_observe(&bench, CONS32_FAULT) == CONS32_NO_FAULT);
    assert(bench_observe(&bench, CONS32_CLOCKS) == 12);
    assert(bench_observe(&bench, CONS32_MICRO_PC) == 5);
    assert(bench_observe(&bench, CONS32_IR) == OP_DUP);
    assert(bench_observe(&bench, CONS32_IR_ADDRESS) == 0);
    assert(bench_observe(&bench, CONS32_NPC) == 4);
    assert(bench_observe(&bench, CONS32_NATIVE_COUNT) == 1);
    bench_free(&bench);

    /*
     * Same edge: opcode 3 dispatches on 9, its first word retires on 10 and the second on 11,
     * when the word at 4 is usable. The ADD commits and vector 5 is entered on 11 (R3).
     */
    run_bad_opcode(&bench, 3, 0x105);
    assert(run_edges(&bench, 11) == 11);
    assert(bench_observe(&bench, CONS32_MICRO_PC) == 5);
    assert(bench_a(&bench, 1) == 1);
    run_edges(&bench, 100);
    assert(bench_observe(&bench, CONS32_CLOCKS) == 12);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_HALTED);
    assert(bench_observe(&bench, CONS32_IR) == 3);
    assert(bench_observe(&bench, CONS32_NPC) == 4);
    bench_free(&bench);
}

static void expect_fault(Bench *bench, uint32_t fault, uint64_t pc, uint64_t clocks)
{
    run_edges(bench, 200);
    assert(bench_observe(bench, CONS32_PHASE) == CONS32_FAULTED);
    assert(bench_observe(bench, CONS32_FAULT) == fault);
    assert(bench_observe(bench, CONS32_MICRO_PC) == pc);
    assert(bench_observe(bench, CONS32_CLOCKS) == clocks);
    uint32_t address, data, lanes, waited;
    assert(cons32_cpu_bus_request(bench->cpu, &address, &data, &lanes, &waited) ==
           CONS32_BUS_IDLE);
}

static void native_dispatch_missing(void)
{
    /* From the Fetch wait: the word at 0 is usable on 9. The NATIVE word at 11 keeps the uPC. */
    Bench bench;
    run_bad_opcode(&bench, 0x99, 0);
    expect_fault(&bench, CONS32_DISPATCH_MISSING, 11, 9);
    assert(bench_observe(&bench, CONS32_NPC) == 0);
    assert(bench_observe(&bench, CONS32_NATIVE_COUNT) == 0);
    bench_free(&bench);

    /* Same edge as the NATIVE microword on 11. Its ADD still commits (R3). */
    Program program;
    uint32_t second = bad_opcode_program(&program);
    run_bad_opcode(&bench, 3, 0x99);
    expect_fault(&bench, CONS32_DISPATCH_MISSING, second, 11);
    assert(bench_a(&bench, 1) == 1);
    assert(bench_observe(&bench, CONS32_IR) == 3);
    assert(bench_observe(&bench, CONS32_NPC) == 4);
    bench_free(&bench);
}

static void next_word_outside_native_mode_faults(void)
{
    Program program;
    program_init(&program);
    emit(&program, to(word(ALU_PASS_M, L_A, 0, M_NEXT_WORD), DEST_A, 1));
    Bench bench;
    bench_init(&bench, &program);
    expect_fault(&bench, CONS32_BAD_INSTRUCTION, 0, 2);
    assert(bench_a(&bench, 1) == 0);
    assert(bench.logged == 0);
    bench_free(&bench);

    program_init(&program);
    emit(&program, native(to(word(ALU_ADD, L_A, 1, M_ONE), DEST_A, 1)));
    bench_init(&bench, &program);
    expect_fault(&bench, CONS32_BAD_INSTRUCTION, 0, 2);
    assert(bench_a(&bench, 1) == 0);
    bench_free(&bench);

    /* A NATIVE whose condition is false takes no SEQ effect, so it does not fault. */
    program_init(&program);
    Microinstruction skipped = native(word(ALU_PASS_L, L_A, 0, M_ZERO));
    skipped.cond = COND_Z;
    emit(&program, skipped);
    bench_init(&bench, &program);
    run_edges(&bench, 10);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_HALTED);
    assert(bench_observe(&bench, CONS32_CLOCKS) == 3);
    bench_free(&bench);
}

/*
 * LIT 0, LIT 0x14, STORE, then LIT 7 at 0x14 and HALT. As in native_dispatch_and_lit, STORE
 * dispatches on 17. Its handler latches the store on 18, when LIT at 0x14 arrives in the queue.
 * The store is ready on 20 and flushes the queue, so NATIVE waits and the prefetch of 0x14
 * latches. It is ready on 22, HALT dispatches on 23 and retires on 24.
 */
static void store_over_prefetched_word_refetches(void)
{
    Program program;
    native_init(&program, false, false);
    lit_handler(&program);
    Microinstruction store = with_stack(word(ALU_PASS_L, L_TOS, 0, M_NOS), STACK_POP2);
    store.mem = MEM_STORE;
    handler(&program, OP_STORE, native(store));
    halt_handler(&program);
    Bench bench;
    bench_init(&bench, &program);
    const uint32_t code[] = {OP_LIT, OP_HALT, OP_LIT, 0x14, OP_STORE, OP_LIT, 7, OP_HALT};
    poke_words(&bench, 0, code, 8);

    assert(run_edges(&bench, 18) == 18);
    assert(bench_observe(&bench, CONS32_IR) == OP_STORE);
    assert(bench_observe(&bench, CONS32_NPC) == 0x14);
    assert(bench_observe(&bench, CONS32_PREFETCHED) == 1);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_BUS_WAIT);
    run_edges(&bench, 100);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_HALTED);
    assert(bench_observe(&bench, CONS32_CLOCKS) == 24);
    assert(bench_observe(&bench, CONS32_NATIVE_COUNT) == 4);
    assert(bench_observe(&bench, CONS32_IR) == OP_HALT);
    assert(bench_observe(&bench, CONS32_IR_ADDRESS) == 0x14);
    assert(bench_observe(&bench, CONS32_NPC) == 0x18);
    assert(bench_observe(&bench, CONS32_BUFFERED) == 0);
    assert(bench_observe(&bench, CONS32_DSP) == 0x3F0000);
    assert(peek(&bench, 0x14) == OP_HALT);
    BusEvent events[16];
    uint32_t reads = ready_reads(&bench, events, 16);
    assert(reads == 8);
    assert(events[5].address == 0x14 && events[5].clock == 18);
    assert(events[6].address == 0x14 && events[6].clock == 22);
    assert(events[7].address == 0x18 && events[7].clock == 24);
    bench_free(&bench);
}

static void poisoned_prefetch_faults_only_when_consumed(void)
{
    Program program;
    native_init(&program, false, false);
    uint32_t jmp = jmp_handler(&program);
    uint32_t lit = lit_handler(&program);
    handler(&program, OP_DUP, native(word(ALU_PASS_L, L_A, 0, M_ZERO)));
    halt_handler(&program);

    /*
     * JMP stalls on 10 and retires on 11, cancelling the prefetch of 8. NOP at 0xFFFFF8 arrives
     * on 13 and dispatches on 14. HALT at 0xFFFFFC arrives on 15. The prefetch of 0x01000000
     * errors on 16, when HALT dispatches. 0x01000004 errors on 17, when HALT retires.
     */
    Bench bench;
    bench_init(&bench, &program);
    const uint32_t code[] = {OP_JMP, 0xFFFFF8};
    poke_words(&bench, 0, code, 2);
    poke(&bench, 0xFFFFF8, OP_DUP);
    poke(&bench, 0xFFFFFC, OP_HALT);
    run_edges(&bench, 100);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_HALTED);
    assert(bench_observe(&bench, CONS32_FAULT) == CONS32_NO_FAULT);
    assert(bench_observe(&bench, CONS32_CLOCKS) == 17);
    assert(bench_observe(&bench, CONS32_PREFETCHED) == 2);
    assert(bench_observe(&bench, CONS32_NPC) == 0x01000000);
    assert(bench_observe(&bench, CONS32_NATIVE_COUNT) == 3);
    bench_free(&bench);

    /* JMP 0x01000000: the poisoned word errors on 12 and is usable, so consumed, on 13. */
    bench_init(&bench, &program);
    const uint32_t far[] = {OP_JMP, 0x01000000};
    poke_words(&bench, 0, far, 2);
    expect_fault(&bench, CONS32_MEMORY_ERROR, jmp, 13);
    assert(bench_observe(&bench, CONS32_NPC) == 0x01000000);
    assert(bench_observe(&bench, CONS32_IR) == OP_JMP);
    assert(bench_observe(&bench, CONS32_NATIVE_COUNT) == 1);
    bench_free(&bench);

    /* LIT at 0xFFFFFC dispatches on 14. Its NEXT_WORD consumes the poisoned word on 15. */
    bench_init(&bench, &program);
    const uint32_t edge[] = {OP_JMP, 0xFFFFFC};
    poke_words(&bench, 0, edge, 2);
    poke(&bench, 0xFFFFFC, OP_LIT);
    expect_fault(&bench, CONS32_MEMORY_ERROR, lit, 15);
    assert(bench_observe(&bench, CONS32_NPC) == 0x01000000);
    assert(bench_observe(&bench, CONS32_DSP) == 0x3F0000);
    assert(bench_observe(&bench, CONS32_BUFFERED) == 0);
    assert(bench_observe(&bench, CONS32_NATIVE_COUNT) == 2);
    bench_free(&bench);
}

void test_native(void)
{
    native_dispatch_and_lit();
    store_writes_refused_while_waiting();
    native_bad_opcode_vector();
    native_dispatch_missing();
    next_word_outside_native_mode_faults();
    store_over_prefetched_word_refetches();
    poisoned_prefetch_faults_only_when_consumed();
}
