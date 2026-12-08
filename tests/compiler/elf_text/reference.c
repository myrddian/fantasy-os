/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "reference.h"

#include <string.h>

/* The packed text decoder as it stood before the table-driven scan (compiler/elf_text.c at
 * 8551235), kept unchanged but for its names as the oracle of the differential test. It decodes
 * every instruction with a switch and sets one starts bit per instruction. */

static int ref_transfer(Op op)
{
    return op == OP_JMP || op == OP_JZ || op == OP_CALL;
}

static int has_operand(Op op)
{
    switch (op) {
    case OP_LIT:
    case OP_JMP:
    case OP_JZ:
    case OP_CALL:
    case OP_PICK:
    case OP_XCH:
    case OP_PUT:
    case OP_ENTER:
    case OP_LDL:
    case OP_STL:
    case OP_LEAL:
    case OP_RDCTX:
    case OP_WRCTX:
        return 1;
    default:
        return 0;
    }
}

static uint8_t bit(uint32_t offset)
{
    return (uint8_t)(1u << ((offset / 2u) % 8u));
}

int ref_start(const ElfText *text, uint32_t offset)
{
    return offset < text->size && offset % 2u == 0 &&
           (text->starts[offset / 16u] & bit(offset)) != 0;
}

static uint32_t signed_byte(uint8_t value)
{
    return value < 128u ? value : (uint32_t)value - 256u;
}

static uint32_t short_operand(Op op, uint32_t pc, uint8_t extension)
{
    switch (op) {
    case OP_LIT:
        return signed_byte(extension);
    case OP_JMP:
    case OP_JZ:
    case OP_CALL:
        return pc + 2u + 2u * signed_byte(extension);
    case OP_ENTER:
        return 4u * extension;
    case OP_LDL:
    case OP_STL:
    case OP_LEAL:
        return 0u - 4u * ((uint32_t)extension + 1u);
    case OP_PICK:
    case OP_XCH:
    case OP_PUT:
    case OP_RDCTX:
    case OP_WRCTX:
        return extension;
    default:
        return 0;
    }
}

int ref_decode(const ElfText *text, uint32_t offset, ElfInstruction *out)
{
    const uint8_t *bytes;
    Op op;
    uint8_t extension;

    if (offset % 2u != 0 || offset >= text->size || text->size - offset < 2u) {
        return 0;
    }
    bytes = text->bytes + offset;
    op = (Op)bytes[0];
    extension = bytes[1];
    if (op == 0xfeu) {
        op = (Op)extension;
        if (text->size - offset < 6u || !has_operand(op)) {
            return 0;
        }
        out->op = op;
        out->size = 6;
        out->operand = (uint32_t)bytes[2] | ((uint32_t)bytes[3] << 8) |
                       ((uint32_t)bytes[4] << 16) | ((uint32_t)bytes[5] << 24);
        return 1;
    }
    if ((op > OP_NOP && op < OP_WAITIRQ) || op > OP_LAST_NATIVE ||
        (!has_operand(op) && extension != 0)) {
        return 0;
    }
    out->op = op;
    out->size = 2;
    out->operand = short_operand(op, offset, extension);
    return 1;
}

int ref_operand(const ElfText *text, uint32_t offset, Op *op)
{
    ElfInstruction instruction;

    if (offset < 2u || !ref_start(text, offset - 2u) ||
        !ref_decode(text, offset - 2u, &instruction) || instruction.size != 6u) {
        return 0;
    }
    *op = instruction.op;
    return 1;
}

int ref_scan(const ElfText *text, uint8_t *targets)
{
    uint32_t map = text->size / 16u + (text->size % 16u != 0);
    uint32_t pc = 0;
    uint32_t i;

    if (text->size % 2u != 0) {
        return 0;
    }
    memset(text->starts, 0, map);
    memset(targets, 0, map);
    while (pc < text->size) {
        ElfInstruction instruction;

        if (!ref_decode(text, pc, &instruction)) {
            return 0;
        }
        text->starts[pc / 16u] |= bit(pc);
        if (instruction.size == 2u && ref_transfer(instruction.op)) {
            uint32_t target = instruction.operand;

            if (target >= text->size) {
                return 0;
            }
            targets[target / 16u] |= bit(target);
        }
        pc += instruction.size;
    }
    for (i = 0; i < map; i++) {
        if ((targets[i] & ~text->starts[i]) != 0) {
            return 0;
        }
    }
    return 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
