#include "native_program.h"

/*
 * The ABI v6 interrupt input. Expected edges are derived from processor-v1.md (interrupt input)
 * and the prefetch timing in cpu_native_test.c: a prefetch latched on edge L is ready on L + 2
 * and usable from L + 3. Test opcodes: EI (0x35) is PASS_M A0 ONE -> IE NATIVE, and IRET (0x37)
 * is PASS_M A0 ONE -> IE, then PASS_M A0 RPOP -> NPC NATIVE.
 */
enum { OP_EI = 0x35, OP_IRET = 0x37, ISR_ADDRESS = 0x40, INTERRUPT_VECTOR = 6 };

static void irq(Bench *bench, uint32_t level)
{
    cons32_cpu_set_irq(bench->cpu, level);
}

static Microinstruction ie_from(uint32_t m)
{
    return to(word(ALU_PASS_M, L_A, 0, m), DEST_M_SPACE, DEST_IE);
}

static void ei_handler(Program *program)
{
    handler(program, OP_EI, native(ie_from(M_ONE)));
}

/* Vector 6 pushes NPC and jumps to the native handler at 0x40. Word 7 is free in these tests. */
static void interrupt_program(Program *program)
{
    native_init(program, true, false);
    ei_handler(program);
    lit_handler(program);
    add_handler(program);
    halt_handler(program);
    handler(program, OP_IRET, ie_from(M_ONE));
    emit(program, native(to(word(ALU_PASS_M, L_A, 0, M_RPOP), DEST_M_SPACE, DEST_NPC)));
    program->control[6] = mw(to(word(ALU_PASS_M, L_A, 0, M_NPC), DEST_M_SPACE, DEST_RPUSH));
    program->control[7] = mw(native(deposit_ones(6, 1, DEST_NPC)));
}

/*
 * NPC is written on edge 9 (native_init with return). Prefetches of 0, 4, 8 and C are ready on
 * 11, 13, 15 and 17. EI dispatches on 12 and retires on 13 (IE = 1), when the word at 4 arrives,
 * so its NATIVE waits. LIT dispatches on 14, stalls on 15 for its operand and retires on 16. Its
 * NATIVE waits for the word at C, which arrives on 17 and is usable on 18. IRQ is high from edge
 * 15 on, mid-handler, but edges 15-17 have no dispatch with the opcode queued. Edge 18 enters
 * vector 6 instead of dispatching LIT 3: NPC stays C and IE clears.
 */
static void irq_only_at_native_boundary(void)
{
    Program program;
    interrupt_program(&program);
    uint32_t lit = program.dispatch[OP_LIT];
    Bench bench;
    bench_init(&bench, &program);
    const uint32_t code[] = {OP_EI, OP_LIT, 2, OP_LIT, 3, OP_ADD, OP_HALT};
    poke_words(&bench, 0, code, 7);
    poke(&bench, ISR_ADDRESS, OP_IRET);

    assert(run_edges(&bench, 13) == 13);
    assert(bench_observe(&bench, CONS32_IE) == 1);
    assert(run_edges(&bench, 1) == 1);
    assert(bench_observe(&bench, CONS32_IR) == OP_LIT);
    assert(bench_observe(&bench, CONS32_MICRO_PC) == lit);
    irq(&bench, 1);
    assert(run_edges(&bench, 1) == 1);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_BUS_WAIT);
    assert(run_edges(&bench, 1) == 1);
    assert(bench_observe(&bench, CONS32_TOS) == 2);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_FETCH);
    assert(run_edges(&bench, 1) == 1);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_FETCH);
    assert(bench_observe(&bench, CONS32_MICRO_PC) == lit);
    assert(bench_observe(&bench, CONS32_IE) == 1);

    assert(run_edges(&bench, 1) == 1);
    assert(bench_observe(&bench, CONS32_CLOCKS) == 18);
    assert(bench_observe(&bench, CONS32_MICRO_PC) == INTERRUPT_VECTOR);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_EXECUTE);
    assert(bench_observe(&bench, CONS32_IE) == 0);
    assert(bench_observe(&bench, CONS32_IRQ) == 1);
    assert(bench_observe(&bench, CONS32_NPC) == 0xC);
    assert(bench_observe(&bench, CONS32_IR) == OP_LIT);
    assert(bench_observe(&bench, CONS32_IR_ADDRESS) == 4);
    assert(bench_observe(&bench, CONS32_NATIVE_COUNT) == 2);
    assert(bench_observe(&bench, CONS32_PREFETCHED) == 1);
    assert(bench_observe(&bench, CONS32_BUFFERED) == 1);

    irq(&bench, 0);
    run_edges(&bench, 200);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_HALTED);
    assert(bench_observe(&bench, CONS32_FAULT) == CONS32_NO_FAULT);
    assert(peek(&bench, 0x3FFFFC) == 0xC);
    assert(bench_observe(&bench, CONS32_RSP) == 0x400000);
    assert(bench_observe(&bench, CONS32_IE) == 1);
    /* EI, LIT, IRET, LIT, ADD, HALT: LIT 2 ran once and LIT 3 after the handler. */
    assert(bench_observe(&bench, CONS32_NATIVE_COUNT) == 6);
    assert(bench_observe(&bench, CONS32_TOS) == 5);
    assert(bench_observe(&bench, CONS32_DSP) == 0x3EFFFC);
    assert(bench_observe(&bench, CONS32_IR) == OP_HALT);
    assert(bench_observe(&bench, CONS32_IR_ADDRESS) == 0x18);
    bench_free(&bench);
}

