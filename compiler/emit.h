/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_COMPILER_EMIT_H
#define CONS32_COMPILER_EMIT_H

#include "buffer.h"
#include "opcode.h"

#include <stdint.h>

/*
 * The image under construction: a list of native ISA v6 instructions, data words and labels
 * with symbolic operands. Both writers work from this one list, so the C32N image and the -S
 * text cannot disagree. Addresses are assigned by image_layout once code generation is done.
 *
 * A symbol is an integer id from image_new_id. It names a label in the list (a function, a
 * static object, a branch target) or a reserved BSS block, and optionally has an assembly name;
 * an unnamed id prints as __L<id>.
 */


typedef enum OperandKind {
    OPND_NONE,
    OPND_IMM, /* imm */
    OPND_REF  /* the address of symbol ref, plus imm */
} OperandKind;

/* How a load or store reaches its object, recorded by gen_load and gen_store for the value model
 * (docs/adr/0035-value-model.md). Any other load or store is unmarked. */
typedef enum InsnAccess {
    ACCESS_UNMARKED, /* not a C object access the code generator recorded */
    ACCESS_TRACKED,  /* an untagged object: its value may be reused */
    ACCESS_FRESH,    /* volatile or __shared: read at each use */
    ACCESS_DEVICE    /* __device: read at each use, never merged or reordered */
} InsnAccess;

typedef struct Insn {
    Op op;
    OperandKind kind;
    uint32_t imm;
    int ref;
    int fixed; /* written in a HolyC32 asm block: no peephole rule may touch it */
    uint8_t form; /* NativeForm requested by source */
    uint8_t size; /* encoded instruction length, assigned by image_layout */
    uint8_t effect; /* a CALL, CALLI or native op whose stack effect pop and push record */
    uint8_t push;
    uint16_t pop;
    uint8_t access; /* InsnAccess: what a load or store of a C object reaches (value_model.h) */
    uint8_t pad;    /* a NOP image_layout put for an aligned label: 2 bytes or none; its imm is
                     * the parity of the instructions between it and the label */
} Insn;

typedef struct Symbol {
    const char *name; /* the assembly label, or NULL for __L<id> */
    uint32_t addr;
    int placed;       /* 1 once the address is known */
    int in_image;     /* defined by an OP_LABEL, so -S may refer to it by name */
    uint32_t bss_size; /* a BSS block: bytes reserved after the image */
    int is_bss;
    int unknown_extent; /* undefined here, a layout name or an incomplete array: its size is not known */
    int is_local;      /* internal linkage or a compiler helper: STB_LOCAL in an object */
    int align;         /* a hot loop's head: image_layout starts it at a word address */
    int stack_need;    /* a function step 4 lowered: the most data-stack words a call to it adds,
                        * its arguments included; 0 when not known (ssa_alloc_calls.c) */
} Symbol;

typedef struct Image {
    Insn *code;
    int count;
    int cap;
    Symbol *syms;
    int sym_count;
    int sym_cap;
    /* Set by image_layout. */
    uint32_t size;       /* bytes of code and data, the image's payload */
    uint32_t bss_start;  /* the image end rounded up to a data word */
    uint32_t bss_end;
    uint32_t heap_start; /* bss_end rounded up to 8 */
} Image;

/* Maximum RAM below the stacks (spec/isa/native-v6.md). */
#define IMAGE_LIMIT 0x0FE00000u

void image_init(Image *im);
void image_free(Image *im);

int image_new_id(Image *im);
void image_set_name(Image *im, int id, const char *name);
/* Reserves size bytes (rounded up to 4) of BSS, aligned to 4, for symbol id. */
void image_reserve_bss(Image *im, int id, uint32_t size);
/* Places symbol id at a fixed address, outside the instruction list. */
void image_place(Image *im, int id, uint32_t addr);

/* Each returns the index of the new entry, so an operand can be patched later. */
int emit_op(Image *im, Op op);
int emit_imm(Image *im, Op op, uint32_t imm);
int emit_ref(Image *im, Op op, int ref, uint32_t offset);
void emit_label(Image *im, int ref);

typedef enum ImageLayout { IMAGE_TOO_LARGE, IMAGE_LAID_OUT, IMAGE_BAD_FORM } ImageLayout;

/* Assigns byte offsets and instruction forms. Object text and data are laid out separately. */
ImageLayout image_layout(Image *im, int object);
/* Returns the resolved operand word of entry i. */
uint32_t image_operand(const Image *im, int i);
/* The bytes of entry i. Before layout, an as-yet-unsized operand is conservatively long. */
int insn_size(const Insn *in);

/* peephole.c: local rewrites of the finished list, run before image_layout. */
/* An optional map records positions before original entries and at the end. Only labels and
 * the end sentinel are stable anchors because later rewrites can remove other entries. */
void peephole(Image *im, int *positions);
/* The same without joining a constant to a symbol's addend: for the code the SSA path lifts, which
 * keeps one symbol address and adds the offsets to it, where each joined addend would be one more
 * relocation for the loader. */
void peephole_lift(Image *im);

/* image.c: the C32N v6 image and asm_out.c: its portable assembly spelling. */
void image_write_c32n(const Image *im, Buffer *b);
void asm_write(const Image *im, Buffer *b);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
