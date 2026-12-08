/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "loop_stack.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum Case {
    VALID,
    SWAP_UNDERFLOW,
    PICK_UNDERFLOW,
    JOIN_MISMATCH,
    UNKNOWN_OP,
    LATE_BRANCH,
    LATE_RELOCATION,
    EXIT_RELOCATION,
    CODE_ADDEND,
    DATA_ADDEND,
    UNKNOWN_EXIT
} Case;

static void build_loop(Image *image, LoopStackRegion *region, Case test, int anchor)
{
    int join = image_new_id(image);

    emit_label(image, anchor);
    emit_imm(image, OP_ENTER, 0);
    emit_label(image, region->header);
    emit_imm(image, OP_LIT, 1);
    emit_ref(image, OP_JZ, region->exit, 0);
    emit_imm(image, OP_LIT, 1);
    emit_ref(image, OP_JZ, join, 0);
    if (test == SWAP_UNDERFLOW) {
        emit_imm(image, OP_LIT, 2);
        emit_op(image, OP_SWAP);
    } else if (test == PICK_UNDERFLOW) {
        emit_imm(image, OP_LIT, 2);
        emit_imm(image, OP_PICK, 1);
    } else if (test == JOIN_MISMATCH) {
        emit_imm(image, OP_LIT, 1);
    } else if (test == UNKNOWN_OP) {
        emit_op(image, OP_CONS);
    } else if (test == UNKNOWN_EXIT) {
        emit_ref(image, OP_JMP, anchor, 0);
    }
    emit_label(image, join);
    emit_label(image, region->resume);
    emit_ref(image, OP_JMP, region->header, 0);
    emit_label(image, region->exit);
    emit_op(image, OP_LEAVE);
    emit_op(image, OP_RET);
    region->function_end = image->count;
}

static void append_other_section(Image *image, const LoopStackRegion *region, Case test, int anchor)
{
    if (test == LATE_BRANCH) {
        emit_ref(image, OP_JMP, region->header, 0);
    } else if (test == LATE_RELOCATION) {
        emit_ref(image, OP_WORD, region->resume, 0);
    } else if (test == EXIT_RELOCATION) {
        emit_ref(image, OP_WORD, region->exit, 0);
    } else if (test == CODE_ADDEND) {
        emit_ref(image, OP_WORD, anchor, 128);
    } else if (test == DATA_ADDEND) {
        int data = image_new_id(image);

        emit_label(image, data);
        emit_imm(image, OP_WORD, 0);
        emit_imm(image, OP_WORD, 0);
        emit_ref(image, OP_WORD, data, 4);
    }
}

static int check_case(Case test, const char *expected)
{
    Image image;
    LoopStackRegion region = {0};
    LoopStackIndex index;
    LoopStackFlow flow;
    int anchor;
    int good;
    const char *failure;

    image_init(&image);
    anchor = image_new_id(&image);
    region.header = image_new_id(&image);
    region.resume = image_new_id(&image);
    region.exit = image_new_id(&image);
    build_loop(&image, &region, test, anchor);
    append_other_section(&image, &region, test, anchor);
    loop_stack_index_init(&index, &image);
    failure = loop_stack_flow(&index, &region, &flow);
    good = expected == NULL ? failure == NULL && flow.peak == 1
                            : failure != NULL && strcmp(expected, failure) == 0;
    if (!good) {
        fprintf(stderr, "loop-stack case %d, expected %s, got %s (peak %d)\n", test,
                expected == NULL ? "success" : expected, failure == NULL ? "success" : failure,
                flow.peak);
    }
    free(flow.depths);
    loop_stack_index_free(&index);
    image_free(&image);
    return good;
}

static int rejects_tampering(const Image *image, const LoopStackFlow *flow,
                             uint32_t slot, Insn *proposed, int count)
{
    int i;

    proposed[0].imm += 4;
    if (loop_stack_check_rewrite(image, flow, slot, proposed, count)) {
        return 0;
    }
    proposed[0].imm -= 4;
    for (i = 0; i < count; i++) {
        if (proposed[i].op == OP_STL) {
            break;
        }
    }
    if (i == count) {
        return 0;
    }
    proposed[i].imm += 4;
    if (loop_stack_check_rewrite(image, flow, slot, proposed, count)) {
        return 0;
    }
    proposed[i].imm -= 4;
    proposed[count - 1].op = OP_DUP;
    return !loop_stack_check_rewrite(image, flow, slot, proposed, count);
}

static int check_rewrite(void)
{
    Image image;
    LoopStackRegion region = {0};
    LoopStackIndex index;
    LoopStackFlow flow;
    Insn proposed[32];
    uint32_t slot = (uint32_t)-4;
    int count;
    int ok = 0;

    image_init(&image);
    region.header = image_new_id(&image);
    region.resume = image_new_id(&image);
    region.exit = image_new_id(&image);
    emit_imm(&image, OP_ENTER, 4);
    emit_imm(&image, OP_LIT, 4);
    emit_imm(&image, OP_STL, slot);
    emit_label(&image, region.header);
    emit_imm(&image, OP_LDL, slot);
    emit_ref(&image, OP_JZ, region.exit, 0);
    emit_imm(&image, OP_LDL, slot);
    emit_imm(&image, OP_LIT, 1);
    emit_op(&image, OP_SUB);
    emit_imm(&image, OP_STL, slot);
    emit_label(&image, region.resume);
    emit_ref(&image, OP_JMP, region.header, 0);
    emit_label(&image, region.exit);
    emit_op(&image, OP_LEAVE);
    emit_op(&image, OP_RET);
    region.function_end = image.count;
    loop_stack_index_init(&index, &image);
    if (loop_stack_flow(&index, &region, &flow) == NULL) {
        count = loop_stack_rewrite(proposed, &image, &flow, slot);
        ok = loop_stack_check_rewrite(&image, &flow, slot, proposed, count) &&
             rejects_tampering(&image, &flow, slot, proposed, count);
    }
    free(flow.depths);
    loop_stack_index_free(&index);
    image_free(&image);
    if (!ok) {
        fputs("loop-stack rewrite failed exact comparison or allowed a malformed proposal\n", stderr);
    }
    return ok;
}

int main(void)
{
    if (!check_case(VALID, NULL) || !check_case(SWAP_UNDERFLOW, "operand-underflow") ||
        !check_case(PICK_UNDERFLOW, "operand-underflow") ||
        !check_case(JOIN_MISMATCH, "inconsistent-join") ||
        !check_case(UNKNOWN_OP, "unknown-operation") ||
        !check_case(LATE_BRANCH, "alternate-entry") ||
        !check_case(LATE_RELOCATION, "alternate-entry") ||
        !check_case(EXIT_RELOCATION, "alternate-entry") ||
        !check_case(CODE_ADDEND, "unproven-code-addend") ||
        !check_case(DATA_ADDEND, NULL) || !check_case(UNKNOWN_EXIT, "unknown-exit") ||
        !check_rewrite()) {
        return 1;
    }
    puts("Loop stack CFG checks passed.");
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