/* IRQ high from the first edge with IE never set: the v1 timing of native_dispatch_and_lit. */
static void irq_masked_when_ie_clear(void)
{
    Program program;
    native_init(&program, false, false);
    lit_handler(&program);
    add_handler(&program);
    halt_handler(&program);
    Bench bench;
    bench_init(&bench, &program);
    const uint32_t code[] = {OP_LIT, 2, OP_LIT, 3, OP_ADD, OP_HALT};
    poke_words(&bench, 0, code, 6);
    irq(&bench, 7);
    assert(bench_observe(&bench, CONS32_IRQ) == 1);

    while (run_edges(&bench, 1) == 1) {
        assert(bench_observe(&bench, CONS32_MICRO_PC) != INTERRUPT_VECTOR);
    }
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_HALTED);
    assert(bench_observe(&bench, CONS32_CLOCKS) == 20);
    assert(bench_observe(&bench, CONS32_TOS) == 5);
    assert(bench_observe(&bench, CONS32_NATIVE_COUNT) == 4);
    assert(bench_observe(&bench, CONS32_IE) == 0);
    assert(bench_observe(&bench, CONS32_IRQ) == 1);
    bench_free(&bench);
}

/*
 * The interrupt test precedes the opcode checks. EI dispatches on 9 and retires on 10 (the word
 * at 4 arrives). Edge 11 enters vector 6, not vector 5 or Dispatch_Missing, and HALT at 6 retires
 * on 12. The opcode is not consumed.
 */
static void irq_before_opcode_checks(uint32_t opcode)
{
    Program program;
    native_init(&program, false, false);
    ei_handler(&program);
    Bench bench;
    bench_init(&bench, &program);
    poke(&bench, 0, OP_EI);
    poke(&bench, 4, opcode);
    irq(&bench, 1);

    assert(run_edges(&bench, 10) == 10);
    assert(bench_observe(&bench, CONS32_IE) == 1);
    assert(run_edges(&bench, 1) == 1);
    assert(bench_observe(&bench, CONS32_MICRO_PC) == INTERRUPT_VECTOR);
    run_edges(&bench, 100);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_HALTED);
    assert(bench_observe(&bench, CONS32_FAULT) == CONS32_NO_FAULT);
    assert(bench_observe(&bench, CONS32_CLOCKS) == 12);
    assert(bench_observe(&bench, CONS32_MICRO_PC) == INTERRUPT_VECTOR);
    assert(bench_observe(&bench, CONS32_NPC) == 4);
    assert(bench_observe(&bench, CONS32_IR) == OP_EI);
    assert(bench_observe(&bench, CONS32_NATIVE_COUNT) == 1);
    assert(bench_observe(&bench, CONS32_IE) == 0);
    bench_free(&bench);
}

