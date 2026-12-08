/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_COMPILER_VALUE_STATE_H
#define CONS32_COMPILER_VALUE_STATE_H

#include "value_model.h"

#include <stddef.h>

/* The value-state table, shared by value_state.c, which numbers values and models the stack,
 * value_classes.c, which classifies them and applies the kill rules, and value_scan.c, which steps
 * through the instructions. */

/* What an address points into. */
typedef enum ValueBase { BASE_NONE, BASE_SYMBOL, BASE_FRAME } ValueBase;

typedef struct Value {
    uint32_t imm;
    int ref;
    int a;
    int b;
    int next;  /* the next value in its hash bucket */
    int group; /* while available, the group of its first copies and their uses */
    uint8_t op;
    uint8_t kind;
    uint8_t cls;   /* ValueClass */
    uint8_t valid; /* memory: 0 once a store or another effect killed it on this path */
    uint8_t dead;  /* memory: killed on some path, so no path may take it up again */
    uint8_t avail; /* a first copy of it has run on every path to here */
    /* For an address, what it points into; for a load, the bytes it read there. */
    uint8_t base;  /* ValueBase */
    uint8_t known; /* offset is exact */
    uint8_t width; /* a load's bytes */
    int target;    /* the symbol of a BASE_SYMBOL address */
    int32_t offset;
} Value;

/* A stack entry. When clean, the instructions from start to end computed it and nothing else. */
typedef struct Entry {
    int value;
    int start;
    int end;
    int clean;
} Entry;

typedef struct Local {
    uint32_t offset;
    int version;
} Local;

/* A block's exit state: the values available at its end and the groups holding them, and the
 * version of each local. */
typedef struct ValueSaved {
    int count;
    int *values;
    int *groups;
    int local_count;
    Local *locals;
} ValueSaved;

typedef struct Scan {
    const StackFunction *f;
    ValuePlan *plan;
    Value *values;
    int value_count;
    int *buckets;
    uint32_t mask;
    Entry *stack;
    int top;
    Local *locals;
    int local_count;
    int *memory; /* the valid memory values here: frame, global and pointer loads */
    int memory_count;
    int *avail; /* the values with a first copy here, which may include ones since killed */
    int avail_count;
    int *tally; /* scratch for value_meet: the saved states a value is in */
    int *joined;
    int versions;
    int has_alias;
    int32_t alias_floor; /* the lowest offset a LEAL forms */
} Scan;

/* value_state.c */
void *value_allocate(size_t count, size_t size);
/* A value equal to no other: an operand from before the region or an unmodelled result. */
int value_opaque(Scan *s);
/* The valid value op computes from its operands, a new one when there is none. */
int value_intern(Scan *s, uint8_t op, uint8_t kind, uint32_t imm, int ref, int a, int b);
/* Starts a block that knows nothing: no value is available and every local is a new version. */
void value_forget(Scan *s);
/* Makes sure the stack models at least n entries, adding unknown ones beneath. */
void value_need(Scan *s, int n);
Entry value_pop(Scan *s);
void value_push_opaque(Scan *s);
/* Pushes value, computed by the instructions from start to i. A candidate not yet available
 * has its first copy here, and each later clean copy is a use. */
void value_produce(Scan *s, int i, int value, int start, int clean, int candidate);
/* The version of the local at offset, a new one when bump is set. */
int value_version(Scan *s, uint32_t offset, int bump);
/* Whether a local at offset may be reached through a pointer. */
int value_aliased(const Scan *s, uint32_t offset);

/* value_scan.c: the effect of instruction i on the state. */
void value_step(Scan *s, int i);

/* value_blocks.c: scans the whole function block by block. */
void value_blocks(Scan *s);

/* value_meet.c */
/* The root of the groups joined with group g. */
int value_group_root(const ValuePlan *p, int g);
/* A copy of the current state. */
ValueSaved *value_save(const Scan *s);
void value_saved_free(ValueSaved *saved);
/* Starts a block from the states of all its predecessors: a value is available when it is in
 * every one, its groups joined, and a local keeps its version only when they all agree. */
void value_meet(Scan *s, ValueSaved *const *ins, int n);
/* Ends the scan: every use and first copy names its group's root. */
void value_finish(Scan *s);

/* value_classes.c */
/* Sets the class of value v, which in computed, and for an address what it points into. */
void value_classify(Scan *s, int v, const Insn *in);
/* Sets the class of load v, which read width bytes through address value addr, and records it as
 * a valid memory value of the region. */
void value_classify_load(Scan *s, int v, int addr, int width);
/* A store of width bytes through address value addr: kills what it may overwrite. */
void value_kill_store(Scan *s, int addr, int width);
/* A store to the aliased local at offset. */
void value_kill_frame_word(Scan *s, int32_t offset);
/* A call, an unmodelled effect or a fresh access: kills every memory value. */
void value_kill_memory(Scan *s);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
