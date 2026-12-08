/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa.h"

/* Refusal reasons and the --ssa-report lines (docs/superpowers/specs/2026-11-30-compiler-ssa-
 * design.md, step 2, "Refusals"): each function that stays on the old path is counted by reason,
 * so coverage is measured, and each lifted one reports its peak arena bytes. */

static const char *const refusal_names[SSA_REFUSE_COUNT] = {
    "ok", "fixed", "context", "jmpi", "effect", "interrupt", "variadic", "depth", "branch", "size"
};

static const char *const step4_names[SSA_STEP4_COUNT] = {
    "lowered", "alloc", "no-enter", "leave", "far", "check", "normal"
};

int ssa_table_count(uint32_t rows, uint32_t columns, size_t element_bytes)
{
    uint32_t limit = (uint32_t)(UINT32_MAX / element_bytes);

    if (limit > INT32_MAX) {
        limit = INT32_MAX;
    }
    return rows > 0 && columns > limit / rows ? -1 : (int)(rows * columns);
}

const char *ssa_refusal_name(SsaRefusal r)
{
    return r >= SSA_OK && r < SSA_REFUSE_COUNT ? refusal_names[r] : "unknown";
}

static void put_count(Buffer *out, size_t n)
{
    char digits[12];
    int len = 0;

    do {
        digits[len++] = (char)('0' + n % 10u);
        n /= 10u;
    } while (n != 0);
    while (len > 0) {
        buf_putc(out, digits[--len]);
    }
}

/* " folded F branches B removed R reused L forwarded S hoisted H" */
static void put_passes(Buffer *out, int folded, int branches, int removed, int reused,
                       int forwarded, int hoisted)
{
    buf_puts(out, " folded ");
    put_count(out, (size_t)folded);
    buf_puts(out, " branches ");
    put_count(out, (size_t)branches);
    buf_puts(out, " removed ");
    put_count(out, (size_t)removed);
    buf_puts(out, " reused ");
    put_count(out, (size_t)reused);
    buf_puts(out, " forwarded ");
    put_count(out, (size_t)forwarded);
    buf_puts(out, " hoisted ");
    put_count(out, (size_t)hoisted);
}

void ssa_load_list_add(SsaFunc *f, SsaLoadList *list, int load)
{
    int i;

    for (i = 0; i < list->n; i++) {
        if (list->ids[i] == load) {
            return;
        }
    }
    if (list->n == list->cap) {
        int cap = list->cap > 0 ? 2 * list->cap : 8;
        int *grown = arena_alloc(&f->arena, sizeof *grown * (size_t)cap);

        for (i = 0; i < list->n; i++) {
            grown[i] = list->ids[i];
        }
        list->ids = grown;
        list->cap = cap;
    }
    list->ids[list->n++] = load;
}

/* "ssa: NAME WHAT OBJECT" for each load of list, with the symbol it reads, "frame" or "pointer"
 * (docs/adr/0035-value-model.md, "Phase 2, loops"). */
static void put_loads(Buffer *out, const char *name, const char *what, const SsaFunc *f,
                      const SsaLoadList *list)
{
    int i;

    for (i = 0; i < list->n; i++) {
        const SsaOp *load = &f->ops[list->ids[i]];

        buf_puts(out, "ssa: ");
        buf_puts(out, name);
        buf_puts(out, what);
        if (load->base == SSA_BASE_SYMBOL && f->im->syms[load->base_ref].name != NULL) {
            buf_puts(out, f->im->syms[load->base_ref].name);
        } else if (load->base == SSA_BASE_SYMBOL) {
            buf_puts(out, "__L");
            put_count(out, (size_t)load->base_ref);
        } else {
            buf_puts(out, load->base == SSA_BASE_FRAME ? "frame" : "pointer");
        }
        buf_putc(out, '\n');
    }
}

void ssa_report_function(SsaReport *r, const char *name, SsaRefusal why, const SsaFunc *f,
                         Buffer *out)
{
    buf_puts(out, "ssa: ");
    buf_puts(out, name);
    if (why == SSA_OK) {
        r->lifted++;
        r->folded += f->folded;
        r->branches += f->branches;
        r->removed += f->removed;
        r->reused += f->reused;
        r->forwarded += f->forwarded;
        r->hoisted += f->hoisted;
        buf_puts(out, " lifted arena ");
        put_count(out, arena_used(&f->arena));
        put_passes(out, f->folded, f->branches, f->removed, f->reused, f->forwarded, f->hoisted);
        buf_putc(out, '\n');
        put_loads(out, name, " gvn-loop ", f, &f->loop_loads);
        put_loads(out, name, " licm ", f, &f->licm_loads);
        return;
    }
    r->refused[why]++;
    buf_puts(out, " refused ");
    buf_puts(out, ssa_refusal_name(why));
    buf_putc(out, '\n');
}

void ssa_report_total(const SsaReport *r, Buffer *out)
{
    int refused = 0;
    int any = 0;
    int i;

    for (i = SSA_OK + 1; i < SSA_REFUSE_COUNT; i++) {
        refused += r->refused[i];
    }
    buf_puts(out, "ssa: lifted ");
    put_count(out, (size_t)r->lifted);
    buf_puts(out, " refused ");
    put_count(out, (size_t)refused);
    buf_puts(out, " (");
    for (i = SSA_OK + 1; i < SSA_REFUSE_COUNT; i++) {
        if (r->refused[i] > 0) {
            buf_puts(out, any ? " " : "");
            buf_puts(out, refusal_names[i]);
            buf_putc(out, ' ');
            put_count(out, (size_t)r->refused[i]);
            any = 1;
        }
    }
    buf_putc(out, ')');
    put_passes(out, r->folded, r->branches, r->removed, r->reused, r->forwarded, r->hoisted);
    buf_putc(out, '\n');
    for (i = 0; i < SSA_STEP4_COUNT; i++) {
        any = i == 0 ? 0 : any;
        any |= r->step4[i] > 0;
    }
    if (!any) {
        return;
    }
    buf_puts(out, "ssa: step4");
    for (i = 0; i < SSA_STEP4_COUNT; i++) {
        buf_putc(out, ' ');
        buf_puts(out, step4_names[i]);
        buf_putc(out, ' ');
        put_count(out, (size_t)r->step4[i]);
    }
    buf_putc(out, '\n');
}

void ssa_report_step4(SsaReport *r, const char *name, SsaStep4 outcome, Buffer *out)
{
    r->step4[outcome]++;
    if (outcome == SSA_STEP4_LOWERED) {
        return;
    }
    buf_puts(out, "ssa: ");
    buf_puts(out, name);
    buf_puts(out, " step4 ");
    buf_puts(out, step4_names[outcome]);
    buf_putc(out, '\n');
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
