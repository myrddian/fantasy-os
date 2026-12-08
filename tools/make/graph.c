/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "make.h"

#include <string.h>

/* The targets and the order of building them: dependencies first, each target once, and a
 * cycle as an error (spec/tools/make-v1.md#rebuilding). */

int graph_find(const Make *m, const char *name)
{
    int i;

    for (i = 0; i < m->target_count; i++) {
        if (strcmp(m->targets[i].name, name) == 0) {
            return i;
        }
    }
    return -1;
}

void graph_add(Make *m, const char *name, int rule)
{
    Target *t;

    if (graph_find(m, name) >= 0) {
        make_fail(m, "target '", name, "' is defined twice", NULL);
    }
    if (m->target_count == MAKE_TARGETS_MAX) {
        make_fail(m, "more than 256 targets", NULL);
    }
    t = &m->targets[m->target_count];
    t->name = make_copy(name, strlen(name));
    t->rule = rule;
    t->state = TARGET_NEW;
    t->out_of_date = 0;
    m->target_count++;
}

/* Reports the cycle from the first visit of target again, on the path, back to it. */
static void fail_cycle(const Make *m, int again)
{
    Buffer text;
    int k = 0;

    while (m->path[k] != again) {
        k++;
    }
    buf_init(&text);
    for (; k < m->depth; k++) {
        buf_puts(&text, m->targets[m->path[k]].name);
        buf_puts(&text, " -> ");
    }
    buf_puts(&text, m->targets[again].name);
    make_fail(NULL, "dependency cycle: ", text.data, NULL);
}

static void build(Make *m, int index);

static void build_dependency(Make *m, const Target *t, const char *dep)
{
    int k = graph_find(m, dep);

    if (k >= 0) {
        build(m, k);
    } else if (!stamps_exists(dep)) {
        make_fail(NULL, "no rule to make '", dep, "', needed by '", t->name, "'", NULL);
    }
}

/* A target is pushed on the path only while it is new, so the path never holds more than every
 * target once. */
static void build(Make *m, int index)
{
    Target *t = &m->targets[index];
    const Rule *rule = &m->rules[t->rule];
    int i;

    if (t->state == TARGET_DONE) {
        return;
    }
    if (t->state == TARGET_VISITING) {
        fail_cycle(m, index);
    }
    t->state = TARGET_VISITING;
    m->path[m->depth] = index;
    m->depth++;
    for (i = 0; i < rule->dep_count; i++) {
        build_dependency(m, t, rule->deps[i]);
    }
    t->out_of_date = stamps_out_of_date(m, t);
    if (t->out_of_date) {
        run_commands(m, t);
    }
    m->depth--;
    t->state = TARGET_DONE;
}

static void say_up_to_date(const char *name)
{
    make_print("make: '");
    make_print(name);
    make_print("' is up to date.\n");
}

void graph_make(Make *m, const char *name)
{
    int index = name == NULL ? 0 : graph_find(m, name);

    if (index < 0) {
        if (!stamps_exists(name)) {
            make_fail(NULL, "no rule to make '", name, "'", NULL);
        }
        say_up_to_date(name);
        return;
    }
    build(m, index);
    if (m->commands_run == 0) {
        say_up_to_date(m->targets[index].name);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
