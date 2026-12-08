/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_COMPILER_SSA_COLOR_H
#define CONS32_COMPILER_SSA_COLOR_H

#include "ssa_lower.h"

/* The colouring of step 4's homes (ssa_alloc.c), with coalescing first (ssa_coalesce.c). A block
 * parameter and each value passed to it are copy partners. Before colouring, partners that do not
 * interfere join one group, the copies of the heaviest blocks first, so that every member of a
 * group may share one position and none of those copies needs code. Two arguments, which keep the
 * positions the caller pushed them to, never join one group. */
typedef struct SsaGroups {
    int *leader; /* per candidate: the member that stands for its group */
    int *next;   /* per candidate: the next member of its group, round to the first */
    int *order;  /* the leaders, the heaviest group (by weighted uses) first */
    char *arg;   /* per leader: its group has an argument */
    int n;       /* the groups */
} SsaGroups;

/* ssa_coalesce.c: joins the groups and orders them. */
void ssa_coalesce(SsaFunc *f, const SsaGraph *g, SsaGroups *gr);
/* ssa_color.c. The argument position of value v, or -1 when it is no argument. */
int ssa_color_arg(const SsaFunc *f, int v);
/* Colours the SLOT candidates of a, the arguments at their own positions, group by group, the
 * groups of the arguments first and then in order: the members of a group take one position under
 * the budget that none of their coloured neighbours holds, an argument's or a coloured partner's
 * first, else each takes the lowest it can alone; one that finds none goes to its spill home.
 * Returns nslots. */
int ssa_color_slots(SsaFunc *f, SsaAlloc *a, const SsaGraph *g, const SsaGroups *gr);
/* Colours the FRAME candidates of a in the same order: a group's word when no neighbour holds it,
 * else the lowest frame word no neighbour holds. Sets a->nframe. */
void ssa_color_frames(SsaFunc *f, SsaAlloc *a, const SsaGraph *g, const SsaGroups *gr);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
