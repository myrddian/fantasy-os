#include "elflink.h"

/*
 * The code at address 0 (spec/abi/elf-v1.md#elflink). It does what compiler/runtime/start.c
 * does before main, calls __cc_entry and halts with its result as TOS:
 *
 *       LIT bss_start; LIT 0; LIT bss_end - bss_start; CALL memset; DROP
 *       LIT heap_start; LIT 00C00000; CALL cons32_heap_init
 *       CALL cons32_console_init
 *       CALL __cc_entry; HALT
 *
 * followed by the routines start.c gives the runtime, in native ISA v2 (spec/abi/c-calling-v1.md):
 *   abort:  LIT DEADBEEF; HALT
 *   exit:   HALT                       the status is TOS
 *   abs:    DUP; LIT 0; LT; JZ done; NEG; done: RET
 * and TaskArgv, which a main(argc, argv) imports, giving argc 0 and an argv of one NULL entry:
 *   TaskArgv: LIT 0; SWAP; STORE; LIT none; RET; none: 0
 * and __cc_libc_init, which every program object's __cc_entry calls, with nothing to do:
 *   __cc_libc_init: RET
 */

enum {
    OP_HALT = 0x00, OP_LIT = 0x01, OP_DUP = 0x02, OP_DROP = 0x03, OP_SWAP = 0x04, OP_STORE = 0x0D,
    OP_JZ = 0x0F, OP_CALL = 0x10, OP_RET = 0x11, OP_NEG = 0x26, OP_LT = 0x28
};

#define HEAP_END 0x00C00000u

const char *const stub_target_names[STUB_TARGETS] = { "memset", "cons32_heap_init",
                                                      "cons32_console_init", "__cc_entry" };
const char *const stub_defined_names[STUB_DEFINED] = { "abort", "exit", "abs", "TaskArgv",
                                                       "__cc_libc_init" };

typedef struct Emitter {
    uint8_t *out;
    uint32_t pos;
} Emitter;

static void word(Emitter *e, uint32_t w)
{
    if (e->out != NULL) {
        put_u32(e->out + e->pos, w);
    }
    e->pos += 4u;
}

static void op(Emitter *e, uint32_t opcode)
{
    word(e, opcode);
}

static void op_imm(Emitter *e, uint32_t opcode, uint32_t operand)
{
    word(e, opcode);
    word(e, operand);
}

static void emit_start(Emitter *e, const StubLayout *l)
{
    op_imm(e, OP_LIT, l->bss_start);
    op_imm(e, OP_LIT, 0);
    op_imm(e, OP_LIT, l->bss_end - l->bss_start);
    op_imm(e, OP_CALL, l->target[STUB_MEMSET]);
    op(e, OP_DROP);
    op_imm(e, OP_LIT, l->heap_start);
    op_imm(e, OP_LIT, HEAP_END);
    op_imm(e, OP_CALL, l->target[STUB_HEAP_INIT]);
    op_imm(e, OP_CALL, l->target[STUB_CONSOLE_INIT]);
    op_imm(e, OP_CALL, l->target[STUB_ENTRY]);
    op(e, OP_HALT);
}

uint32_t stub_build(uint8_t *out, const StubLayout *layout, uint32_t defined[STUB_DEFINED])
{
    Emitter e = { out, 0 };

    emit_start(&e, layout);
    defined[STUB_ABORT] = e.pos;
    op_imm(&e, OP_LIT, 0xDEADBEEFu);
    op(&e, OP_HALT);
    defined[STUB_EXIT] = e.pos;
    op(&e, OP_HALT);
    defined[STUB_ABS] = e.pos;
    op(&e, OP_DUP);
    op_imm(&e, OP_LIT, 0);
    op(&e, OP_LT);
    op_imm(&e, OP_JZ, e.pos + 12u); /* past this JZ (8 bytes) and the NEG (4) */
    op(&e, OP_NEG);
    op(&e, OP_RET);
    defined[STUB_ARGV] = e.pos;
    op_imm(&e, OP_LIT, 0);
    op(&e, OP_SWAP);
    op(&e, OP_STORE);
    op_imm(&e, OP_LIT, e.pos + 12u); /* past this LIT (8 bytes) and the RET (4) */
    op(&e, OP_RET);
    word(&e, 0);
    defined[STUB_LIBC_INIT] = e.pos;
    op(&e, OP_RET);
    return e.pos;
}
