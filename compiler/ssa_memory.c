/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa.h"

#include <limits.h>

/* Memory states, bases and clobbers (docs/superpowers/specs/2026-11-30-compiler-ssa-design.md,
 * step 2, "Memory"). One token chain orders every operation that may touch memory: each reads
 * the current state, and a store, a call or another operation that clobbers all memory, or a
 * fresh or device load, makes the next one, so fresh and device accesses keep their order. The
 * state is a variable of ssa_vars.c, so joins and loops get their memory parameters as frame
 * variables do.
 *
 * Calls, CALLI, the block operations, OUTW, WAITIRQ, the pair operations and any other native
 * operation with a recorded stack effect clobber all memory, as do a store the code generator
 * did not mark (ACCESS_UNMARKED) and a device store, which may start DMA into RAM. ENTER and
 * LEAVE move the frame: they clobber frame and pointer memory. A symbol of unknown extent (a
 * layout name, an undefined symbol, an incomplete array) is a pointer base. Any other store
 * clobbers what its base may reach. */

static int store_width(int code);

/* 1 when op may change any memory at all. */
static int clobbers_all(const SsaOp *op)
{
    if (op->effect || (op->access == ACCESS_DEVICE && store_width(op->code) > 0)) {
        return 1;
    }
    switch (op->code) {
    case OP_CALL:
    case OP_CALLI:
    case OP_MOVEW:
    case OP_MOVEB:
    case OP_FILLW:
    case OP_FILLB:
    case OP_MOVER:
    case OP_FILLR:
    case OP_MOVEK:
    case OP_OUTW:
    case OP_WAITIRQ:
    case OP_CONS:
    case OP_PAIRSET: return 1;
    default: return 0;
    }
}

/* The bytes a load reads, or 0 when op is not a load. */
static int load_width(int code)
{
    switch (code) {
    case OP_LOADB:
    case OP_LOADBS: return 1;
    case OP_LOADH:
    case OP_LOADHS: return 2;
    case OP_LOAD:
    case OP_LDL:
    case OP_CAR:
    case OP_CDR: return 4;
    default: return 0;
    }
}

/* The bytes a store writes, or 0 when op is not a store. */
static int store_width(int code)
{
    switch (code) {
    case OP_STOREB: return 1;
    case OP_STOREH: return 2;
    case OP_STORE:
    case OP_STL: return 4;
    default: return 0;
    }
}

static int is_fresh(const SsaOp *op)
{
    return op->access == ACCESS_FRESH || op->access == ACCESS_DEVICE;
}

static int is_frame_edge(const SsaOp *op)
{
    return op->code == OP_ENTER || op->code == OP_LEAVE;
}

/* 1 when op makes a new memory state. */
static int makes_state(const SsaOp *op)
{
    return clobbers_all(op) || is_frame_edge(op) || store_width(op->code) > 0 ||
           (load_width(op->code) > 0 && is_fresh(op));
}

void ssa_memory_step(SsaFunc *f, int b, int id)
{
    int memory = ssa_vars_memory(f);
    int state;

    if (!makes_state(&f->ops[id]) && load_width(f->ops[id].code) == 0) {
        return;
    }
    state = ssa_vars_read(f, memory, b);
    f->ops[id].mem_in = state;
    if (makes_state(&f->ops[id])) {
        f->ops[id].mem_out = id;
        ssa_vars_write(f, memory, b, id);
    }
}

static int is_constant(const SsaOp *op)
{
    return op->code == OP_LIT && op->kind == OPND_IMM;
}

/* 1 when op may form an address of an object: a symbol, a frame address or a sum. */
static int is_address(const SsaOp *op)
{
    return op->code == OP_ADD || op->code == OP_LEAL || (op->code == OP_LIT && op->kind == OPND_REF);
}

/* Sets the base of op to kind, from the offset when it is known, else the whole range. */
static void set_base(SsaOp *op, SsaBase kind, int ref, uint32_t offset, int known, int width)
{
    int32_t lo = (int32_t)offset;

    op->base = (uint8_t)kind;
    op->base_ref = ref;
    known = known && lo <= INT32_MAX - width && (kind == SSA_BASE_FRAME || lo >= 0);
    op->base_lo = known ? lo : kind == SSA_BASE_FRAME ? INT32_MIN : 0;
    op->base_hi = known ? lo + width : INT32_MAX;
}

/* The base of an access of width bytes at address value addr: a symbol's address or a frame
 * address (LEAL), plus constants, or plus an unknown index, which C keeps inside the object;
 * anything else is a pointer. */
static void address_base(const SsaFunc *f, int addr, int width, SsaOp *op)
{
    uint32_t offset = 0;
    int known = 1;
    int steps;

    for (steps = 0; steps < 8 && addr >= 0; steps++) {
        const SsaOp *a = &f->ops[addr];
        const SsaOp *x;
        const SsaOp *y;

        if (a->code == OP_LIT && a->kind == OPND_REF) {
            if (f->im->syms[a->ref].unknown_extent) {
                break;
            }
            set_base(op, SSA_BASE_SYMBOL, a->ref, a->imm + offset, known, width);
            return;
        }
        if (a->code == OP_LEAL) {
            set_base(op, SSA_BASE_FRAME, -1, a->imm + offset, known, width);
            return;
        }
        if (a->code != OP_ADD) {
            break;
        }
        x = &f->ops[a->args[0]];
        y = &f->ops[a->args[1]];
        if (is_constant(y) || is_constant(x)) {
            offset += is_constant(y) ? y->imm : x->imm;
            addr = is_constant(y) ? x->id : y->id;
        } else if (is_address(x) != is_address(y)) {
            known = 0;
            addr = is_address(x) ? x->id : y->id;
        } else {
            break;
        }
    }
    op->base = SSA_BASE_POINTER;
}

void ssa_memory_bases(SsaFunc *f)
{
    int k;
    int i;

    for (k = 0; k < f->nrpo; k++) {
        const SsaBlock *block = &f->blocks[f->rpo[k]];

        for (i = 0; i < block->nops; i++) {
            SsaOp *op = &f->ops[block->ops[i]];
            int width = load_width(op->code) + store_width(op->code);

            if (op->code == OP_LDL || op->code == OP_STL) {
                set_base(op, SSA_BASE_FRAME, -1, op->imm, 1, 4);
            } else if (op->code == OP_CAR || op->code == OP_CDR) {
                op->base = SSA_BASE_POINTER;
            } else if (width > 0) {
                address_base(f, op->args[load_width(op->code) > 0 ? 0 : 1], width, op);
            }
        }
    }
}

int ssa_memory_clobbers(const SsaOp *store_or_call, const SsaOp *load)
{
    const SsaOp *e = store_or_call;

    if (!makes_state(e) || load->base == SSA_BASE_NONE) {
        return 0;
    }
    if (is_fresh(load)) {
        return 1; /* fresh and device accesses keep their order */
    }
    if (is_frame_edge(e)) {
        return load->base == SSA_BASE_FRAME || load->base == SSA_BASE_POINTER;
    }
    if (load_width(e->code) > 0) {
        return 0; /* a fresh load changes no tracked bytes */
    }
    if (clobbers_all(e) || e->access == ACCESS_UNMARKED || e->base == SSA_BASE_POINTER ||
        load->base == SSA_BASE_POINTER) {
        return 1;
    }
    if (e->base != load->base || (e->base == SSA_BASE_SYMBOL && e->base_ref != load->base_ref)) {
        return 0;
    }
    return e->base_lo < load->base_hi && load->base_lo < e->base_hi;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
