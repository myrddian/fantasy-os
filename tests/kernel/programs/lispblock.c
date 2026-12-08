/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <kernel.h>

#include "lisp.h"

/* The Lisp rows of make bench-blocks (tools/blockbench): a measurement, not a test. It is the
 * session of build/bench-lisp-blocks.img. Each primitive is called as the evaluator's apply frame
 * calls it, with interrupts off, once with its units and once with none, and printed as
 * "lisp-bench LABEL UNITS EDGES EMPTY-EDGES". The difference is the transfer, and the empty call
 * is the primitive's argument checks. The evaluator's own cost is left out because it varies with
 * collector work. Then it prints "lisp-bench done" and idles, so the kernel does not run the
 * session again. */

#define TEXT_CHARS 1024u

typedef LispValue (*LispPrimitive)(LispWorld *, const char *, LispValue);

typedef struct LispBench {
    const char *label;
    const char *name; /* the primitive, as the builtin table names it */
    LispPrimitive call;
    uint32_t units;
    const char *full;  /* the argument list, evaluated before the measurement */
    const char *empty; /* the same with no units */
} LispBench;

static const char *const setup[] = {
    "(defparameter *a* (make-byte-vector 16384))",
    "(defparameter *b* (make-byte-vector 16384))",
    "(defparameter *v* (make-array 1024))",
    "(defparameter *w* (make-array 1024))",
    "(fill-byte-vector-range *a* 0 9 16384)",
    "(defparameter *s* nil)",
    "(defparameter *t* nil)",
};

static const LispBench benches[] = {
    {"copy-byte-vector-range", "COPY-BYTE-VECTOR-RANGE", lisp_sequence_range, 4096u,
     "(list *b* 0 *a* 0 4096)", "(list *b* 0 *a* 0 0)"},
    {"fill-byte-vector-range", "FILL-BYTE-VECTOR-RANGE", lisp_sequence_range, 4096u,
     "(list *b* 0 7 4096)", "(list *b* 0 7 0)"},
    {"copy-string-range", "COPY-STRING-RANGE", lisp_sequence_range, TEXT_CHARS,
     "(list *t* 0 *s* 0 1024)", "(list *t* 0 *s* 0 0)"},
    {"fill-string-range", "FILL-STRING-RANGE", lisp_sequence_range, TEXT_CHARS,
     "(list *t* 0 #\\y 1024)", "(list *t* 0 #\\y 0)"},
    {"copy-vector-range", "COPY-VECTOR-RANGE", lisp_sequence_range, 1024u,
     "(list *w* 0 *v* 0 1024)", "(list *w* 0 *v* 0 0)"},
    {"copy-byte-rect-64x48", "COPY-BYTE-RECT", lisp_byte_rect, 3072u,
     "(list *b* 0 320 *a* 0 64 64 48)", "(list *b* 0 320 *a* 0 64 64 0)"},
    {"copy-byte-rect-key", "COPY-BYTE-RECT", lisp_byte_rect, 3072u,
     "(list *b* 0 320 *a* 0 64 64 48 0)", "(list *b* 0 320 *a* 0 64 64 0 0)"},
    {"fill-byte-rect-64x48", "FILL-BYTE-RECT", lisp_byte_rect, 3072u,
     "(list *b* 0 320 5 64 48)", "(list *b* 0 320 5 64 0)"},
};

static LispWorld world;
static char text[TEXT_CHARS];

static bool evaluate(const char *source, LispValue *value)
{
    LispValue form;
    if (!lisp_read(&world, source, &form)) {
        return false;
    }
    *value = lisp_eval(&world, form, LISP_NIL, 0);
    return world.error == NULL;
}

static bool measure(const LispBench *b, const char *arguments, uint32_t *edges)
{
    LispValue args;
    if (!evaluate(arguments, &args)) {
        return false;
    }
    __builtin_di();
    uint32_t before = __builtin_rdctx(15);
    b->call(&world, b->name, args);
    *edges = __builtin_rdctx(15) - before;
    __builtin_ei();
    return world.error == NULL;
}

/* The vectors, and two strings of TEXT_CHARS characters, longer than the reader takes. */
static bool define_operands(void)
{
    LispValue value;
    for (uint32_t i = 0; i < sizeof(setup) / sizeof(setup[0]); i++) {
        if (!evaluate(setup[i], &value)) {
            return false;
        }
    }
    for (uint32_t i = 0; i < TEXT_CHARS; i++) {
        text[i] = 'x';
    }
    lisp_assign_dynamic(&world, lisp_intern(&world, "*S*", 3), lisp_string(&world, text, TEXT_CHARS));
    lisp_assign_dynamic(&world, lisp_intern(&world, "*T*", 3), lisp_string(&world, text, TEXT_CHARS));
    return world.error == NULL;
}

int main(void)
{
    uint32_t edges, empty;
    if (!lisp_init(&world) || !define_operands()) {
        Print("lisp-bench could not start\n");
        return 1;
    }
    for (uint32_t i = 0; i < sizeof(benches) / sizeof(benches[0]); i++) {
        const LispBench *b = &benches[i];
        if (!measure(b, b->full, &edges) || !measure(b, b->empty, &empty)) {
            Print("lisp-bench %s failed\n", b->label);
            continue;
        }
        Print("lisp-bench %s %u %u %u\n", b->label, b->units, edges, empty);
    }
    Print("lisp-bench done\n");
    for (;;) {
        TaskSleep(1000);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
