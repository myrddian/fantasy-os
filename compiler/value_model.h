/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_COMPILER_VALUE_MODEL_H
#define CONS32_COMPILER_VALUE_MODEL_H

#include "stack_locals.h"

/*
 * The value model (docs/adr/0035-value-model.md): what the code generator knows about the values
 * a function computes, where each one is and when it stops being valid, so that a value loaded
 * or computed again is taken from the stack instead. It runs inside the stack-locals pass, on a
 * function whose flow has been proved, before the slots are chosen.
 *
 *   value_classes.c  the storage classes: the class of each access and what a store, a call or
 *                    another effect kills
 *   value_state.c    the value-state table: value numbers, the modelled stack, each value's
 *                    class and whether it is still valid
 *   value_scan.c     steps through the instructions of one block, and records each value
 *                    computed again while a first copy of it is available as a use of that copy
 *   value_blocks.c   walks the blocks of the control-flow graph (ssa.h) in order, and starts each
 *                    from the meet of its predecessors' exit states (value_meet.c)
 *   value_guides.c   the policy: what each use costs to re-make or reload, what holding a copy
 *                    costs, weighted by loop depth, and which values are worth a slot
 *   value_plan.c     gives the values worth holding a compiler temporary each, sharing one
 *                    between values whose spans do not overlap
 *   value_meet.c     saves a block's exit state and meets the states of a join: a value is
 *                    available there when it is on every path in, and its first copies join
 *   value_rewrite.c  stores each first copy into its temporary with DUP; STL and replaces each
 *                    use with an LDL of it
 *
 * The temporaries are word locals that the stack-locals pass then keeps on the stack, so a held
 * value lives at a known depth. One the pass leaves in the frame would cost more than it saves,
 * so the caller undoes the rewrite and tries again with fewer temporaries.
 */

/* The most temporaries one function may have: no more slots than that reach the stack. */
#define VALUE_TEMPS_MAX STACK_LOCALS_MAX

/* The storage classes (docs/adr/0035-value-model.md#storage-classes). */
typedef enum ValueClass {
    VALUE_CONSTANT, /* an immediate: re-pushed rather than held */
    VALUE_ADDRESS,  /* a symbol plus a constant, or a frame address: never stale */
    VALUE_LOCAL,    /* a word local whose address is never formed: changed only by its STL */
    VALUE_COMPUTED, /* an operation on other values: valid while they are */
    VALUE_FRAME,    /* the memory of a local whose address is formed */
    VALUE_GLOBAL,   /* the memory of an untagged global or static object */
    VALUE_POINTER,  /* memory reached through any other address */
    VALUE_FRESH,    /* a volatile or __shared object: read at each use, never held */
    VALUE_DEVICE    /* a __device register: read at each use, never merged or reordered */
} ValueClass;

/* A later copy of a value: the instructions from start to end compute it again. */
typedef struct ValueUse {
    int start;
    int end;
    int group;
    int live; /* 0 once a larger use contains it */
} ValueUse;

/* A value, the first copies that make it (one per path that computes it before a join) and the
 * uses of those copies. Groups that meet at a join are joined into one, the root. */
typedef struct ValueGroup {
    int source;      /* the first of its first copies in the code */
    int sources;     /* how many first copies it has, once the scan is done */
    int last;        /* the end of its last live use */
    int32_t cost;    /* what holding it costs on the dearest path */
    int32_t benefit; /* the clocks saved, weighted by loop depth, less the cost */
    int temp;        /* the temporary, or -1 when it is not held */
    int parent;      /* the group it was joined into, or -1 for a root */
    uint8_t cls;     /* its ValueClass */
} ValueGroup;

/* One first copy: the instruction that ends it and the group it feeds. */
typedef struct ValueSource {
    int at;
    int group;
} ValueSource;

typedef struct ValuePlan {
    ValueUse *uses;
    int use_count;
    ValueGroup *groups;
    int group_count;
    ValueSource *sources;
    int source_count;
    int temps;
} ValuePlan;

/* value_scan.c: fills plan, which the caller frees with value_plan_free. */
void value_scan(const StackFunction *f, ValuePlan *plan);
void value_plan_free(ValuePlan *plan);

/* value_plan.c: chooses the groups and their temporaries, at most limit, and returns the number
 * of temporaries. */
int value_plan(const StackFunction *f, ValuePlan *plan, int limit);

/* value_rewrite.c: the entries the rewrite needs at most, and the rewrite, which writes the
 * function with temporary t at frame offset temp_base - 4 t to out and returns its length. */
int value_rewrite_room(const StackFunction *f, const ValuePlan *plan);
int value_rewrite(const StackFunction *f, const ValuePlan *plan, int32_t temp_base, Insn *out);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
