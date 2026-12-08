/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "check.h"

/* The hand-made cases of elf-text-check, each with its expected verdict written out apart from
 * the decoder: every opcode and extension byte, relocations off a long operand, branches into
 * long operands and truncated texts. Each also goes through the differential compare. */

static uint8_t starts[8];

void expect(const uint8_t *bytes, uint32_t size, int accepted, const char *what)
{
    if (compare(bytes, size, 1) != accepted) {
        fail(what, size, 0);
    }
}

/* The stock opcodes with an operand (spec/isa/native-v6.md), listed apart from the decoder. */
static int takes_operand(uint32_t op)
{
    static const uint8_t operands[] = {0x01, 0x0e, 0x0f, 0x10, 0x2d, 0x30, 0x32, 0x33, 0x34, 0x39, 0x3a,
                                       0x49, 0x4a};
    uint32_t i;

    for (i = 0; i < sizeof operands; i++) {
        if (operands[i] == op) {
            return 1;
        }
    }
    return 0;
}

/* Every opcode byte with every extension, short, long and truncated. A lone short transfer
 * decodes with any extension but scans only as a branch to itself, extension FF. */
void check_every_opcode(void)
{
    uint32_t op;
    uint32_t extension;

    for (op = 0; op < 256u; op++) {
        int stock = op <= 0x4cu && op != 0x44u;
        int transfer = op == 0x0eu || op == 0x0fu || op == 0x10u;

        for (extension = 0; extension < 256u; extension++) {
            uint8_t text[8] = {(uint8_t)op, (uint8_t)extension, 1, 2, 3, 4, 0x05, 0x00};
            uint8_t wide[6] = {0xfe, (uint8_t)op, 1, 2, 3, 4};
            int legal = stock && (takes_operand(op) || extension == 0);
            int short_ok = legal && (!transfer || extension == 0xffu);
            ElfText one = {text, 2, starts};
            ElfText six = {wide, 6, starts};
            ElfInstruction ins;

            expect(text, 2, short_ok, "a short instruction's legality");
            if (legal != (elf_text_decode(&one, 0, &ins) && ins.size == 2u)) {
                fail("a short instruction's length", 2, op);
            }
            expect(wide, 6, takes_operand(op), "a long instruction's legality");
            expect(wide, 4, 0, "a truncated long instruction");
            expect(wide, 2, 0, "a long prefix alone");
            if (takes_operand(op) != (elf_text_decode(&six, 0, &ins) && ins.size == 6u &&
                                      ins.operand == 0x04030201u)) {
                fail("a long instruction's length", 6, op);
            }
        }
    }
}

/* LIT.long, CALL.long, ADD: only the operand offsets 2 and 8 are relocatable long operands. */
void check_relocation_offsets(void)
{
    static const uint8_t text[14] = {0xfe, 0x01, 0, 0, 0, 0, 0xfe, 0x10, 8, 0, 0, 0, 0x05, 0};
    ElfText fresh = {text, sizeof text, starts};
    ElfInstruction ins;
    uint8_t targets[8];
    uint32_t offset;

    expect(text, sizeof text, 1, "the relocation fixture");
    if (!elf_text_scan(&fresh, targets)) {
        fail("the relocation fixture's own scan", sizeof text, 0);
    }
    for (offset = 0; offset < sizeof text + 4u; offset++) {
        int want = offset == 2u || offset == 8u;

        if (elf_text_long(&fresh, offset, &ins) != want) {
            fail("a relocation mid-instruction or off a long operand", sizeof text, offset);
        }
    }
    if (!elf_text_long(&fresh, 8, &ins) || ins.op != OP_CALL || ins.operand != 8u) {
        fail("the CALL.long operand", sizeof text, 8);
    }
}

/* Branches into a long operand, forward and back, to a start, and past either end. */
void check_branches(void)
{
    static const uint8_t forward[8] = {0x0e, 0x01, 0xfe, 0x01, 0, 0, 0, 0};
    static const uint8_t back[8] = {0xfe, 0x01, 0, 0, 0, 0, 0x0e, 0xfe};
    static const uint8_t to_start[8] = {0xfe, 0x01, 0, 0, 0, 0, 0x0e, 0xfc};
    static const uint8_t past_end[4] = {0x05, 0x00, 0x0f, 0x00};
    static const uint8_t before[4] = {0x05, 0x00, 0x10, 0xfd};
    static const uint8_t truncated[10] = {0x05, 0x00, 0x02, 0x00, 0xfe, 0x01, 0, 0, 0, 0};

    expect(forward, 8, 0, "a branch forward into a long operand");
    expect(back, 8, 0, "a branch back into a long operand");
    expect(to_start, 8, 1, "a branch back to a long instruction");
    expect(past_end, 4, 0, "a branch past the end");
    expect(before, 4, 0, "a branch before the start");
    expect(truncated, 10, 1, "a complete last long instruction");
    expect(truncated, 8, 0, "a truncated last instruction");
    expect(truncated, 9, 0, "an odd text size");
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
