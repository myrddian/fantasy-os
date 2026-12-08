/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "emit.h"

#include <stdio.h>

/* Loop-head alignment (compiler/image_layout.c): a label run holding an aligned label starts at a
 * word address, with a 2-byte NOP when it would start at an odd half-word and nothing when it
 * already starts at a word. The NOP goes after the nearest earlier JMP when there is one, else
 * just before the run (compiler/image_parity.c). */

static int failures;

#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #cond);   \
            failures++;                                                                \
        }                                                                              \
    } while (0)

static int count_op(const Image *im, Op op)
{
    int n = 0;
    int i;

    for (i = 0; i < im->count; i++) {
        n += im->code[i].op == op;
    }
    return n;
}

/* skip short instructions, then an aligned head with a short body and a jump back to it. */
static void head_after(int skip, uint32_t *address, int *nops)
{
    Image im;
    int head;
    int other;
    int i;

    image_init(&im);
    head = image_new_id(&im);
    other = image_new_id(&im);
    for (i = 0; i < skip; i++) {
        emit_op(&im, OP_DUP);
    }
    emit_label(&im, other);
    emit_label(&im, head);
    emit_op(&im, OP_DROP);
    emit_ref(&im, OP_JMP, head, 0);
    emit_op(&im, OP_RET);
    im.syms[head].align = 1;
    CHECK(image_layout(&im, 0) == IMAGE_LAID_OUT);
    *address = im.syms[head].addr;
    *nops = count_op(&im, OP_NOP);
    CHECK(im.syms[other].addr == im.syms[head].addr);
    image_free(&im);
}

/* skip short instructions, a JMP past the loop, between more, then the aligned head: the pad goes
 * just after the JMP, where no path runs it. Sets *pad to its index and *address to the head's. */
static void head_after_jump(int between, int *pad, uint32_t *address)
{
    Image im;
    int head;
    int past;
    int i;

    image_init(&im);
    head = image_new_id(&im);
    past = image_new_id(&im);
    emit_op(&im, OP_DUP);
    emit_ref(&im, OP_JMP, past, 0);
    for (i = 0; i < between; i++) {
        emit_op(&im, OP_DUP);
    }
    emit_label(&im, head);
    emit_op(&im, OP_DROP);
    emit_ref(&im, OP_JMP, head, 0);
    emit_label(&im, past);
    emit_op(&im, OP_RET);
    im.syms[head].align = 1;
    CHECK(image_layout(&im, 0) == IMAGE_LAID_OUT);
    *address = im.syms[head].addr;
    *pad = -1;
    for (i = 0; i < im.count; i++) {
        *pad = im.code[i].op == OP_NOP ? i : *pad;
    }
    image_free(&im);
}

/* As head_after_jump(3), with a branch target between the JMP and the head that a JZ after the
 * loop reaches: the pad goes before that label too, so the JZ's path does not run it either. */
static void target_between(void)
{
    Image im;
    int head;
    int past;
    int mid;
    uint32_t pad_at = 0;
    int pad = -1;
    int i;

    image_init(&im);
    head = image_new_id(&im);
    past = image_new_id(&im);
    mid = image_new_id(&im);
    emit_op(&im, OP_DUP);
    emit_ref(&im, OP_JMP, past, 0);
    emit_label(&im, mid);
    for (i = 0; i < 3; i++) {
        emit_op(&im, OP_DUP);
    }
    emit_label(&im, head);
    emit_op(&im, OP_DROP);
    emit_ref(&im, OP_JMP, head, 0);
    emit_label(&im, past);
    emit_ref(&im, OP_JZ, mid, 0);
    emit_op(&im, OP_RET);
    im.syms[head].align = 1;
    CHECK(image_layout(&im, 0) == IMAGE_LAID_OUT);
    for (i = 0; i < im.count; i++) {
        pad = im.code[i].op == OP_NOP ? i : pad;
    }
    CHECK(pad == 2 && im.code[3].op == OP_LABEL && im.code[3].ref == mid);
    for (i = 0; i < pad; i++) {
        pad_at += (uint32_t)insn_size(&im.code[i]);
    }
    CHECK(im.syms[mid].addr == pad_at + 2 && im.syms[head].addr % 4 == 0);
    image_free(&im);
}

int align_test(void)
{
    uint32_t address;
    int nops;
    int pad;

    head_after(1, &address, &nops);
    CHECK(address % 4 == 0 && nops == 1);
    head_after(2, &address, &nops);
    CHECK(address % 4 == 0 && nops == 0);
    head_after(3, &address, &nops);
    CHECK(address % 4 == 0 && nops == 1);
    head_after_jump(3, &pad, &address);
    CHECK(address % 4 == 0 && pad == 2);
    head_after_jump(2, &pad, &address);
    CHECK(address % 4 == 0 && pad == -1);
    head_after_jump(0, &pad, &address);
    CHECK(address % 4 == 0 && pad == -1);
    head_after_jump(1, &pad, &address);
    CHECK(address % 4 == 0 && pad == 2);
    target_between();
    return failures;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
