#include "emit.h"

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
    if (in->op == OP_WORD || in->kind == OPND_NONE) {
        return 4;
    }
    return 8;
}

/* Labels take the address of the next entry; BSS blocks follow the image. */
int image_layout(Image *im)
{
    uint32_t addr = 0;
    int i;

    for (i = 0; i < im->count; i++) {
        if (im->code[i].op == OP_LABEL) {
            image_place(im, im->code[i].ref, addr);
        }
        addr += (uint32_t)insn_size(&im->code[i]);
        if (addr > IMAGE_LIMIT) {
            return 0;
        }
    }
    im->size = addr;
    im->bss_start = addr;
    for (i = 0; i < im->sym_count; i++) {
        if (im->syms[i].is_bss) {
            if (im->syms[i].bss_size > IMAGE_LIMIT - addr) {
                return 0;
            }
            image_place(im, i, addr);
            addr += im->syms[i].bss_size;
        }
    }
    im->bss_end = addr;
    im->heap_start = (addr + 7u) & ~7u;
    return im->heap_start <= IMAGE_LIMIT;
}

uint32_t image_operand(const Image *im, int i)
{
    const Insn *in = &im->code[i];

    if (in->kind == OPND_REF) {
        return im->syms[in->ref].addr + in->imm;
    }
    return in->imm;
}
