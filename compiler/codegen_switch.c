/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gen.h"

#include <stdlib.h>

/*
 * switch statements. The controlling value is pushed once and then dispatched one of two ways:
 *
 * - A jump table when the switch has at least TABLE_MIN_CASES cases and the span from the
 *   lowest to the highest case value, in the order of the promoted controlling type, is at
 *   most TABLE_SPAN_PER_CASE values per case:
 *
 *       LIT lo; SUB                      (omitted when lo is 0)
 *       DUP; LIT span; ULT; JZ out       one unsigned check covers both ends of the range
 *       LIT 2; SHL; LIT table; ADD; LOAD; JMPI
 *   out: DROP; JMP default
 *   table: .word case_lo ... case_hi     a hole holds the default (or end) label
 *
 *   That is at most 20 words plus one per value, so at most 20 + 3n words for n cases, where a
 *   compare chain costs 9n + 3: from 4 cases on the table is never the larger form, and its
 *   dispatch time does not depend on the case count. The order only picks the smallest window
 *   that covers the cases; the index v - lo is computed modulo 2^32 either way.
 * - Otherwise a compare chain: DUP; LIT v; EQ; JZ next; DROP; JMP case, per case in source order.
 *
 * Both forms drop the value before jumping, so every case body starts with the function's
 * part of the data stack empty. The table's words are ordinary OP_WORD entries that name
 * labels, so -S prints them as `.word __L<id>` and reassembles to the same bytes.
 */

#define TABLE_MIN_CASES 4
#define TABLE_SPAN_PER_CASE 3u

/* Each value is mapped to an order-preserving unsigned key: signed values flip the sign bit. */
static uint32_t order_key(uint32_t v, int is_unsigned)
{
    return is_unsigned ? v : v ^ 0x80000000u;
}

/* Sets *lo and *span (the highest minus the lowest value, plus 1) when a table should be used. */
static int use_table(const Switch *sw, int is_unsigned, uint32_t *lo, uint32_t *span)
{
    uint32_t min = 0xFFFFFFFFu;
    uint32_t max = 0;
    int i;

    if (sw->count < TABLE_MIN_CASES) {
        return 0;
    }
    for (i = 0; i < sw->count; i++) {
        uint32_t k = order_key(sw->cases[i]->value, is_unsigned);

        min = k < min ? k : min;
        max = k > max ? k : max;
    }
    if (max - min >= TABLE_SPAN_PER_CASE * (uint32_t)sw->count) {
        return 0;
    }
    *lo = order_key(min, is_unsigned);
    *span = max - min + 1u;
    return 1;
}

/* The table's words: entry v is the label of case lo + v, or the default label. */
static void gen_table_words(Gen *g, const Switch *sw, uint32_t lo, uint32_t span)
{
    int *targets = malloc(sizeof *targets * (size_t)span);
    uint32_t v;
    int i;

    if (targets == NULL) {
        abort();
    }
    for (v = 0; v < span; v++) {
        targets[v] = sw->default_id;
    }
    for (i = 0; i < sw->count; i++) {
        targets[sw->cases[i]->value - lo] = sw->ids[i];
    }
    for (v = 0; v < span; v++) {
        emit_ref(g->im, OP_WORD, targets[v], 0);
    }
    free(targets);
}

static void gen_table(Gen *g, const Switch *sw, uint32_t lo, uint32_t span)
{
    int out = gen_new_label(g);
    int table = gen_new_label(g);

    if (lo != 0) {
        gen_imm(g, OP_LIT, lo);
        gen_op(g, OP_SUB);
    }
    gen_op(g, OP_DUP);
    gen_imm(g, OP_LIT, span);
    gen_op(g, OP_ULT);
    gen_jump(g, OP_JZ, out);
    gen_imm(g, OP_LIT, 2);
    gen_op(g, OP_SHL);
    emit_ref(g->im, OP_LIT, table, 0);
    gen_op(g, OP_ADD);
    gen_op(g, OP_LOAD);
    gen_op(g, OP_JMPI);
    gen_label(g, out);
    gen_op(g, OP_DROP);
    gen_jump(g, OP_JMP, sw->default_id);
    gen_label(g, table);
    gen_table_words(g, sw, lo, span);
}

static void gen_chain(Gen *g, const Switch *sw)
{
    int i;

    for (i = 0; i < sw->count; i++) {
        int skip = gen_new_label(g);

        gen_op(g, OP_DUP);
        gen_imm(g, OP_LIT, sw->cases[i]->value);
        gen_op(g, OP_EQ);
        gen_jump(g, OP_JZ, skip);
        gen_op(g, OP_DROP);
        gen_jump(g, OP_JMP, sw->ids[i]);
        gen_label(g, skip);
    }
    gen_op(g, OP_DROP);
    gen_jump(g, OP_JMP, sw->default_id);
}

/* Collects the cases in source order and gives each its label. */
static Switch *open_switch(Gen *g, Node *n, int end)
{
    Switch *sw;
    const Node *c;
    int i = 0;

    g->switches = gen_grow(g->switches, &g->switch_cap, g->switch_count + 1, sizeof *g->switches);
    sw = &g->switches[g->switch_count];
    sw->count = 0;
    for (c = n->cases; c != NULL; c = c->case_next) {
        sw->count++;
    }
    sw->cases = malloc(sizeof *sw->cases * (size_t)(sw->count + 1));
    sw->ids = malloc(sizeof *sw->ids * (size_t)(sw->count + 1));
    if (sw->cases == NULL || sw->ids == NULL) {
        abort();
    }
    for (c = n->cases; c != NULL; c = c->case_next, i++) {
        sw->cases[i] = c;
        sw->ids[i] = gen_new_label(g);
    }
    sw->pos = 0;
    sw->default_id = n->default_case != NULL ? gen_new_label(g) : end;
    return sw;
}

void gen_switch(Gen *g, Node *n)
{
    int end = gen_new_label(g);
    Switch *sw = open_switch(g, n, end);
    uint32_t lo;
    uint32_t span;

    gen_expr(g, n->cond);
    if (use_table(sw, n->cond->type->is_unsigned, &lo, &span)) {
        gen_table(g, sw, lo, span);
    } else {
        gen_chain(g, sw);
    }
    g->switch_count++;
    gen_push_jump(g, n, end, -1);
    gen_stmt(g, n->body);
    g->jump_count--;
    g->switch_count--;
    free(g->switches[g->switch_count].cases);
    free(g->switches[g->switch_count].ids);
    gen_label(g, end);
}

/* Cases appear in the body in the order of the switch's list. */
int gen_case_label(Gen *g, const Node *n)
{
    Switch *sw = g->switch_count > 0 ? &g->switches[g->switch_count - 1] : NULL;
    int i;

    if (sw == NULL) {
        return -1;
    }
    if (n->kind == ND_DEFAULT) {
        return sw->default_id;
    }
    for (i = sw->pos; i < sw->count; i++) {
        if (sw->cases[i] == n) {
            sw->pos = i + 1;
            return sw->ids[i];
        }
    }
    for (i = 0; i < sw->count; i++) {
        if (sw->cases[i] == n) {
            return sw->ids[i];
        }
    }
    return -1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