/* ONE -> IE, IE -> A1, FOUR -> IE (bit 0 is 0), IE -> A2, HALT. Six clocks with the fill. */
static void ie_dest_and_source(void)
{
    Program program;
    program_init(&program);
    emit(&program, ie_from(M_ONE));
    emit(&program, to(word(ALU_PASS_M, L_A, 0, M_IE), DEST_A, 1));
    emit(&program, ie_from(M_FOUR));
    emit(&program, to(word(ALU_PASS_M, L_A, 0, M_IE), DEST_A, 2));
    void *cpu = calloc(1, cons32_cpu_size());
    assert(cpu);
    cons32_cpu_init(cpu);
    assert(cons32_cpu_load_program(cpu, program.control, program.dispatch) == 1);

    assert(cons32_cpu_tick(cpu) == CONS32_ADVANCED);
    assert(cons32_cpu_tick(cpu) == CONS32_RETIRED);
    assert(cons32_cpu_observe(cpu, CONS32_IE) == 1);
    assert(cons32_cpu_tick(cpu) == CONS32_RETIRED);
    assert(cons32_cpu_read_scratch(cpu, CONS32_A, 1) == 1);
    assert(cons32_cpu_tick(cpu) == CONS32_RETIRED);
    assert(cons32_cpu_observe(cpu, CONS32_IE) == 0);
    for (uint32_t i = 0; i < 4; i++) {
        (void)cons32_cpu_tick(cpu);
    }
    assert(cons32_cpu_observe(cpu, CONS32_PHASE) == CONS32_HALTED);
    assert(cons32_cpu_observe(cpu, CONS32_CLOCKS) == 6);
    assert(cons32_cpu_read_scratch(cpu, CONS32_A, 2) == 0);

    /* The sample is accepted while halted. Reset clears IE and the sample. */
    cons32_cpu_set_irq(cpu, 1);
    assert(cons32_cpu_observe(cpu, CONS32_IRQ) == 1);
    assert(cons32_cpu_observe(cpu, CONS32_IRQ + 1) == 0);
    assert(cons32_cpu_tick(cpu) == CONS32_IDLE);
    assert(cons32_cpu_tick(cpu) == CONS32_IDLE);
    cons32_cpu_reset(cpu);
    assert(cons32_cpu_observe(cpu, CONS32_IRQ) == 0);
    assert(cons32_cpu_tick(cpu) == CONS32_ADVANCED);
    assert(cons32_cpu_tick(cpu) == CONS32_RETIRED);
    assert(cons32_cpu_observe(cpu, CONS32_IE) == 1);
    cons32_cpu_reset(cpu);
    assert(cons32_cpu_observe(cpu, CONS32_IE) == 0);
    free(cpu);
}

static void irq_decode(void)
{
    Microinstruction out;
    assert(cons32_decode(mw((Microinstruction){.m = 27, .width = 1}), &out) && out.m == M_IE);
    assert(cons32_decode(mw(to((Microinstruction){.width = 1}, DEST_M_SPACE, 26)), &out));
    assert(out.dest == DEST_IE);
    assert(!cons32_decode(mw((Microinstruction){.m = 30, .width = 1}), &out));
    assert(!cons32_decode(mw(to((Microinstruction){.width = 1}, DEST_M_SPACE, 29)), &out));
}

/* Block words 37 (IE) and 38 (IRQ sample), defined since snapshot format v4. */
static void irq_snapshot_words(void)
{
    Program program;
    program_init(&program);
    emit(&program, ie_from(M_ONE));
    void *cpu = calloc(1, cons32_cpu_size());
    uint64_t *words = calloc(CONS32_CPU_SNAPSHOT_WORDS, sizeof *words);
    assert(cpu && words);
    cons32_cpu_init(cpu);
    assert(cons32_cpu_load_program(cpu, program.control, program.dispatch) == 1);

    /* A reset CPU may hold IRQ 1 but not IE 1. */
    cons32_cpu_set_irq(cpu, 1);
    cons32_cpu_save(cpu, words);
    assert(words[37] == 0 && words[38] == 1);
    assert(cons32_cpu_restore(cpu, words) == 1);
    words[37] = 1;
    assert(cons32_cpu_restore(cpu, words) == 0);

    (void)cons32_cpu_tick(cpu);
    (void)cons32_cpu_tick(cpu);
    cons32_cpu_save(cpu, words);
    assert(words[37] == 1 && words[38] == 1);
    cons32_cpu_set_irq(cpu, 0);
    assert(cons32_cpu_restore(cpu, words) == 1);
    assert(cons32_cpu_observe(cpu, CONS32_IE) == 1 && cons32_cpu_observe(cpu, CONS32_IRQ) == 1);
    words[37] = 2;
    assert(cons32_cpu_restore(cpu, words) == 0);
    words[37] = 1;
    words[38] = 2;
    assert(cons32_cpu_restore(cpu, words) == 0);
    words[38] = 0;
    words[48] = 1; /* Reserved after the v10 refusal fields. */
    assert(cons32_cpu_restore(cpu, words) == 0);
    assert(cons32_cpu_observe(cpu, CONS32_IRQ) == 1);
    free(words);
    free(cpu);
}

