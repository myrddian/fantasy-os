/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "emit.h"

#include <stdio.h>

/* LIT.long half-word ordering (compiler/image_parity.c): a LIT.long at an odd half-word that feeds
 * a commutative operation moves before the code of the other operand when that puts it on an even
 * half-word, and every depth in that code that reaches below it grows by one. */

static int failures;

#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #cond);   \
            failures++;                                                                \
        }                                                                              \
    } while (0)

#define WIDE 0x12345678u

/* Lays out the n operations ops with operands imms (WIDE for the LIT.long), then RET, and writes
 * the laid out operations and operands back. */
static void laid_out(Op *ops, uint32_t *imms, int n)
{
    Image im;
    int i;

    image_init(&im);
    for (i = 0; i < n; i++) {
        if (ops[i] == OP_LIT || ops[i] == OP_PICK) {
            emit_imm(&im, ops[i], imms[i]);
        } else {
            emit_op(&im, ops[i]);
        }
    }
    emit_op(&im, OP_RET);
    CHECK(image_layout(&im, 0) == IMAGE_LAID_OUT);
    CHECK(im.count == n + 1);
    for (i = 0; i < n && i < im.count; i++) {
        ops[i] = im.code[i].op;
        imms[i] = im.code[i].imm;
    }
    image_free(&im);
}

/* x << 2 + WIDE, x on top: the literal moves to the front and the DUP of x becomes OVER. */
static void index_sum(void)
{
    Op ops[] = { OP_DUP, OP_LIT, OP_SHL, OP_LIT, OP_ADD };
    uint32_t imms[] = { 0, 2, 0, WIDE, 0 };

    laid_out(ops, imms, 5);
    CHECK(ops[0] == OP_LIT && imms[0] == WIDE);
    CHECK(ops[1] == OP_OVER && ops[2] == OP_LIT && imms[2] == 2 && ops[3] == OP_SHL);
    CHECK(ops[4] == OP_ADD);
}

/* PICK 3 & WIDE: the PICK reaches one deeper. LT takes its operands the other way round as GT. */
static void deeper_and_swapped(Op use, Op want)
{
    Op ops[] = { OP_PICK, OP_LIT, OP_ADD };
    uint32_t imms[] = { 3, WIDE, 0 };

    ops[2] = use;
    laid_out(ops, imms, 3);
    CHECK(ops[0] == OP_LIT && imms[0] == WIDE);
    CHECK(ops[1] == OP_PICK && imms[1] == 4);
    CHECK(ops[2] == want);
}

/* Each case leaves the code as it was. */
static void unchanged(const Op *want_ops, const uint32_t *want_imms, int n)
{
    Op ops[8];
    uint32_t imms[8];
    int i;

    for (i = 0; i < n; i++) {
        ops[i] = want_ops[i];
        imms[i] = want_imms[i];
    }
    laid_out(ops, imms, n);
    for (i = 0; i < n; i++) {
        CHECK(ops[i] == want_ops[i] && imms[i] == want_imms[i]);
    }
}

static void kept(void)
{
    /* SUB is not commutative. */
    static const Op sub[] = { OP_PICK, OP_LIT, OP_SUB };
    static const uint32_t sub_imms[] = { 3, WIDE, 0 };
    /* Already even. */
    static const Op even[] = { OP_DUP, OP_PICK, OP_LIT, OP_ADD };
    static const uint32_t even_imms[] = { 0, 3, WIDE, 0 };
    /* The move would put the other LIT.long on an odd half-word: nothing gained. */
    static const Op pair[] = { OP_LIT, OP_LIT, OP_ADD };
    static const uint32_t pair_imms[] = { WIDE, WIDE, 0 };
    /* PICK 62 cannot reach one deeper and stay near. */
    static const Op far[] = { OP_PICK, OP_LIT, OP_ADD };
    static const uint32_t far_imms[] = { 62, WIDE, 0 };
    /* The other operand would start at an odd half-word too. */
    static const Op odd[] = { OP_DUP, OP_PICK, OP_NEG, OP_LIT, OP_ADD };
    static const uint32_t odd_imms[] = { 0, 3, 0, WIDE, 0 };

    unchanged(sub, sub_imms, 3);
    unchanged(even, even_imms, 4);
    unchanged(pair, pair_imms, 3);
    unchanged(far, far_imms, 3);
    unchanged(odd, odd_imms, 5);
}

/* A jump lands between the other operand's code and the literal: nothing moves past the label. */
static void label_between(void)
{
    Image im;
    int join;

    image_init(&im);
    join = image_new_id(&im);
    emit_imm(&im, OP_PICK, 3);
    emit_label(&im, join);
    emit_imm(&im, OP_LIT, WIDE);
    emit_op(&im, OP_ADD);
    emit_ref(&im, OP_JMP, join, 0);
    CHECK(image_layout(&im, 0) == IMAGE_LAID_OUT);
    CHECK(im.code[0].op == OP_PICK && im.code[0].imm == 3);
    CHECK(im.code[1].op == OP_LABEL && im.code[2].op == OP_LIT && im.code[3].op == OP_ADD);
    image_free(&im);
}

/* A label between the literal and the operation: the operation may be reached from elsewhere with
 * other operands, so nothing moves. */
static void label_before_use(void)
{
    Image im;
    int join;

    image_init(&im);
    join = image_new_id(&im);
    emit_imm(&im, OP_PICK, 3);
    emit_imm(&im, OP_LIT, WIDE);
    emit_label(&im, join);
    emit_op(&im, OP_ADD);
    emit_ref(&im, OP_JMP, join, 0);
    CHECK(image_layout(&im, 0) == IMAGE_LAID_OUT);
    CHECK(im.code[0].op == OP_PICK && im.code[0].imm == 3 && im.code[1].op == OP_LIT);
    image_free(&im);
}

/* DUP, a data word, PICK 3, LIT.long, ADD. In an image the word is placed in the text at a word
 * address, so the PICK starts a word and the odd literal moves before it; in an object the word
 * goes to the data section, the PICK is at an odd half-word and the literal at an even one. */
static void word_between(int object)
{
    Image im;
    int i;

    image_init(&im);
    emit_op(&im, OP_DUP);
    emit_imm(&im, OP_WORD, 7);
    emit_imm(&im, OP_PICK, 3);
    emit_imm(&im, OP_LIT, WIDE);
    emit_op(&im, OP_ADD);
    emit_op(&im, OP_RET);
    CHECK(image_layout(&im, object) == IMAGE_LAID_OUT);
    i = 2;
    if (object) {
        CHECK(im.code[i].op == OP_PICK && im.code[i].imm == 3 && im.code[i + 1].op == OP_LIT);
    } else {
        CHECK(im.code[i].op == OP_LIT && im.code[i + 1].op == OP_PICK && im.code[i + 1].imm == 4);
    }
    image_free(&im);
}

int parity_test(void)
{
    label_between();
    label_before_use();
    word_between(0);
    word_between(1);
    index_sum();
    deeper_and_swapped(OP_ADD, OP_ADD);
    deeper_and_swapped(OP_LT, OP_GT);
    deeper_and_swapped(OP_GT, OP_LT);
    kept();
    return failures;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
