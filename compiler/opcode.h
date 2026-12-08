/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_COMPILER_OPCODE_H
#define CONS32_COMPILER_OPCODE_H

/* The native opcodes, shared by code generation and the HolyC32 asm block parser. */

/* Opcodes 00–3B of native ISA v2, 3C of v3 and 3D of v5, 3E–42 of v5.1, 43 and 45 of v6, the
 * rectangle operations 46–48 (ADR 0029), the stack exchanges 49–4A (ADR 0033), then the
 * pseudo entries. */
typedef enum Op {
    OP_HALT, OP_LIT, OP_DUP, OP_DROP, OP_SWAP, OP_ADD, OP_SUB, OP_AND, OP_OR, OP_XOR, OP_EQ,
    OP_ULT, OP_LOAD, OP_STORE, OP_JMP, OP_JZ, OP_CALL, OP_RET, OP_CONS, OP_CAR, OP_CDR, OP_TAG,
    OP_FIX, OP_UNFIX, OP_LOADB, OP_LOADBS, OP_STOREB, OP_LOADH, OP_LOADHS, OP_STOREH, OP_SHL,
    OP_SHR, OP_SAR, OP_MUL, OP_DIV, OP_MOD, OP_DIVU, OP_MODU, OP_NEG, OP_NOT, OP_LT, OP_GT,
    OP_LE, OP_OVER, OP_ROT, OP_PICK, OP_CALLI, OP_JMPI, OP_ENTER, OP_LEAVE, OP_LDL, OP_STL,
    OP_LEAL, OP_EI, OP_DI, OP_IRET, OP_SETIVEC, OP_RDCTX, OP_WRCTX, OP_SPILL,
    OP_SETTVEC, OP_PAIRSET,
    OP_MOVEW, OP_MOVEB, OP_FILLW, OP_FILLB, OP_OUTW,
    OP_NOP,
    OP_WAITIRQ = 0x45,
    OP_MOVER, OP_FILLR, OP_MOVEK,
    OP_XCH, OP_PUT,
    OP_STACKROOM, OP_LIVEPAIR,
    OP_LAST_NATIVE = OP_LIVEPAIR,
    OP_WORD,  /* a data word: its operand */
    OP_LABEL  /* defines symbol ref at this address; occupies nothing */
} Op;

typedef enum NativeForm { NATIVE_AUTO, NATIVE_SHORT, NATIVE_LONG } NativeForm;

/* asm_out.c: the assembly mnemonic of a native opcode (0 to OP_LAST_NATIVE). */
const char *op_mnemonic(int op);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
