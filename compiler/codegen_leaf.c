/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gen.h"

/* Only generated stack arithmetic and local branches can run without a saved FP in this
 * opt-in pass. In particular, native context operations, memory accesses, division, calls
 * and pinned assembly do not qualify. Inspecting emitted instructions also sees implicit
 * runtime calls, context operations and the compiler's own frame references. */
static int leaf_instruction(const Insn *in)
{
    if (in->fixed) {
        return 0;
    }
    switch (in->op) {
    case OP_LIT:
    case OP_DUP:
    case OP_DROP:
    case OP_SWAP:
    case OP_ADD:
    case OP_SUB:
    case OP_AND:
    case OP_OR:
    case OP_XOR:
    case OP_EQ:
    case OP_ULT:
    case OP_JMP:
    case OP_JZ:
    case OP_RET:
    case OP_SHL:
    case OP_SHR:
    case OP_SAR:
    case OP_MUL:
    case OP_NEG:
    case OP_NOT:
    case OP_LT:
    case OP_GT:
    case OP_LE:
    case OP_OVER:
    case OP_ROT:
    case OP_PICK:
    case OP_LEAVE:
    case OP_LABEL:
        return 1;
    default:
        return 0;
    }
}

/* The function is still the tail of the image and symbol addresses have not been assigned.
 * Remove its ENTER and each generated LEAVE, keeping the matching RET and every label. */
void gen_omit_leaf_frame(Gen *g, int enter)
{
    Obj *fn = g->fn;
    Image *image = g->im;
    int out = enter;
    int i;

    if (g->frame != 0 || fn->linkage != LINK_INTERNAL || fn->def_runtime || fn->is_interrupt ||
        !fn->type->is_prototype || fn->type->param_count != 0 || fn->type->is_variadic) {
        return;
    }
    for (i = enter + 1; i < image->count; i++) {
        if (!leaf_instruction(&image->code[i])) {
            return;
        }
    }
    for (i = enter + 1; i < image->count; i++) {
        if (image->code[i].op != OP_LEAVE) {
            image->code[out++] = image->code[i];
        }
    }
    image->count = out;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
