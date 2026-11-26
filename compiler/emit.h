#ifndef CONS32_COMPILER_EMIT_H
#define CONS32_COMPILER_EMIT_H

#include "buffer.h"

#include <stdint.h>

/*
 * The image under construction: a list of native ISA v2 instructions, data words and labels
 * with symbolic operands. Both writers work from this one list, so the C32N image and the -S
 * text cannot disagree. Addresses are assigned by image_layout once code generation is done.
 *
 * A symbol is an integer id from image_new_id. It names a label in the list (a function, a
 * static object, a branch target) or a reserved BSS block, and optionally has an assembly name;
 * an unnamed id prints as __L<id>.
 */

/* Opcodes 00-3B of spec/isa/native-v2.md, then the pseudo entries. */
typedef enum Op {
    OP_HALT, OP_LIT, OP_DUP, OP_DROP, OP_SWAP, OP_ADD, OP_SUB, OP_AND, OP_OR, OP_XOR, OP_EQ,
    OP_ULT, OP_LOAD, OP_STORE, OP_JMP, OP_JZ, OP_CALL, OP_RET, OP_CONS, OP_CAR, OP_CDR, OP_TAG,
    OP_FIX, OP_UNFIX, OP_LOADB, OP_LOADBS, OP_STOREB, OP_LOADH, OP_LOADHS, OP_STOREH, OP_SHL,
    OP_SHR, OP_SAR, OP_MUL, OP_DIV, OP_MOD, OP_DIVU, OP_MODU, OP_NEG, OP_NOT, OP_LT, OP_GT,
    OP_LE, OP_OVER, OP_ROT, OP_PICK, OP_CALLI, OP_JMPI, OP_ENTER, OP_LEAVE, OP_LDL, OP_STL,
    OP_LEAL, OP_EI, OP_DI, OP_IRET, OP_SETIVEC, OP_RDCTX, OP_WRCTX, OP_SPILL,
    OP_LAST_NATIVE = OP_SPILL,
    OP_WORD,  /* a data word: its operand */
    OP_LABEL  /* defines symbol ref at this address; occupies nothing */
} Op;

typedef enum OperandKind {
    OPND_NONE,
    OPND_IMM, /* imm */
    OPND_REF  /* the address of symbol ref, plus imm */
} OperandKind;

typedef struct Insn {
    Op op;
    OperandKind kind;
    uint32_t imm;
    int ref;
} Insn;

typedef struct Symbol {
    const char *name; /* the assembly label, or NULL for __L<id> */
    uint32_t addr;
    int placed;       /* 1 once the address is known */
    int in_image;     /* defined by an OP_LABEL, so -S may refer to it by name */
    uint32_t bss_size; /* a BSS block: bytes reserved after the image */
    int is_bss;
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
    uint32_t bss_start;  /* the image end */
    uint32_t bss_end;
    uint32_t heap_start; /* bss_end rounded up to 8 */
} Image;

/* The top of the region that code, data, BSS and the heap share (spec/isa/native-v2.md). */
#define IMAGE_LIMIT 0x00C00000u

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

/* Assigns every address. Returns 0 when the program does not fit below IMAGE_LIMIT. */
int image_layout(Image *im);
/* Returns the resolved operand word of entry i. */
uint32_t image_operand(const Image *im, int i);
/* The bytes of entry i: 0, 4 or 8. */
int insn_size(const Insn *in);

/* peephole.c: local rewrites of the finished list, run before image_layout. */
void peephole(Image *im);

/* image.c */
void image_write_c32n(Image *im, Buffer *b);
/* asm_out.c */
void asm_write(Image *im, Buffer *b);

#endif
