/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "native_pack.h"

/* The -S writer: native assembly, of the image's ISA version, that cons32-native assembles to
 * the same bytes as image_write_c32n (spec/abi/c-calling-v1.md#assembly-output). */

static const char *const mnemonics[OP_LAST_NATIVE + 1] = {
    "HALT", "LIT", "DUP", "DROP", "SWAP", "ADD", "SUB", "AND", "OR", "XOR", "EQ", "ULT",
    "LOAD", "STORE", "JMP", "JZ", "CALL", "RET", "CONS", "CAR", "CDR", "TAG", "FIX", "UNFIX",
    "LOADB", "LOADBS", "STOREB", "LOADH", "LOADHS", "STOREH", "SHL", "SHR", "SAR", "MUL", "DIV",
    "MOD", "DIVU", "MODU", "NEG", "NOT", "LT", "GT", "LE", "OVER", "ROT", "PICK", "CALLI",
    "JMPI", "ENTER", "LEAVE", "LDL", "STL", "LEAL", "EI", "DI", "IRET", "SETIVEC", "RDCTX",
    "WRCTX", "SPILL", "SETTVEC", "PAIRSET", "MOVEW", "MOVEB", "FILLW", "FILLB", "OUTW", "NOP",
    NULL, "WAITIRQ", "MOVER", "FILLR", "MOVEK", "XCH", "PUT", "STACKROOM", "LIVEPAIR"
};

const char *op_mnemonic(int op)
{
    return mnemonics[op];
}

static void put_unsigned(Buffer *b, uint32_t v)
{
    char digits[12];
    int n = 0;

    do {
        digits[n++] = (char)('0' + v % 10u);
        v /= 10u;
    } while (v != 0);
    while (n > 0) {
        buf_putc(b, digits[--n]);
    }
}

static void put_hex(Buffer *b, uint32_t v)
{
    static const char hex[] = "0123456789ABCDEF";
    int shift;

    buf_puts(b, "0x");
    for (shift = 28; shift >= 0; shift -= 4) {
        buf_putc(b, hex[(v >> shift) & 0xFu]);
    }
}

/* Small values read best in signed decimal, large ones in hex. */
static void put_number(Buffer *b, uint32_t v, int is_signed)
{
    if (is_signed && v >= 0xFFFF0000u) {
        buf_putc(b, '-');
        put_unsigned(b, 0u - v);
    } else if (v <= 0xFFFFu) {
        put_unsigned(b, v);
    } else {
        put_hex(b, v);
    }
}

static void put_name(Buffer *b, const Image *im, int id)
{
    if (im->syms[id].name != NULL) {
        buf_puts(b, im->syms[id].name);
    } else {
        buf_puts(b, "__L");
        put_unsigned(b, (uint32_t)id);
    }
}

/* A symbol inside the image is written by name; any other address as a number with a comment. */
static void put_operand(Buffer *b, const Image *im, int i)
{
    const Insn *in = &im->code[i];

    if (in->kind == OPND_IMM) {
        put_number(b, in->imm, in->op == OP_LIT || in->op == OP_LDL || in->op == OP_STL ||
                                   in->op == OP_LEAL || in->op == OP_WORD);
        return;
    }
    if (in->imm == 0 && im->syms[in->ref].in_image) {
        put_name(b, im, in->ref);
        return;
    }
    put_hex(b, image_operand(im, i));
    buf_puts(b, " ; ");
    put_name(b, im, in->ref);
    if (in->imm != 0) {
        buf_putc(b, '+');
        put_unsigned(b, in->imm);
    }
}

void asm_write(const Image *im, Buffer *b)
{
    int i;

    buf_puts(b, "; cons32cc output (spec/abi/c-calling-v1.md)\n.version 6\n");
    for (i = 0; i < im->count; i++) {
        const Insn *in = &im->code[i];

        if (in->op == OP_LABEL) {
            put_name(b, im, in->ref);
            buf_puts(b, ":\n");
            continue;
        }
        buf_puts(b, "    ");
        buf_puts(b, in->op == OP_WORD ? ".word" : mnemonics[in->op]);
        if (in->op != OP_WORD && in->kind != OPND_NONE) {
            buf_puts(b, in->size == PACKED_LONG_BYTES ? ".long" : ".short");
        }
        if (in->op == OP_WORD || in->kind != OPND_NONE) {
            buf_putc(b, ' ');
            put_operand(b, im, i);
        }
        buf_putc(b, '\n');
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
