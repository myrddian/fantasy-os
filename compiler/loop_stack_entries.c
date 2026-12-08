/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "loop_stack.h"

#include <stdlib.h>
#include <string.h>

/* Direct C calls can return to their successor. Implicit transfers within a function would
 * instead prevent proof of reachability or rule out hidden entries into a cached region. */
static int falls_through(const Insn *in)
{
    return in->op != OP_HALT && in->op != OP_JMP && in->op != OP_RET && in->op != OP_WORD;
}

static void visit(int *queue, int *tail, unsigned char *seen, int entry)
{
    if (!seen[entry]) {
        seen[entry] = 1;
        queue[(*tail)++] = entry;
    }
}

static int reachable_preheader(const LoopStackIndex *index, const LoopStackRegion *region,
                               const LoopStackFlow *flow)
{
    int begin = region->function_begin;
    int count = region->function_end - begin;
    int predecessor = flow->begin - 1;
    int *queue = malloc((size_t)count * sizeof *queue);
    unsigned char *seen = malloc((size_t)count * sizeof *seen);
    int head = 0;
    int tail = 0;
    int found;

    if (queue == NULL || seen == NULL) {
        abort();
    }
    memset(seen, 0, (size_t)count * sizeof *seen);
    visit(queue, &tail, seen, 0);
    while (head < tail && !seen[predecessor - begin]) {
        int entry = queue[head++];
        const Insn *in = &index->image->code[begin + entry];

        if (loop_stack_direct_branch(in)) {
            int target = loop_stack_symbol_position(index, in->ref);

            visit(queue, &tail, seen, target - begin);
        }
        if (entry + 1 < count && falls_through(in)) {
            visit(queue, &tail, seen, entry + 1);
        }
    }
    found = seen[predecessor - begin];
    free(seen);
    free(queue);
    return found;
}

static const char *check_function(const LoopStackIndex *index, const LoopStackRegion *region)
{
    int i;

    for (i = region->function_begin; i < region->function_end; i++) {
        const Insn *in = &index->image->code[i];

        if (in->fixed || in->op == OP_WRCTX || in->op == OP_RDCTX ||
            in->op == OP_SPILL || in->op == OP_STACKROOM) {
            return "native-context";
        }
        if (in->op == OP_JMPI || in->op == OP_IRET) {
            return "unknown-transfer";
        }
        if (in->op == OP_JMP || in->op == OP_JZ) {
            int target = loop_stack_symbol_position(index, in->ref);

            if (!loop_stack_direct_branch(in) || target < region->function_begin ||
                target >= region->function_end) {
                return "unknown-transfer";
            }
        }
    }
    return NULL;
}

/* Instructions inserted into a loop can change the meaning of a code-relative addend even
 * when its original result was outside the loop. Admit only based accesses to later data
 * with forward, in-image offsets. Absolute devices have fixed addresses independent of code. */
static int stable_addends(const LoopStackIndex *index, const LoopStackFlow *flow)
{
    const Image *image = index->image;
    int i;

    for (i = index->addend_use; i >= 0; i = index->next_addend[i]) {
        int ref = image->code[i].ref;
        const Symbol *symbol = &image->syms[ref];
        uint32_t offset = image->code[i].imm;
        uint32_t base = index->addresses[ref];

        if (symbol->placed && index->positions[ref] < 0) {
            if (symbol->addr + offset < IMAGE_LIMIT) {
                return 0;
            }
            continue;
        }
        if (offset >= IMAGE_LIMIT || base >= IMAGE_LIMIT - offset) {
            return 0;
        }
        if (!symbol->is_bss && (!index->data_label[ref] || index->positions[ref] <= flow->end)) {
            return 0;
        }
    }
    return 1;
}

const char *loop_stack_entries(const LoopStackIndex *index, const LoopStackRegion *region,
                               const LoopStackFlow *flow)
{
    const Insn *code = index->image->code;
    const char *failure = check_function(index, region);
    int i;

    if (failure != NULL) {
        return failure;
    }
    for (i = flow->begin; i <= flow->end; i++) {
        int use;

        if (code[i].op != OP_LABEL) {
            continue;
        }
        if (loop_stack_symbol_position(index, code[i].ref) != i) {
            return "invalid-label";
        }
        for (use = index->first_use[code[i].ref]; use >= 0; use = index->next_use[use]) {
            if (use < flow->begin || use >= flow->end || !loop_stack_direct_branch(&code[use])) {
                return "alternate-entry";
            }
        }
    }
    if (!stable_addends(index, flow)) {
        return "unproven-code-addend";
    }
    if (!falls_through(&code[flow->begin - 1]) || !reachable_preheader(index, region, flow)) {
        return "unreachable-preheader";
    }
    return NULL;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
