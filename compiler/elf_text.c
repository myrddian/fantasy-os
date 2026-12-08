/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "elf_text.h"

#include <string.h>

/* Packed ELF text is stock instructions only (spec/isa/native-v6.md). The scan finds every
 * instruction start and records the short branches' section-relative targets in one pass, then
 * checks the resulting bitsets. It is table driven: one lookup gives an opcode byte's form, so
 * an instruction's length and legality cost a load and a compare, and only a long instruction
 * touches the starts map, since every halfword but a long operand's two starts an instruction. */

/* Each opcode byte's form. Opcodes left out, 44 and 4B to FD and FF, are no stock instruction.
 * The values let one signed compare pass an ordinary short instruction, one that is legal with
 * no further check and is no transfer: its extension is below its form. A plain opcode admits
 * only extension 0 and one with a non-transfer operand any byte, and the rest admit none. The
 * values are thresholds the fast path in walk relies on: keep PLAIN at 1, OPERAND above 255 and
 * every form that needs a further check, TRANSFER, BAD and LONG, at 0 or below. */
enum { FORM_LONG = -2, FORM_TRANSFER = -1, FORM_BAD = 0, FORM_PLAIN = 1, FORM_OPERAND = 256 };

static const int16_t forms[256] = {
    [OP_HALT] = FORM_PLAIN, [OP_LIT] = FORM_OPERAND, [OP_DUP] = FORM_PLAIN,
    [OP_DROP] = FORM_PLAIN, [OP_SWAP] = FORM_PLAIN, [OP_ADD] = FORM_PLAIN,
    [OP_SUB] = FORM_PLAIN, [OP_AND] = FORM_PLAIN, [OP_OR] = FORM_PLAIN,
    [OP_XOR] = FORM_PLAIN, [OP_EQ] = FORM_PLAIN, [OP_ULT] = FORM_PLAIN,
    [OP_LOAD] = FORM_PLAIN, [OP_STORE] = FORM_PLAIN, [OP_JMP] = FORM_TRANSFER,
    [OP_JZ] = FORM_TRANSFER, [OP_CALL] = FORM_TRANSFER, [OP_RET] = FORM_PLAIN,
    [OP_CONS] = FORM_PLAIN, [OP_CAR] = FORM_PLAIN, [OP_CDR] = FORM_PLAIN,
    [OP_TAG] = FORM_PLAIN, [OP_FIX] = FORM_PLAIN, [OP_UNFIX] = FORM_PLAIN,
    [OP_LOADB] = FORM_PLAIN, [OP_LOADBS] = FORM_PLAIN, [OP_STOREB] = FORM_PLAIN,
    [OP_LOADH] = FORM_PLAIN, [OP_LOADHS] = FORM_PLAIN, [OP_STOREH] = FORM_PLAIN,
    [OP_SHL] = FORM_PLAIN, [OP_SHR] = FORM_PLAIN, [OP_SAR] = FORM_PLAIN,
    [OP_MUL] = FORM_PLAIN, [OP_DIV] = FORM_PLAIN, [OP_MOD] = FORM_PLAIN,
    [OP_DIVU] = FORM_PLAIN, [OP_MODU] = FORM_PLAIN, [OP_NEG] = FORM_PLAIN,
    [OP_NOT] = FORM_PLAIN, [OP_LT] = FORM_PLAIN, [OP_GT] = FORM_PLAIN,
    [OP_LE] = FORM_PLAIN, [OP_OVER] = FORM_PLAIN, [OP_ROT] = FORM_PLAIN,
    [OP_PICK] = FORM_OPERAND, [OP_CALLI] = FORM_PLAIN, [OP_JMPI] = FORM_PLAIN,
    [OP_ENTER] = FORM_OPERAND, [OP_LEAVE] = FORM_PLAIN, [OP_LDL] = FORM_OPERAND,
    [OP_STL] = FORM_OPERAND, [OP_LEAL] = FORM_OPERAND, [OP_EI] = FORM_PLAIN,
    [OP_DI] = FORM_PLAIN, [OP_IRET] = FORM_PLAIN, [OP_SETIVEC] = FORM_PLAIN,
    [OP_RDCTX] = FORM_OPERAND, [OP_WRCTX] = FORM_OPERAND, [OP_SPILL] = FORM_PLAIN,
    [OP_SETTVEC] = FORM_PLAIN, [OP_PAIRSET] = FORM_PLAIN, [OP_MOVEW] = FORM_PLAIN,
    [OP_MOVEB] = FORM_PLAIN, [OP_FILLW] = FORM_PLAIN, [OP_FILLB] = FORM_PLAIN,
    [OP_OUTW] = FORM_PLAIN, [OP_NOP] = FORM_PLAIN, [OP_WAITIRQ] = FORM_PLAIN,
    [OP_MOVER] = FORM_PLAIN, [OP_FILLR] = FORM_PLAIN, [OP_MOVEK] = FORM_PLAIN,
    [OP_XCH] = FORM_OPERAND, [OP_PUT] = FORM_OPERAND, [OP_STACKROOM] = FORM_PLAIN,
    [OP_LIVEPAIR] = FORM_PLAIN, [0xfe] = FORM_LONG,
};

