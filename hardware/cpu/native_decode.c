/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "native_decode.h"

#define LONG_PREFIX UINT32_C(0xfe)
#define BYTE_MASK UINT32_C(0xff)

typedef enum {
    NO_OPERAND,
    SIGNED_BYTE,
    BRANCH_DELTA,
    STACK_DEPTH,
    FRAME_BYTES,
    FRAME_OFFSET,
    CONTEXT_SELECTOR,
} OperandKind;

static OperandKind operand_kind(uint32_t opcode)
{
    /* Unlisted bytes have NO_OPERAND. A saved IR supplied by snapshot validation is a full word. */
    static const uint8_t kinds[256] = {
        [0x01] = SIGNED_BYTE,      /* LIT */
        [0x0e] = BRANCH_DELTA,     /* JMP */
        [0x0f] = BRANCH_DELTA,     /* JZ */
        [0x10] = BRANCH_DELTA,     /* CALL */
        [0x2d] = STACK_DEPTH,      /* PICK */
        [0x30] = FRAME_BYTES,      /* ENTER */
        [0x32] = FRAME_OFFSET,     /* LDL */
        [0x33] = FRAME_OFFSET,     /* STL */
        [0x34] = FRAME_OFFSET,     /* LEAL */
        [0x39] = CONTEXT_SELECTOR, /* RDCTX */
        [0x3a] = CONTEXT_SELECTOR, /* WRCTX */
        [0x49] = STACK_DEPTH,      /* XCH */
        [0x4a] = STACK_DEPTH,      /* PUT */
    };
    return opcode <= BYTE_MASK ? (OperandKind)kinds[opcode] : NO_OPERAND;
}

bool native_operand_opcode(uint32_t opcode)
{
    return operand_kind(opcode) != NO_OPERAND;
}

uint32_t native_dispatch_index(const NativeInstruction *instruction)
{
    bool far = instruction->operand > NATIVE_NEAR_DEPTH &&
               operand_kind(instruction->opcode) == STACK_DEPTH;
    return instruction->opcode + (far ? NATIVE_FAR_DISPATCH : 0u);
}

static uint32_t decode_short(OperandKind kind, uint32_t byte, uint32_t pc)
{
    /* Unsigned arithmetic gives a sign-extended byte and modulo-2^32 control addresses. */
    uint32_t signed_byte = (byte ^ UINT32_C(0x80)) - UINT32_C(0x80);
    switch (kind) {
    case SIGNED_BYTE:
        return signed_byte;
    case BRANCH_DELTA:
        return pc + NATIVE_SLOT_BYTES + NATIVE_SLOT_BYTES * signed_byte;
    case FRAME_BYTES:
        return 4u * byte;
    case FRAME_OFFSET:
        return 0u - 4u * (byte + 1u);
    default:
        return byte;
    }
}

bool native_decode_header(uint32_t slot, uint32_t pc, NativeInstruction *instruction)
{
    uint32_t opcode = slot & BYTE_MASK;
    uint32_t byte = slot >> 8;
    if (opcode == LONG_PREFIX) {
        if (!native_operand_opcode(byte)) {
            return false;
        }
        *instruction =
            (NativeInstruction){.opcode = byte, .length = NATIVE_LONG_BYTES, .has_operand = true};
        return true;
    }

    OperandKind kind = operand_kind(opcode);
    if (opcode > NATIVE_LAST_OPCODE || (kind == NO_OPERAND && byte != 0)) {
        return false;
    }
    *instruction = (NativeInstruction){.opcode = opcode,
                                       .length = NATIVE_SLOT_BYTES,
                                       .operand = decode_short(kind, byte, pc),
                                       .has_operand = kind != NO_OPERAND};
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
