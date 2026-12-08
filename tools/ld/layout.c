/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ld.h"

/* The layout of the output (spec/abi/elf-v1.md#merged-objects). The program object comes first,
 * so that its __cc_entry stays at offset 0 of .text, and the others follow in argument order,
 * then the C library. A --library link has no program object and keeps argument order.
 * Each object's .text starts at a multiple of 4, after a NOP when the text before it ends at an
 * odd half-word, so the word-aligned loop heads of each object stay aligned (image_layout.c in
 * the compiler), and data and BSS stay word-aligned. */

/* A short NOP (opcode 43, no extension): what pads .text to the next word. */
static const uint8_t text_pad[2] = { 0x43, 0x00 };

#define SIZE_LIMIT 0xFFFFFFFFu

static void too_large(Link *l, const Object *o, int k)
{
    ld_error(l, o->path, ": the merged ", elf_sec_names[k], " does not fit in 32 bits", NULL);
}

/* Input lengths are already aligned to the output section's required alignment, but for .text,
 * which is padded to the next word first. */
static void append(Link *l, Object *o, int k)
{
    Buffer *b = &l->sec[k];

    if (o->len[k] > SIZE_LIMIT - 3u - (uint32_t)b->len) {
        too_large(l, o, k);
        return;
    }
    if (k == SEC_TEXT && b->len % 4u != 0) {
        buf_put(b, text_pad, sizeof text_pad);
    }
    o->base[k] = (uint32_t)b->len;
    buf_put(b, o->file + o->off[k], o->len[k]);
}

/* The most bytes a merged section can take: its concatenated parts for .text, .data and
 * the relocations, every symbol of every object for .symtab, and all their names for .strtab. */
static size_t merged_size(const Link *l, int k)
{
    size_t total = 0;
    int i;

    if (k == SEC_SYMTAB) {
        total = 4u * SYM_SIZE; /* the null symbol and the three section symbols */
    }
    if (k == SEC_STRTAB) {
        total = 1u;
    }
    for (i = 0; i < l->count; i++) {
        const Object *o = &l->objs[i];

        if (k == SEC_SYMTAB) {
            total += (size_t)o->sym_count * SYM_SIZE;
        } else {
            total += (size_t)o->len[k] + (k == SEC_TEXT ? sizeof text_pad : 0u);
        }
    }
    return total;
}

/* Sizes every merged buffer once, up front, so that none grows by doubling, which holds it twice
 * while it moves and so raises ld's peak heap (tools/ld/heap_cons32.c). */
static void presize(Link *l)
{
    static const int merged[6] = { SEC_TEXT,   SEC_DATA,     SEC_SYMTAB,
                                   SEC_STRTAB, SEC_REL_TEXT, SEC_REL_DATA };
    int i;

    for (i = 0; i < 6; i++) {
        buf_reserve(&l->sec[merged[i]], merged_size(l, merged[i]));
    }
}

void layout_build(Link *l)
{
    int n = 0;
    int i;

    l->order = ld_alloc((size_t)l->count, sizeof *l->order);
    if (l->entry >= 0) {
        l->order[0] = l->entry;
        n = 1;
    }
    for (i = 0; i < l->count; i++) {
        if (i != l->entry) {
            l->order[n] = i;
            n++;
        }
    }
    presize(l);
    for (i = 0; i < l->count; i++) {
        append(l, &l->objs[l->order[i]], SEC_TEXT);
    }
    for (i = 0; i < l->count; i++) {
        append(l, &l->objs[l->order[i]], SEC_DATA);
    }
    for (i = 0; i < l->count; i++) {
        Object *o = &l->objs[l->order[i]];

        if (o->len[SEC_BSS] > SIZE_LIMIT - 3u - l->bss_size) {
            too_large(l, o, SEC_BSS);
            return;
        }
        o->base[SEC_BSS] = l->bss_size;
        l->bss_size += (o->len[SEC_BSS] + 3u) & ~3u;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
