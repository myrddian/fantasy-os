/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gen.h"

#include "diag.h"

#include <stdlib.h>

/* Record positions by label id so the read-only report can run once the full image, including
 * subsequent functions and static data, is available. No new labels enter the image. */
void loop_stack_open(LoopStacks *loops, const Obj *function, const Node *node, int header,
                     int resume, int exit)
{
    LoopStackRegion *region;
    int parent = loops->active;

    loops->regions = gen_grow(loops->regions, &loops->capacity, loops->count + 1,
                              sizeof *loops->regions);
    if (parent >= 0) {
        loops->regions[parent].nested = 1;
    }
    loops->active = loops->count++;
    region = &loops->regions[loops->active];
    region->source = node;
    region->function = function;
    region->header = header;
    region->resume = resume;
    region->exit = exit;
    region->parent = parent;
    region->nested = 0;
    region->unsafe_memory = 0;
}

void loop_stack_close(LoopStacks *loops)
{
    loops->active = loops->regions[loops->active].parent;
}

void loop_stack_end_function(LoopStacks *loops, int end)
{
    int i;

    for (i = loops->function_first; i < loops->count; i++) {
        LoopStackRegion *region = &loops->regions[i];

        region->function_begin = loops->function_begin;
        region->function_end = end;
        region->raw_native = loops->raw_native;
    }
}

void loop_stack_unsafe_memory(LoopStacks *loops)
{
    int i;

    for (i = loops->active; i >= 0; i = loops->regions[i].parent) {
        loops->regions[i].unsafe_memory = 1;
    }
}

static int declared_lvalue(const Node *node)
{
    while (node->kind == ND_MEMBER) {
        node = node->lhs;
    }
    if (node->kind == ND_DEREF) {
        return loop_stack_declared_pointer(node->lhs);
    }
    return node->kind == ND_VAR && !node->obj->is_device && !node->obj->is_function;
}

/* Pointer values read from locals or memory and casts from integers have no proof. For an
 * in-bounds C access, addresses formed from declared storage stay inside that object. */
int loop_stack_declared_pointer(const Node *node)
{
    while ((node->kind == ND_ADD || node->kind == ND_SUB) && node->type->kind == TY_PTR) {
        node = node->lhs;
    }
    return node->kind == ND_ADDR && declared_lvalue(node->lhs);
}

static void report_loop(const Gen *g, const LoopStackIndex *index, const LoopStackRegion *region)
{
    const Obj *fn = region->function;
    const Token *tok = region->source->tok;
    LoopStackFlow flow;
    LoopStackCandidate choice;
    const char *failure = loop_stack_flow(index, region, &flow);

    if (failure != NULL) {
        diag_note(tok->file, tok->line, tok->col, "loop-stack %s declined %s", fn->name, failure);
        return;
    }
    failure = loop_stack_candidate(index->image, region, &flow, g->slots, &choice);
    if (failure == NULL) {
        diag_note(tok->file, tok->line, tok->col,
                  "loop-stack %s verified peak=%d candidate=%s slot=%d reads=%d writes=%d",
                  fn->name, flow.peak, choice.object->name, (int)choice.slot, choice.reads,
                  choice.writes);
    } else {
        diag_note(tok->file, tok->line, tok->col, "loop-stack %s verified peak=%d candidate-none %s",
                  fn->name, flow.peak, failure);
    }
    free(flow.depths);
}

void gen_loop_stack_report(Gen *g)
{
    LoopStacks *loops = g->loop_stack;
    LoopStackIndex index;
    int i;

    if (loops->count == 0) {
        return;
    }
    loop_stack_index_init(&index, g->im);
    for (i = 0; i < loops->count; i++) {
        report_loop(g, &index, &loops->regions[i]);
    }
    loop_stack_index_free(&index);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
