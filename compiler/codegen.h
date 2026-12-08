/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_COMPILER_CODEGEN_H
#define CONS32_COMPILER_CODEGEN_H

#include "ast.h"
#include "emit.h"

/*
 * Code generation for native ISA v2 following spec/abi/c-calling-v1.md. codegen fills out
 * (initialized by the caller with image_init) with the startup code, every defined function,
 * the internal helpers and the static data, reports undefined references, and lays the image
 * out. It returns the number of errors, 0 on success.
 *
 * With object set it builds a relocatable object instead (spec/abi/elf-v1.md): the entry
 * __cc_entry replaces the startup code (a library object has none), and external references
 * and the layout names may stay undefined, as unplaced named symbols.
 *
 * With no_start set (-nostart) the program must define _start, which the startup code calls.
 * With keep_frames set, every function keeps its physical frame for backtraces.
 * Otherwise, with frameless_leaves set, private native-image leaves may omit their physical frame.
 * With inline_static_leaves set, eligible direct private calls emit their scalar return value.
 * With verify_loop_stacks set, report loop proofs without changing the generated instructions.
 * With cache_loop_locals set, rewrite supported private native-image loops with one cache word.
 * With stack_locals set, and neither loop-stack mode, keep eligible word locals on the data stack
 * (docs/adr/0034-stack-resident-locals.md). With value_reuse set as well, keep a value loaded or
 * computed again in a straight line on the data stack instead (docs/adr/0035-value-model.md).
 * The ssa bits select the SSA optimiser's options: CODEGEN_SSA its path, which lifts each
 * function it accepts, allocates its values to stack slots and the frame and lowers it again in
 * place of the stack-locals pass; CODEGEN_SSA_NAIVE step 2's lowering to frame slots instead, with
 * the stack-locals pass after it, for tests; CODEGEN_SSA_DUMP each function's lifted SSA form and
 * CODEGEN_SSA_REPORT each function's refusal or arena bytes, then the totals, on the diagnostic
 * stream.
 */
enum { CODEGEN_SSA = 1, CODEGEN_SSA_DUMP = 2, CODEGEN_SSA_REPORT = 4, CODEGEN_SSA_NAIVE = 8,
       CODEGEN_SSA_NO_GUARD = 16 };

enum { CODEGEN_INLINE_LEAVES = 1, CODEGEN_AUTO_INLINE = 2 };

int codegen(Program *p, Image *out, int object, int no_start, int keep_frames, int frameless_leaves,
            int inline_static_leaves, int verify_loop_stacks, int cache_loop_locals, int stack_locals,
            int value_reuse, int ssa);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
