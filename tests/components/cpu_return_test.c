#include "native_program.h"

/*
 * CALL: PASS_M A0 NEXT_WORD -> A5, PASS_M A0 NPC -> RPUSH, PASS_L A5 ZERO -> NPC NATIVE.
 * RET: PASS_M A0 RPOP -> NPC NATIVE. DUP: PASS_L TOS ZERO -> TOS PUSH NATIVE. Returns the
 * address of CALL's RPUSH word.
 */
static uint32_t return_program(Program *program, bool rs_full)
{
    native_init(program, true, rs_full);
    lit_handler(program);
    add_handler(program);
    halt_handler(program);
    Microinstruction dup = to(word(ALU_PASS_L, L_TOS, 0, M_ZERO), DEST_M_SPACE, DEST_TOS);
    handler(program, OP_DUP, native(with_stack(dup, STACK_PUSH)));
    handler(program, OP_CALL, to(word(ALU_PASS_M, L_A, 0, M_NEXT_WORD), DEST_A, 5));
    uint32_t rpush = emit(program, to(word(ALU_PASS_M, L_A, 0, M_NPC), DEST_M_SPACE, DEST_RPUSH));
    emit(program, native(to(word(ALU_PASS_L, L_A, 5, M_ZERO), DEST_M_SPACE, DEST_NPC)));
    handler(program, OP_RET, native(to(word(ALU_PASS_M, L_A, 0, M_RPOP), DEST_M_SPACE, DEST_NPC)));
    return rpush;
}

/*
 * nested.s32 from tests/integration/native.sh:
 *     LIT 20 / CALL outer / HALT / outer: CALL inner / LIT 2 / ADD / RET / inner: DUP / ADD / RET
 */
static const uint32_t NESTED[] = {
    OP_LIT, 20, OP_CALL, 0x14, OP_HALT,       /* 0x00-0x10 */
    OP_CALL, 0x2C, OP_LIT, 2, OP_ADD, OP_RET, /* outer: 0x14-0x28 */
    OP_DUP, OP_ADD, OP_RET,                   /* inner: 0x2C-0x34 */
};

/*
 * The init writes NPC on edge 9. Derived edges (wait = Fetch wait, d = dispatch):
 *   LIT d12, stall 13, retire 14. CALL d16: NEXT_WORD stalls 17, retires 18. RPUSH latches 19,
 *   ready 21 (RAM 3FFFFC = 0x10). The NPC write on 22 cancels the prefetch of 0x14 and relatches
 *   it. CALL d25, 26-27, RPUSH 28-30 (3FFFF8 = 0x1C), NPC 31. DUP d34, retire 35. ADD d36,
 *   retire 37. RET d38, RPOP latches 39, ready 41. LIT d44, 45-46. ADD d48, retire 49.
 *   RET d50, RPOP 51-53. HALT d56, retires 57.
 */
static void return_stack_call_ret(void)
{
    Program program;
    return_program(&program, false);
    Bench bench;
    bench_init(&bench, &program);
    poke_words(&bench, 0, NESTED, sizeof NESTED / sizeof NESTED[0]);

    run_edges(&bench, 200);
    assert(bench_observe(&bench, CONS32_PHASE) == CONS32_HALTED);
    assert(bench_observe(&bench, CONS32_TOS) == 42);
    assert(bench_observe(&bench, CONS32_RSP) == 0x400000);
    assert(bench_observe(&bench, CONS32_RS_BASE) == 0x400000);
    assert(bench_observe(&bench, CONS32_RS_LIMIT) == 0x3F0000);
    assert(bench_observe(&bench, CONS32_DSP) == 0x3EFFFC);
    assert(bench_observe(&bench, CONS32_BUFFERED) == 1);
    assert(bench_observe(&bench, CONS32_NPC) == 0x14);
    assert(bench_observe(&bench, CONS32_IR_ADDRESS) == 0x10);
    assert(bench_observe(&bench, CONS32_NATIVE_COUNT) == 10);
    assert(bench_observe(&bench, CONS32_CLOCKS) == 57);
    assert(peek(&bench, 0x3FFFFC) == 0x10);
    assert(peek(&bench, 0x3FFFF8) == 0x1C);
    BusEvent events[4];
    assert(bench_ready(&bench, CONS32_BUS_WRITE, events, 4) == 2);
    assert(events[0].address == 0x3FFFFC && events[0].clock == 21);
    assert(events[1].address == 0x3FFFF8 && events[1].clock == 30);
    bench_free(&bench);
}

static void expect_vector_halt(Bench *bench, uint32_t vector, uint64_t clocks)
{
    run_edges(bench, 100);
    assert(bench_observe(bench, CONS32_PHASE) == CONS32_HALTED);
    assert(bench_observe(bench, CONS32_MICRO_PC) == vector);
    assert(bench_observe(bench, CONS32_CLOCKS) == clocks);
    assert(bench_observe(bench, CONS32_RSP) == 0x400000);
    assert(bench_ready(bench, CONS32_BUS_WRITE, NULL, 0) == 0);
    /* HALT cancels the prefetch latched on the vector edge. */
    uint32_t address, data, lanes, waited;
    assert(cons32_cpu_bus_request(bench->cpu, &address, &data, &lanes, &waited) ==
           CONS32_BUS_IDLE);
}

static void return_stack_vectors(void)
{
    /* RET dispatches on 12. RPOP with RSP = RS_BASE enters vector 3 on 13. HALT retires on 14. */
    Program program;
    return_program(&program, false);
    Bench bench;
    bench_init(&bench, &program);
    poke(&bench, 0, OP_RET);
    expect_vector_halt(&bench, 3, 14);
    assert(bench_observe(&bench, CONS32_NPC) == 4);
    bench_free(&bench);

    /*
     * RS_LIMIT = RSP. CALL dispatches on 12, its NEXT_WORD retires on 14, and RPUSH enters
     * vector 4 on 15. HALT retires on 16.
     */
    uint32_t rpush = return_program(&program, true);
    bench_init(&bench, &program);
    const uint32_t code[] = {OP_CALL, 0x40};
    poke_words(&bench, 0, code, 2);
    assert(run_edges(&bench, 14) == 14);
    assert(bench_observe(&bench, CONS32_MICRO_PC) == rpush);
    expect_vector_halt(&bench, 4, 16);
    assert(bench_a(&bench, 5) == 0x40);
    assert(bench_observe(&bench, CONS32_NPC) == 8);
    bench_free(&bench);
}

void test_return_stack(void)
{
    return_stack_call_ret();
    return_stack_vectors();
}
