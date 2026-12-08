/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_COMPILER_OPTIONS_H
#define CONS32_COMPILER_OPTIONS_H

#include "preproc.h"

/* The command line of cons32cc (README.md, "The C and HolyC32 compiler"). */

#define MAX_INPUTS 256
#define MAX_INCLUDES 64

/* A compiler that cons32cc builds, which predefines __CONS32__, runs on CONS-32. There the system
 * headers are in /SYS/INCLUDE (ADR 0015), searched after the -I directories in place of the
 * runtime's include directory, and no runtime sources are installed. */
#ifdef __CONS32__
#define OPTIONS_SYSTEM_INCLUDE "/SYS/INCLUDE"
#endif

typedef struct Options {
    Dialect dialect;
    int preprocess_only;
    int assembly_only;
    int check_only;
    int compile_all; /* --compile-all: one program from all the inputs, a C32N image by default */
    int object_flag; /* -c: with --compile-all, an ELF object of the inputs; otherwise a no-op */
    int object;      /* the result is an ELF object: always per file, -c with --compile-all */
    int isa;      /* the sole packed native target, --isa=6 */
    int no_start; /* -nostart: leave compiler/runtime/start.c out, the program defines _start */
    int keep_frames; /* --frames: retain the physical FP chain */
    int frameless_leaves; /* --frameless-leaves: omit eligible private C32N leaf frames */
    int auto_inline; /* --auto-inline: select direct sites under a growth budget */
    int inline_static_leaves; /* --inline-static-leaves: inline eligible private C32N calls */
    int verify_loop_stacks; /* --verify-loop-stacks: report pre-layout proof and keep the output */
    int cache_loop_locals; /* --cache-loop-locals: opt-in private structured loop cache */
    int no_stack_locals; /* --no-stack-locals: keep every local in the frame, for debugging */
    int no_load_reuse;   /* --no-load-reuse: load and address every value again, to measure */
    int ssa;             /* --ssa or --no-ssa: the SSA optimiser's path (CONS32CC_SSA_DEFAULT) */
    int no_ssa_guard;    /* measure SSA without the per-function comparison */
    int ssa_naive;       /* --ssa-naive: the SSA path with step 2's lowering, for tests */
    int ssa_dump;        /* --ssa-dump: print each lifted function's SSA form to stderr */
    int ssa_report;      /* --ssa-report: print each function's refusal and the totals to stderr */
    const char *output;
    const char *includes[MAX_INCLUDES + 2]; /* then the runtime or system directory and NULL */
    int include_count;
    const char *inputs[MAX_INPUTS];
    int input_count;
} Options;

extern const char options_usage[];

/* Fills opt, which the caller zeroed, from argv. Returns 0 after reporting an error. */
int options_parse(Options *opt, int argc, char **argv);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