uint32_t elf_text_map_bytes(uint32_t size)
{
    return size / 16u + (size % 16u != 0);
}

int elf_text_transfer(Op op)
{
    return op == OP_JMP || op == OP_JZ || op == OP_CALL;
}

/* Whether op takes an operand, so it may follow a long prefix and has any short extension. */
static int has_operand(uint32_t op)
{
    return forms[op] == FORM_OPERAND || forms[op] == FORM_TRANSFER;
}

/* The bit of an even offset's halfword in its byte of a map. A macro, as the scan's hot path
 * would otherwise pay a call for each use. */
#define MAP_BIT(offset) ((uint8_t)(1u << (((offset) >> 1) & 7u)))

int elf_text_start(const ElfText *text, uint32_t offset)
{
    return offset < text->size && offset % 2u == 0 &&
           (text->starts[offset / 16u] & MAP_BIT(offset)) != 0;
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

int elf_text_decode(const ElfText *text, uint32_t offset, ElfInstruction *out)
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
    if (forms[op] == FORM_BAD || (forms[op] == FORM_PLAIN && extension != 0)) {
        return 0;
    }
    out->op = op;
    out->size = 2;
    out->operand = short_operand(op, offset, extension);
    return 1;
}

/* Each relocation in .rel.text asks this, so the start test is inline rather than a call. */
int elf_text_long(const ElfText *text, uint32_t offset, ElfInstruction *out)
{
    uint32_t pc = offset - 2u;
    const uint8_t *at;
    int32_t form;

    if (offset < 2u || offset % 2u != 0 || pc >= text->size || text->size - pc < 6u ||
        (text->starts[pc / 16u] & MAP_BIT(pc)) == 0) {
        return 0;
    }
    at = text->bytes + pc;
    form = forms[at[1]];
    if (at[0] != 0xfeu || (form != FORM_OPERAND && form != FORM_TRANSFER)) {
        return 0;
    }
    out->op = (Op)at[1];
    out->size = 6;
    out->operand = (uint32_t)at[2] | ((uint32_t)at[3] << 8) | ((uint32_t)at[4] << 16) |
                   ((uint32_t)at[5] << 24);
    return 1;
}

int elf_text_operand(const ElfText *text, uint32_t offset, Op *op)
{
    ElfInstruction instruction;

    if (!elf_text_long(text, offset, &instruction)) {
        return 0;
    }
    *op = instruction.op;
    return 1;
}

/* Walks the text from offset 0. The starts map begins with every halfword set. This loop is the
 * hot path of every program load, so an ordinary short instruction costs two byte loads, one
 * table lookup and a compare. A short transfer marks its target, which must lie in the text,
 * and a long instruction clears its operand's two halfwords from the starts map. */
static int walk(const ElfText *text, uint8_t *targets)
{
    const uint8_t *p = text->bytes;
    const uint8_t *end = p + text->size;
    uint32_t pc;

    for (;;) {
        int32_t form;

        while (p < end && (int32_t)p[1] < forms[p[0]]) {
            p += 2;
        }
        if (p == end) {
            return 1;
        }
        form = forms[p[0]];
        pc = (uint32_t)(p - text->bytes);
        if (form == FORM_TRANSFER) {
            uint32_t target = pc + 2u + 2u * signed_byte(p[1]);

            if (target >= text->size) {
                return 0;
            }
            targets[target / 16u] |= MAP_BIT(target);
            p += 2;
            continue;
        }
        form = forms[p[1]];
        if (forms[p[0]] != FORM_LONG || end - p < 6 ||
            (form != FORM_OPERAND && form != FORM_TRANSFER)) {
            return 0;
        }
        text->starts[(pc + 2u) / 16u] &= (uint8_t)~MAP_BIT(pc + 2u);
        text->starts[(pc + 4u) / 16u] &= (uint8_t)~MAP_BIT(pc + 4u);
        p += 6;
    }
}

/* Sets the starts bit of every halfword of the text and clears the last byte's bits past it. */
static void fill_starts(const ElfText *text, uint32_t map)
{
    uint32_t tail = (text->size / 2u) % 8u;

    memset(text->starts, 0xff, map);
    if (tail != 0) {
        text->starts[map - 1u] = (uint8_t)((1u << tail) - 1u);
    }
}

int elf_text_scan(const ElfText *text, uint8_t *targets)
{
    uint32_t map = elf_text_map_bytes(text->size);
    uint32_t i;

    if (text->size % 2u != 0) {
        return 0;
    }
    fill_starts(text, map);
    memset(targets, 0, map);
    if (!walk(text, targets)) {
        return 0;
    }
    for (i = 0; i < map; i++) {
        if ((targets[i] & ~text->starts[i]) != 0) {
            return 0;
        }
    }
    return 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
