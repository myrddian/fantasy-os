/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>

#include "heap.h"

#define TIMER 1u
#define LARGE_WORDS (LISP_OBJECT_PAGES * (LISP_PAGE_BYTES / 4u) - 2u)
#define MAX_SLICE_EDGES 16000u

static LispWorld world;
static LispValue roots[4];
static uint32_t max_edges[4];

static bool measure_cycle(void)
{
    lisp_gc_start(&world);
    for (uint32_t i = 0; i < 60000u; i++) {
        LispGCPhase phase = world.heap->gc.phase;
        __builtin_di();
        uint32_t before = *CONS32_TIMER_REMAINING(TIMER);
        bool active = lisp_gc_slice(&world);
        uint32_t edges = before - *CONS32_TIMER_REMAINING(TIMER);
        __builtin_ei();
        if (edges > max_edges[phase]) {
            max_edges[phase] = edges;
        }
        if (!active) {
            return true;
        }
    }
    return false;
}

static void align_children(LispValue *fields, const LispValue *children, uint32_t prefix)
{
    fields[0] = prefix + 3u;
    for (uint32_t i = 0; i < prefix; i++) {
        fields[i + 1u] = LISP_NIL;
    }
    for (uint32_t i = 0; i < 3; i++) {
        fields[prefix + i + 1u] = children[i];
    }
}

int main(void)
{
    if (!lisp_init(&world)) {
        return 1;
    }
    roots[0] = lisp_alloc(&world, LISP_VECTOR, 8);
    LispValue *fields = lisp_object(&world, roots[0], LISP_VECTOR);
    if (fields == NULL) {
        return 2;
    }
    LispValue children[3];
    for (uint32_t i = 0; i < 3; i++) {
        children[i] = lisp_alloc(&world, LISP_BYTES, LARGE_WORDS);
        if (children[i] == LISP_NIL) {
            return 3;
        }
        roots[i + 1u] = children[i];
    }

    /* Each full-sized child occupies a different arena and introduces a fresh gray path. */
    align_children(fields, children, 0);
    *CONS32_TIMER_PERIOD(TIMER) = 0x7fffffffu;
    if (!lisp_root_push(&world, roots, 4) || !measure_cycle()) {
        return 4;
    }
    lisp_root_restore(&world, 0);
    if (!lisp_root_push(&world, roots, 1)) {
        return 5;
    }
    for (uint32_t prefix = 0; prefix < 3; prefix++) {
        align_children(fields, children, prefix);
        if (!measure_cycle()) {
            return 6;
        }
    }
    *CONS32_TIMER_PERIOD(TIMER) = 0;
    Print("Lisp GC dense root %u and mark %u edges.\n", max_edges[GC_ROOTS], max_edges[GC_MARK]);
    if (max_edges[GC_ROOTS] > MAX_SLICE_EDGES || max_edges[GC_MARK] > MAX_SLICE_EDGES) {
        return 7;
    }
    cons32_puts("Lisp collector bounded fresh header bursts.\n");
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
