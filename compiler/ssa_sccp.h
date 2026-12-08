#ifndef CONS32_COMPILER_SSA_SCCP_H
#define CONS32_COMPILER_SSA_SCCP_H

#include "ssa.h"

/* The state of conditional constant propagation (ssa_sccp.c), shared with the rewrite that
 * follows the analysis (ssa_sccp_rewrite.c). Everything is in the arena of the SsaFunc. */

/* A value's place in the lattice: unknown, one constant, or not a constant. */
enum { TOP, CONSTANT, BOTTOM };

typedef struct Sccp {
    SsaFunc *f;
    char *state;     /* per value */
    uint32_t *value; /* per value: the constant */
    char *run;       /* per block: some path reaches it */
    int *edge0;      /* per block: the index in taken of the edge from its first predecessor */
    char *taken;     /* per edge: the branch before it may take it */
    int changed;
} Sccp;

/* The JZ that ends block b, or NULL. */
const SsaOp *ssa_sccp_branch(const SsaFunc *f, int b);
/* 1 when the JZ that ends block b goes one known way (ssa_sccp.c). */
int ssa_sccp_settled(const Sccp *s, int b, const SsaOp *jz);
/* Rewrites the function by the finished analysis and adds to its counts. Returns the changes. */
int ssa_sccp_rewrite(Sccp *s);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
