/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "elf_out.h"

#include "elf_internal.h"
#include "native_pack.h"

#include <stdlib.h>
#include <string.h>

/* The contents of an ELF relocatable object (spec/abi/elf-v1.md): the sections of the list
 * entries and symbols, .symtab and the relocations. elf_file.c writes the container. */

static void *table(int count, size_t size)
{
    void *p = malloc((size_t)(count > 0 ? count : 1) * size);

    if (p == NULL) {
        abort();
    }
    memset(p, 0, (size_t)(count > 0 ? count : 1) * size);
    return p;
}

/* Instructions go to .text and data words to .data. A label belongs to the section of the next
 * entry that occupies space, or to .text at the end of the list. */
static void assign_entries(ElfOut *e)
{
    const Image *im = e->im;
    uint32_t off[SEC_COUNT];
    int next = SEC_TEXT;
    int i;

    for (i = im->count - 1; i >= 0; i--) {
        if (im->code[i].op != OP_LABEL) {
            next = im->code[i].op == OP_WORD ? SEC_DATA : SEC_TEXT;
        }
        e->entry_sec[i] = next;
    }
    memset(off, 0, sizeof off);
    for (i = 0; i < im->count; i++) {
        const Insn *in = &im->code[i];

        if (in->op == OP_LABEL) {
            e->sym_sec[in->ref] = e->entry_sec[i];
            e->sym_off[in->ref] = off[e->entry_sec[i]];
        }
        off[e->entry_sec[i]] += (uint32_t)insn_size(in);
    }
}

/* BSS offsets keep the order image_layout gave; any other placed symbol outside the list is
 * absolute, and an unplaced one is undefined. */
static void assign_symbols(ElfOut *e)
{
    const Image *im = e->im;
    int i;

    for (i = 0; i < im->sym_count; i++) {
        const Symbol *s = &im->syms[i];

        if (s->in_image) {
            continue;
        }
        if (s->is_bss) {
            e->sym_sec[i] = SEC_BSS;
            e->sym_off[i] = s->addr - im->bss_start;
        } else if (s->placed) {
            e->sym_sec[i] = (int)SHN_ABS;
            e->sym_off[i] = s->addr;
        } else {
            e->sym_sec[i] = SEC_UNDEF;
        }
    }
}

/* STT_FUNC in .text, STT_OBJECT in .data or .bss, otherwise STT_NOTYPE. */
static int sym_type(int sec)
{
    if (sec == SEC_TEXT) {
        return STT_FUNC;
    }
    return sec == SEC_DATA || sec == SEC_BSS ? STT_OBJECT : STT_NOTYPE;
}

/* Adds every named symbol of the given binding (0 local, 1 global) to .symtab and .strtab. */
static void put_named(ElfOut *e, int bind, int *index)
{
    Buffer *strtab = &e->sec[SEC_STRTAB];
    int i;

    for (i = 0; i < e->im->sym_count; i++) {
        const Symbol *s = &e->im->syms[i];
        int sec = e->sym_sec[i];

        if (s->name == NULL || (s->is_local ? 0 : 1) != bind) {
            continue;
        }
        elf_put_symbol(&e->sec[SEC_SYMTAB], (uint32_t)strtab->len, e->sym_off[i], bind,
                       sym_type(sec), (uint32_t)sec);
        buf_puts(strtab, s->name);
        buf_putc(strtab, '\0');
        e->sym_index[i] = *index;
        (*index)++;
    }
}

/* The null symbol and the three section symbols, then the named locals, then the globals. */
static void build_symtab(ElfOut *e)
{
    int index = 4;
    int k;

    buf_putc(&e->sec[SEC_STRTAB], '\0');
    elf_put_symbol(&e->sec[SEC_SYMTAB], 0, 0, 0, 0, 0);
    for (k = SEC_TEXT; k <= SEC_BSS; k++) {
        elf_put_symbol(&e->sec[SEC_SYMTAB], 0, 0, STB_LOCAL, STT_SECTION, (uint32_t)k);
    }
    put_named(e, 0, &index);
    e->first_global = index;
    put_named(e, 1, &index);
}

/* Writes the operand or data word of entry i into its section, adding a relocation unless it
 * names an absolute symbol. An unnamed target is relocated against its section symbol. */
static void put_operand(ElfOut *e, int i)
{
    const Insn *in = &e->im->code[i];
    int sec = e->entry_sec[i];
    uint32_t addend = in->imm;
    uint32_t sym;

    if (in->kind != OPND_REF || e->sym_sec[in->ref] == (int)SHN_ABS) {
        elf_put_u32(&e->sec[sec], in->kind == OPND_REF ? e->sym_off[in->ref] + in->imm : in->imm);
        return;
    }
    sym = (uint32_t)e->sym_index[in->ref];
    if (sym == 0) {
        sym = (uint32_t)e->sym_sec[in->ref];
        addend += e->sym_off[in->ref];
    }
    elf_put_u32(&e->sec[sec == SEC_TEXT ? SEC_REL_TEXT : SEC_REL_DATA], (uint32_t)e->sec[sec].len);
    elf_put_u32(&e->sec[sec == SEC_TEXT ? SEC_REL_TEXT : SEC_REL_DATA],
                (sym << 8) | (sec == SEC_TEXT ? R_CONS32_N32 : R_CONS32_32));
    elf_put_u32(&e->sec[sec], addend);
}

static void build_contents(ElfOut *e)
{
    int i;

    for (i = 0; i < e->im->count; i++) {
        const Insn *in = &e->im->code[i];

        if (in->op == OP_LABEL) {
            continue;
        }
        if (in->op != OP_WORD) {
            uint32_t pc = (uint32_t)e->sec[SEC_TEXT].len;
            uint32_t operand = in->kind == OPND_REF ? e->sym_off[in->ref] + in->imm : in->imm;

            elf_put_u16(&e->sec[SEC_TEXT], packed_header(in, operand, pc));
            if (in->size != PACKED_LONG_BYTES) {
                continue;
            }
        }
        put_operand(e, i);
    }
}

void elf_write(const Image *im, Buffer *b)
{
    ElfOut e;
    int k;

    memset(&e, 0, sizeof e);
    e.im = im;
    e.entry_sec = table(im->count, sizeof *e.entry_sec);
    e.sym_sec = table(im->sym_count, sizeof *e.sym_sec);
    e.sym_off = table(im->sym_count, sizeof *e.sym_off);
    e.sym_index = table(im->sym_count, sizeof *e.sym_index);
    for (k = 0; k < SEC_COUNT; k++) {
        buf_init(&e.sec[k]);
    }
    assign_entries(&e);
    assign_symbols(&e);
    build_symtab(&e);
    build_contents(&e);
    elf_write_file(e.sec, im->bss_end - im->bss_start, (uint32_t)e.first_global, b);
    for (k = 0; k < SEC_COUNT; k++) {
        buf_free(&e.sec[k]);
    }
    free(e.entry_sec);
    free(e.sym_sec);
    free(e.sym_off);
    free(e.sym_index);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
