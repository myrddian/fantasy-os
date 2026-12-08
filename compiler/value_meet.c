/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "value_state.h"

#include <stdlib.h>

/* The state of a block's end and the meet of several (value_state.h). A value is available at a
 * join when every path into it has a first copy of that value that no kill has ended since, and
 * the temporary that holds it is then written by whichever copy ran, so the copies of the paths
 * form one group, and the group's span runs to its last first copy as well as its last use. A
 * local keeps its version only when every path agrees; any other is a new version, as a phi
 * would be. */

int value_group_root(const ValuePlan *p, int g)
{
    while (p->groups[g].parent >= 0) {
        g = p->groups[g].parent;
    }
    return g;
}

ValueSaved *value_save(const Scan *s)
{
    ValueSaved *saved = malloc(sizeof *saved);
    int k;

    if (saved == NULL) {
        abort();
    }
    saved->values = value_allocate((size_t)s->avail_count, sizeof *saved->values);
    saved->groups = value_allocate((size_t)s->avail_count, sizeof *saved->groups);
    saved->locals = value_allocate((size_t)s->local_count, sizeof *saved->locals);
    saved->count = 0;
    for (k = 0; k < s->avail_count; k++) {
        const Value *v = &s->values[s->avail[k]];

        if (v->avail) {
            saved->values[saved->count] = s->avail[k];
            saved->groups[saved->count++] = v->group;
        }
    }
    saved->local_count = s->local_count;
    for (k = 0; k < s->local_count; k++) {
        saved->locals[k] = s->locals[k];
    }
    return saved;
}

void value_saved_free(ValueSaved *saved)
{
    if (saved != NULL) {
        free(saved->values);
        free(saved->groups);
        free(saved->locals);
        free(saved);
    }
}

/* The version of the local at offset in a saved state; a local it never saw is version 0. */
static int saved_version(const ValueSaved *saved, uint32_t offset)
{
    int k;

    for (k = 0; k < saved->local_count; k++) {
        if (saved->locals[k].offset == offset) {
            return saved->locals[k].version;
        }
    }
    return 0;
}

/* Whether the local at offset is already in the current table. */
static int has_local(const Scan *s, uint32_t offset)
{
    int k;

    for (k = 0; k < s->local_count && s->locals[k].offset != offset; k++) {
    }
    return k < s->local_count;
}

static void meet_locals(Scan *s, ValueSaved *const *ins, int n)
{
    int p;
    int k;

    s->local_count = 0;
    for (p = 0; p < n; p++) {
        for (k = 0; k < ins[p]->local_count; k++) {
            uint32_t offset = ins[p]->locals[k].offset;
            int version = ins[p]->locals[k].version;
            int q;

            if (has_local(s, offset)) {
                continue;
            }
            for (q = 0; q < n && saved_version(ins[q], offset) == version; q++) {
            }
            s->locals[s->local_count].offset = offset;
            s->locals[s->local_count++].version = q == n ? version : ++s->versions;
        }
    }
}

/* Joins group g into the root of group into. */
static void join_groups(ValuePlan *p, int into, int g)
{
    int a = value_group_root(p, into);
    int b = value_group_root(p, g);

    if (a != b) {
        p->groups[b].parent = a;
    }
}

/* Makes value v available here, held by group g. */
static void make_available(Scan *s, int v, int g)
{
    Value *value = &s->values[v];

    if (value->avail) {
        return;
    }
    value->avail = 1;
    value->group = g;
    s->avail[s->avail_count++] = v;
    if (value->width != 0) {
        value->valid = 1;
        s->memory[s->memory_count++] = v;
    }
}

void value_meet(Scan *s, ValueSaved *const *ins, int n)
{
    int p;
    int k;

    value_forget(s);
    for (p = 0; p < n; p++) {
        for (k = 0; k < ins[p]->count; k++) {
            int v = ins[p]->values[k];

            if (s->tally[v] == p) {
                s->tally[v] = p + 1;
            }
        }
    }
    for (p = 0; p < n; p++) {
        for (k = 0; k < ins[p]->count; k++) {
            int v = ins[p]->values[k];
            int g = ins[p]->groups[k];

            if (s->tally[v] != n) {
                continue;
            }
            if (p == 0) {
                s->joined[v] = g;
            } else {
                join_groups(s->plan, s->joined[v], g);
            }
        }
    }
    for (k = 0; k < ins[0]->count; k++) {
        int v = ins[0]->values[k];

        if (s->tally[v] == n) {
            make_available(s, v, value_group_root(s->plan, s->joined[v]));
        }
        s->tally[v] = 0;
    }
    meet_locals(s, ins, n);
}

void value_finish(Scan *s)
{
    ValuePlan *p = s->plan;
    int k;

    for (k = 0; k < p->use_count; k++) {
        p->uses[k].group = value_group_root(p, p->uses[k].group);
    }
    for (k = 0; k < p->group_count; k++) {
        p->groups[k].sources = 0;
    }
    for (k = 0; k < p->source_count; k++) {
        ValueGroup *root;

        p->sources[k].group = value_group_root(p, p->sources[k].group);
        root = &p->groups[p->sources[k].group];
        root->sources++;
        if (p->sources[k].at < root->source) {
            root->source = p->sources[k].at;
        }
        if (p->sources[k].at > root->last) {
            root->last = p->sources[k].at; /* each first copy writes the temporary */
        }
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
