/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_COMPILER_LOOP_STACK_H
#define CONS32_COMPILER_LOOP_STACK_H

#include "ast.h"
#include "emit.h"

/* The entry label follows the preheader insertion point. The exit label is part of the
 * region for entry checks, but its following instruction belongs to the enclosing function. */
typedef struct LoopStackRegion {
    const Node *source;
    const Obj *function;
    int function_begin;
    int function_end;
    int header;
    int resume;
    int exit;
    int parent;
    int nested;
    int raw_native;
    int unsafe_memory;
} LoopStackRegion;

typedef struct LoopStacks {
    LoopStackRegion *regions;
    int count;
    int capacity;
    int active;
    int function_begin;
    int function_first;
    int raw_native;
} LoopStacks;

typedef struct LoopStackIndex {
    const Image *image;
    int *positions;
    int *first_use;
    int *next_use;
    uint32_t *addresses;
    unsigned char *data_label;
    int addend_use;
    int *next_addend;
} LoopStackIndex;

typedef struct LoopStackFlow {
    int begin;
    int resume;
    int end;
    int peak;
    int *depths; /* temporary words above the cache position, at each instruction entry */
} LoopStackFlow;

void loop_stack_index_init(LoopStackIndex *index, const Image *image);
void loop_stack_index_free(LoopStackIndex *index);

int loop_stack_symbol_position(const LoopStackIndex *index, int id);
int loop_stack_direct_branch(const Insn *in);
const char *loop_stack_entries(const LoopStackIndex *index, const LoopStackRegion *region,
                               const LoopStackFlow *flow);

/* On success the caller owns flow->depths. A failure describes why this loop was declined. */
const char *loop_stack_flow(const LoopStackIndex *index, const LoopStackRegion *region,
                            LoopStackFlow *flow);

typedef struct LoopStackCandidate {
    const Obj *object;
    int32_t slot;
    int reads;
    int writes;
} LoopStackCandidate;

const char *loop_stack_candidate(const Image *image, const LoopStackRegion *region,
                                 const LoopStackFlow *flow, const int32_t *slots,
                                 LoopStackCandidate *choice);

struct Gen;
void gen_loop_stack_report(struct Gen *g);
void gen_loop_stack_cache(struct Gen *g);

int loop_stack_slot_op(const Insn *in, Op op, uint32_t slot);
int loop_stack_slot_update(const Insn *code, const LoopStackFlow *flow, int load, uint32_t slot);
/* The destination has space for the original region including its exit label, plus two.
 * Returns the number of entries generated. */
int loop_stack_rewrite(Insn *out, const Image *in, const LoopStackFlow *flow, uint32_t slot);
int loop_stack_check_rewrite(const Image *in, const LoopStackFlow *flow, uint32_t slot,
                             const Insn *rewritten, int count);
void loop_stack_open(LoopStacks *loops, const Obj *function, const Node *node, int header,
                     int resume, int exit);
void loop_stack_close(LoopStacks *loops);
void loop_stack_end_function(LoopStacks *loops, int end);
void loop_stack_unsafe_memory(LoopStacks *loops);
int loop_stack_declared_pointer(const Node *node);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
