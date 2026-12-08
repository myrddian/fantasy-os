/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "elflink.h"

/*
 * The code at address 0 (spec/abi/elf-v1.md#elflink). It does what compiler/runtime/start.c
 * does before main, calls __cc_entry and halts with its result as TOS:
 *
 *       LIT bss_start; LIT 0; LIT bss_end - bss_start; CALL memset; DROP
 *       LIT heap_start; LIT 00E00000; CALL cons32_heap_init
 *       CALL cons32_console_init
 *       CALL __cc_entry; HALT
 *
 * followed by the routines start.c gives the runtime, in native ISA v6 (spec/abi/c-calling-v1.md):
 *   abort:  LIT DEADBEEF; HALT
 *   exit:   HALT                       the status is TOS
 *   abs:    DUP; LIT 0; LT; JZ done; NEG; done: RET
 * and TaskArgv, which a main(argc, argv) imports, giving argc 0 and an argv of one NULL entry:
 *   TaskArgv: LIT 0; SWAP; STORE; LIT none; RET; none: 0
 * and __cc_libc_init, which every program object's __cc_entry calls, with nothing to do:
 *   __cc_libc_init: RET
 */

#define HEAP_END 0x00E00000u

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

static void op(Emitter *e, uint32_t slot)
{
    if (e->out != NULL) {
        put_u16(e->out + e->pos, slot);
    }
    e->pos += 2u;
}

static void op_imm(Emitter *e, uint32_t opcode, uint32_t operand)
{
    op(e, 0xfeu | (opcode << 8));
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
    op_imm(&e, OP_JZ, e.pos + 8u); /* past this long JZ and the NEG */
    op(&e, OP_NEG);
    op(&e, OP_RET);
    defined[STUB_ARGV] = e.pos;
    op_imm(&e, OP_LIT, 0);
    op(&e, OP_SWAP);
    op(&e, OP_STORE);
    op_imm(&e, OP_LIT, (e.pos + 8u + 3u) & ~3u); /* word after this long LIT and the RET */
    op(&e, OP_RET);
    if (e.pos % 4u != 0) {
        op(&e, 0xffffu);
    }
    word(&e, 0);
    defined[STUB_LIBC_INIT] = e.pos;
    op(&e, OP_RET);
    return e.pos;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
