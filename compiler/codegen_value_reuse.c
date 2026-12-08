/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gen.h"

#include "value_model.h"

#include <stdlib.h>
#include <string.h>

/* Runs the value model (value_model.h) on a function whose flow the stack-locals pass has
 * proved. The temporaries are word slots below the frame, which no instruction reaches once every
 * one of them is on the stack. When the pass would leave one in the frame, or push one of the
 * function's own locals out to make room, or the new code's flow fails, the function's
 * instructions are put back and the reuse tried again with fewer temporaries, down to none. */

/* Rewrites the function with the plan's temporaries as slots after the first base ones. */
static void apply(Gen *g, StackFunction *f, const ValuePlan *plan, int base)
{
    int32_t temp_base = -(int32_t)g->frame - 4;
    Insn *out = malloc((size_t)value_rewrite_room(f, plan) * sizeof *out);
    int t;

    if (out == NULL) {
        abort();
    }
    gen_set_tail(g, f->begin, out, value_rewrite(f, plan, temp_base, out));
    free(out);
    for (t = 0; t < plan->temps; t++) {
        f->slots[base + t].offset = temp_base - 4 * t;
    }
    f->slot_count = base + plan->temps;
}

/* The slots from first to last - 1 that the stack-locals pass keeps on the stack. */
static int kept_between(const StackFunction *f, int first, int last)
{
    int kept = 0;
    int s;

    for (s = first; s < last; s++) {
        kept += f->slots[s].position >= 0;
    }
    return kept;
}

int gen_value_reuse(Gen *g, StackFunction *f, int chosen)
{
    int base = f->slot_count;
    int count = g->im->count - f->begin;
    Insn *saved = malloc((size_t)count * sizeof *saved);
    int limit = VALUE_TEMPS_MAX;
    int locals = chosen > 0 ? kept_between(f, 0, base) : 0;

    if (saved == NULL) {
        abort();
    }
    memcpy(saved, g->im->code + f->begin, (size_t)count * sizeof *saved);
    while (limit > 0) {
        ValuePlan plan;
        int temps;
        int kept;

        value_scan(f, &plan);
        temps = value_plan(f, &plan, limit);
        if (temps > 0) {
            apply(g, f, &plan, base);
        }
        value_plan_free(&plan);
        if (temps == 0) {
            break;
        }
        chosen = gen_stack_analyse(g, f);
        kept = chosen >= 0 ? kept_between(f, base, f->slot_count) : 0;
        if (kept == temps && kept_between(f, 0, base) >= locals) {
            break;
        }
        gen_set_tail(g, f->begin, saved, count);
        f->slot_count = base;
        chosen = gen_stack_analyse(g, f);
        limit = kept < temps - 1 ? kept : temps - 1;
    }
    free(saved);
    return chosen;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