/*
 * IRQ stays high through EI and both handler runs. Edge 12 dispatches EI and edge 13 retires its
 * NATIVE microword (IE = 1) while the opcode waits for its prefetch, so edge 14, the first
 * dispatch opportunity, enters vector 6 (IE clears, NPC 4 is pushed, NPC becomes 0x40). IRET
 * dispatches on 21. Edge 22 writes IE = 1 and edge 26 restores NPC = 4 from the return stack.
 * Without an interrupt the next dispatch is on edge 29 (see the LIT dispatch in
 * irq_only_at_native_boundary), so edge 29 re-enters vector 6 with IE cleared, NPC 4 and the
 * opcode word at 4 not consumed. The second run of the handler returns with IRQ low and the
 * interrupted program (EI, LIT 2, LIT 3, ADD, HALT) completes with the result 5.
 */
static void irq_pending_at_ei_and_iret(void)
{
    Program program;
    interrupt_program(&program);
    Bench bench;
    bench_init(&bench, &program);
    const uint32_t code[] = {OP_EI, OP_LIT, 2, OP_LIT, 3, OP_ADD, OP_HALT};
    poke_words(&bench, 0, code, 7);
    poke(&bench, ISR_ADDRESS, OP_IRET);
    irq(&bench, 1);

    assert(run_edges(&bench, 13) == 13);
    assert(bench_observe(&bench, CONS32_IR) == OP_EI);
    assert(bench_observe(&bench, CONS32_IE) == 1);
    assert(run_edges(&bench, 1) == 1);
    assert(bench_observe(&bench, CONS32_MICRO_PC) == INTERRUPT_VECTOR);
    assert(bench_observe(&bench, CONS32_IE) == 0);
    assert(bench_observe(&bench, CONS32_NPC) == 4);
    assert(bench_observe(&bench, CONS32_NATIVE_COUNT) == 1);

    assert(run_edges(&bench, 8) == 8);
    assert(bench_observe(&bench, CONS32_CLOCKS) == 22);
    assert(bench_observe(&bench, CONS32_IR) == OP_IRET);
    assert(bench_observe(&bench, CONS32_IE) == 1);
    assert(run_edges(&bench, 4) == 4);
    assert(bench_observe(&bench, CONS32_NPC) == 4);
    assert(bench_observe(&bench, CONS32_RSP) == 0x400000);
    assert(run_edges(&bench, 2) == 2);
    assert(bench_observe(&bench, CONS32_IE) == 1);
    assert(bench_observe(&bench, CONS32_MICRO_PC) != INTERRUPT_VECTOR);
    assert(run_edges(&bench, 1) == 1);
    assert(bench_observe(&bench, CONS32_CLOCKS) == 29);
    assert(bench_observe(&bench, CONS32_MICRO_PC) == INTERRUPT_VECTOR);
    assert(bench_observe(&bench, CONS32_IE) == 0);
    assert(bench_observe(&bench, CONS32_NPC) == 4);
    assert(bench_observe(&bench, CONS32_IR) == OP_IRET);
    assert(bench_observe(&bench, CONS32_NATIVE_COUNT) == 2);

    irq(&bench, 0);
    run_edges(&bench, 200);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_HALTED);
    assert(bench_observe(&bench, CONS32_FAULT) == CONS32_NO_FAULT);
    assert(peek(&bench, 0x3FFFFC) == 4);
    assert(bench_observe(&bench, CONS32_RSP) == 0x400000);
    assert(bench_observe(&bench, CONS32_IE) == 1);
    /* EI, IRET, IRET, LIT, LIT, ADD, HALT. */
    assert(bench_observe(&bench, CONS32_NATIVE_COUNT) == 7);
    assert(bench_observe(&bench, CONS32_TOS) == 5);
    assert(bench_observe(&bench, CONS32_IR) == OP_HALT);
    bench_free(&bench);
}

void test_irq(void)
{
    irq_decode();
    ie_dest_and_source();
    irq_masked_when_ie_clear();
    irq_only_at_native_boundary();
    irq_before_opcode_checks(0x105);
    irq_before_opcode_checks(0x99);
    irq_pending_at_ei_and_iret();
    irq_snapshot_words();
}
