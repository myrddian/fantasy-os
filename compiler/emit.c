/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "emit.h"

#include "native_pack.h"

#include <stdlib.h>
#include <string.h>

/* The instruction list and the symbol table behind it. */

static void *grow(void *data, int *cap, int need, size_t size)
{
    int next = *cap == 0 ? 256 : *cap;

    if (need <= *cap) {
        return data;
    }
    while (next < need) {
        next *= 2;
    }
    data = realloc(data, (size_t)next * size);
    if (data == NULL) {
        abort();
    }
    *cap = next;
    return data;
}

void image_init(Image *im)
{
    memset(im, 0, sizeof *im);
}

void image_free(Image *im)
{
    free(im->code);
    free(im->syms);
    memset(im, 0, sizeof *im);
}

int image_new_id(Image *im)
{
    im->syms = grow(im->syms, &im->sym_cap, im->sym_count + 1, sizeof *im->syms);
    memset(&im->syms[im->sym_count], 0, sizeof im->syms[0]);
    im->sym_count++;
    return im->sym_count - 1;
}

void image_set_name(Image *im, int id, const char *name)
{
    im->syms[id].name = name;
}

void image_reserve_bss(Image *im, int id, uint32_t size)
{
    im->syms[id].is_bss = 1;
    im->syms[id].bss_size = (size + 3u) & ~3u;
}

void image_place(Image *im, int id, uint32_t addr)
{
    im->syms[id].addr = addr;
    im->syms[id].placed = 1;
}

static int append(Image *im, Op op, OperandKind kind, uint32_t imm, int ref)
{
    Insn *in;

    im->code = grow(im->code, &im->cap, im->count + 1, sizeof *im->code);
    in = &im->code[im->count];
    in->op = op;
    in->kind = kind;
    in->imm = imm;
    in->ref = ref;
    in->fixed = 0;
    in->form = NATIVE_AUTO;
    in->size = 0;
    in->effect = 0;
    in->push = 0;
    in->pop = 0;
    in->access = ACCESS_UNMARKED;
    in->pad = 0;
    im->count++;
    return im->count - 1;
}

int emit_op(Image *im, Op op)
{
    return append(im, op, OPND_NONE, 0, -1);
}

int emit_imm(Image *im, Op op, uint32_t imm)
{
    return append(im, op, OPND_IMM, imm, -1);
}

int emit_ref(Image *im, Op op, int ref, uint32_t offset)
{
    return append(im, op, OPND_REF, offset, ref);
}

void emit_label(Image *im, int ref)
{
    append(im, OP_LABEL, OPND_NONE, 0, ref);
    im->syms[ref].in_image = 1;
}

int insn_size(const Insn *in)
{
    if (in->op == OP_LABEL) {
        return 0;
    }
    if (in->op == OP_WORD) {
        return 4;
    }
    if ((in->op == OP_NOP && in->pad) || in->size != 0) {
        return in->size;
    }
    return in->kind == OPND_NONE ? PACKED_SHORT_BYTES : PACKED_LONG_BYTES;
}

uint32_t image_operand(const Image *im, int i)
{
    const Insn *in = &im->code[i];

    if (in->kind == OPND_REF) {
        return im->syms[in->ref].addr + in->imm;
    }
    return in->imm;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
