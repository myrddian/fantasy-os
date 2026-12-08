/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa_lower.h"

#include <stdio.h>
#include <string.h>

static void emit_shuffle_op(Image *im, Op op, uint32_t operand)
{
    if (op == OP_XCH || op == OP_PICK || op == OP_PUT) {
        emit_imm(im, op, operand);
    } else {
        emit_op(im, op);
    }
}

static int pair(Op first, uint32_t index, Op second, uint32_t operand, int pinned,
                int length, Op last)
{
    Image im;
    Insn original[2];
    int n;
    int ok;

    image_init(&im);
    emit_shuffle_op(&im, first, index);
    emit_shuffle_op(&im, second, operand);
    im.code[0].fixed = (uint8_t)(pinned & 1);
    im.code[1].fixed = (uint8_t)(pinned >> 1);
    memcpy(original, im.code, sizeof original);
    n = ssa_shuffle(im.code, im.count);
    ok = n == length && (length == 0 || im.code[length - 1].op == last);
    if (length == 2) {
        ok = ok && memcmp(original, im.code, sizeof original) == 0;
    }
    if (!ok) {
        fprintf(stderr, "shuffle: pair %d %d, expected %d entries, got %d\n", first, second, length, n);
    }
    image_free(&im);
    return !ok;
}

/* A label, emitted jump-table word or effectful instruction stops the matcher. */
static int barrier(Op middle)
{
    Image im;
    Insn original[3];
    int n;

    image_init(&im);
    emit_op(&im, OP_SWAP);
    if (middle == OP_LABEL) {
        emit_label(&im, image_new_id(&im));
    } else if (middle == OP_WORD) {
        emit_ref(&im, middle, image_new_id(&im), 0);
    } else {
        emit_op(&im, middle);
    }
    emit_op(&im, OP_ADD);
    memcpy(original, im.code, sizeof original);
    n = ssa_shuffle(im.code, im.count);
    n = n != 3 || memcmp(original, im.code, sizeof original) != 0;
    image_free(&im);
    return n;
}

/* Run the four operations with a live word below TOS; the unsigned sum may wrap. */
static int updated_stack(const Insn *ops, int n, uint32_t value, uint32_t addend)
{
    uint32_t stack[4] = {0xc0ffeeu, value};
    int depth = 2;
    int i;

    for (i = 0; i < n; i++) {
        switch (ops[i].op) {
        case OP_DUP:
            stack[depth] = stack[depth - 1];
            depth++;
            break;
        case OP_LIT:
            stack[depth++] = ops[i].imm;
            break;
        case OP_ADD:
            depth--;
            stack[depth - 1] += stack[depth];
            break;
        case OP_PUT:
            depth--;
            stack[depth - 1] = stack[depth];
            break;
        default: return 0;
        }
    }
    return depth == 2 && stack[0] == 0xc0ffeeu && stack[1] == value + addend;
}

static int update_test(uint32_t addend, Op op, uint32_t slot, int symbolic, int pin, int effect)
{
    Image im;
    Insn original[4];
    int n;
    int bad;

    image_init(&im);
    emit_op(&im, OP_DUP);
    if (symbolic) {
        emit_ref(&im, OP_LIT, image_new_id(&im), addend);
    } else {
        emit_imm(&im, OP_LIT, addend);
    }
    emit_op(&im, op);
    emit_imm(&im, OP_PUT, slot);
    if (pin >= 0) {
        im.code[pin].fixed = 1;
    }
    if (effect >= 0) {
        im.code[effect].effect = 1;
    }
    memcpy(original, im.code, sizeof original);
    n = ssa_shuffle(im.code, im.count);
    if (pin >= 0 || effect >= 0 || symbolic || op != OP_ADD || slot != 1) {
        bad = n != 4 || memcmp(im.code, original, sizeof original) != 0;
    } else {
        bad = n != 2 || memcmp(im.code, &original[1], 2 * sizeof *original) != 0 ||
              !updated_stack(original, 4, 0xfffffffeu, addend) ||
              !updated_stack(im.code, n, 0xfffffffeu, addend);
    }
    image_free(&im);
    return bad;
}

int shuffle_test(void)
{
    int failures = 0;
    int i;

    failures += update_test(1, OP_ADD, 1, 0, -1, -1);
    failures += update_test(0x80000000u, OP_ADD, 1, 0, -1, -1);
    failures += update_test(2, OP_ADD, 1, 1, -1, -1);
    failures += update_test(2, OP_SUB, 1, 0, -1, -1);
    failures += update_test(2, OP_ADD, 2, 0, -1, -1);
    for (i = 0; i < 4; i++) {
        failures += update_test(2, OP_ADD, 1, 0, i, -1);
        failures += update_test(2, OP_ADD, 1, 0, -1, i);
    }


    failures += pair(OP_SWAP, 0, OP_ADD, 0, 0, 1, OP_ADD);
    failures += pair(OP_XCH, 1, OP_MUL, 0, 0, 1, OP_MUL);
    failures += pair(OP_SWAP, 0, OP_LT, 0, 0, 1, OP_GT);
    failures += pair(OP_SWAP, 0, OP_GT, 0, 0, 1, OP_LT);
    failures += pair(OP_SWAP, 0, OP_ULT, 0, 0, 2, OP_ULT);
    failures += pair(OP_PICK, 2, OP_PUT, 3, 0, 0, OP_LABEL);
    failures += pair(OP_PICK, 2, OP_DROP, 0, 0, 0, OP_LABEL);
    failures += pair(OP_XCH, 2, OP_ADD, 0, 0, 2, OP_ADD);
    failures += pair(OP_SWAP, 0, OP_ADD, 0, 1, 2, OP_ADD);
    failures += pair(OP_PICK, 2, OP_PUT, 2, 0, 2, OP_PUT);
    failures += pair(OP_SWAP, 0, OP_SUB, 0, 0, 2, OP_SUB);
    failures += pair(OP_SWAP, 0, OP_ADD, 0, 2, 2, OP_ADD);
    failures += pair(OP_PICK, 2, OP_DROP, 0, 2, 2, OP_DROP);
    failures += pair(OP_DUP, 0, OP_PUT, 1, 0, 0, OP_LABEL);
    failures += pair(OP_OVER, 0, OP_PUT, 2, 0, 0, OP_LABEL);
    failures += pair(OP_PICK, 61, OP_PUT, 62, 0, 0, OP_LABEL);
    failures += pair(OP_PICK, 62, OP_DROP, 0, 0, 0, OP_LABEL);
    failures += pair(OP_PICK, 62, OP_PUT, 63, 0, 2, OP_PUT);
    failures += pair(OP_PICK, 63, OP_DROP, 0, 0, 2, OP_DROP);
    failures += barrier(OP_LABEL);
    failures += barrier(OP_WORD);
    failures += barrier(OP_LOAD);
    return failures;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
