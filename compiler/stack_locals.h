/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_COMPILER_STACK_LOCALS_H
#define CONS32_COMPILER_STACK_LOCALS_H

#include "emit.h"

/*
 * Stack-resident locals (docs/adr/0034-stack-resident-locals.md). After a function is generated,
 * and before the peephole pass, its word locals that are only read with LDL and written with STL
 * move onto the data stack beneath the expression temporaries, where PICK and PUT reach them.
 * The pass works on the function's own instructions, from its ENTER to the end of the image:
 *
 *   flow    the depth of the function's temporaries at each instruction, from the arguments the
 *           caller pushed, with every join checked;
 *   choose  the slots to move, parameters first, then the locals by use and loop depth;
 *   rewrite the new instructions.
 *
 * Any instruction the flow cannot model, a join whose depths disagree or an access deeper than
 * the near form leaves the function unchanged.
 */

/* The deepest depth that PICK, PUT and XCH reach on chip (ADR 0033). */
#define STACK_LOCALS_NEAR 62
/* The most slots one function keeps on the stack. */
#define STACK_LOCALS_MAX 12
/* With at least this many slots, the returns of a function share one cleanup. */
#define STACK_LOCALS_SHARED_CLEANUP 1

typedef struct StackSlot {
    int32_t offset;   /* the frame offset of a word local */
    int ok;           /* every reachable access is LDL or STL of exactly this offset */
    int param;        /* the bottom-up argument position it is popped from, or -1 */
    uint32_t weight;  /* uses, each weighted by its loop depth */
    int position;     /* the bottom-up stack position chosen, or -1 for the frame */
    int opens;        /* the STL whose value becomes the slot, or -1 */
} StackSlot;

typedef struct StackFunction {
    const Image *image;
    int begin;           /* the ENTER */
    int end;             /* one past the last entry */
    int arg_words;       /* the words the caller pushed */
    int result_words;    /* 0 or 1 */
    int *labels;         /* symbol id -> position, -1 outside the function, caller-owned */
    int *depth;          /* temporaries at each entry from begin, -1 where unreachable */
    uint32_t *loop;      /* the loop weight of each entry from begin */
    int peak;            /* the deepest temporaries */
    StackSlot *slots;
    int slot_count;
    int locals;          /* L: the slots on the stack */
    int params;          /* the slots that stay where the caller pushed them */
    int lazy;            /* the locals opened by their first store */
    int open_at;         /* where the other locals are opened with LIT 0 */
    int keep_frame;      /* retain a physical FP even when no frame access remains */
    int cleanup;         /* the label of the shared cleanup, or -1 */
    int last_return;     /* the LEAVE where the shared cleanup is placed */
} StackFunction;

typedef enum StackFlow { FLOW_NEXT, FLOW_JUMP, FLOW_BRANCH, FLOW_TABLE, FLOW_END, FLOW_UNKNOWN } StackFlow;

/* stack_locals_flow.c. Returns NULL, or why the function keeps its frame. */
const char *stack_locals_flow(StackFunction *f);
/* How control leaves in and the words it pops and pushes. */
StackFlow stack_locals_effect(const Insn *in, int *pop, int *push);
/* The targets of the switch table that the JMPI at i reads, or -1 when it is not one. */
int stack_locals_table(const StackFunction *f, int i);

/* stack_locals_choose.c. Returns the number of slots chosen. */
int stack_locals_choose(StackFunction *f);
/* How in reaches the word slot at offset: 0 not at all, 1 by an LDL or STL of exactly that
 * offset, -1 by its address (LEAL) or a partial access, which keeps the slot in the frame. */
int stack_locals_access(const Insn *in, int32_t offset);

/* stack_locals_open.c: the chosen slot that in reads or writes, or NULL, and the order in
 * which the chosen locals open after the prologue. */
const StackSlot *stack_locals_slot(const StackFunction *f, const Insn *in);
void stack_locals_open(StackFunction *f);

/* stack_locals_rewrite.c. Writes the new function to out, which has room for
 * stack_locals_room(f) entries, and returns its length. */
int stack_locals_room(const StackFunction *f);
/* The number of reachable returns; *last is the LEAVE of the last one. */
int stack_locals_returns(const StackFunction *f, int *last);
int stack_locals_rewrite(const StackFunction *f, Insn *out);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
