/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "native_pack.h"
#include "image_pads.h"
#include "image_parity.h"

#include <stdlib.h>
#include <string.h>

/*
 * Loop-head alignment: the fetch unit reads a word at a time, so a hot loop's head that starts at
 * the odd half-word of a word costs its first fetch twice each iteration (phase 2 measured fetch
 * alignment swinging single-loop benches by up to 6.6 %). A label run holding a Symbol.align label
 * gets a pad NOP, sized here: 2 bytes when the run would start at an odd half-word, else none,
 * and a pad of none leaves the image. The pad goes after the nearest earlier jump or return when
 * there is one near, where no path runs it, else just before the run, where the path into the
 * loop runs it once per entry (image_pad_sites). Relaxing a branch shrinks it by 4 bytes, so no
 * pad's size changes while the branches settle.
 */

/* Puts a pad NOP for each run of labels that holds an aligned label: before the run, or where no
 * path runs it (image_pad_sites). Its imm is the parity of the instructions between. */
static void insert_pads(Image *im)
{
    char *site = malloc((size_t)im->count + 1);
    Insn *code;
    int pads;
    int n = 0;
    int i;

    if (site == NULL) {
        abort();
    }
    pads = image_pad_sites(im, site);
    if (pads == 0) {
        free(site);
        return;
    }
    code = malloc(sizeof *code * (size_t)(im->count + pads));
    if (code == NULL) {
        abort();
    }
    for (i = 0; i < im->count; i++) {
        if (site[i]) {
            memset(&code[n], 0, sizeof code[n]);
            code[n].op = OP_NOP;
            code[n].kind = OPND_NONE;
            code[n].imm = (uint32_t)(site[i] - 1);
            code[n].ref = -1;
            code[n].form = NATIVE_AUTO;
            code[n++].pad = 1;
        }
        code[n++] = im->code[i];
    }
    free(site);
    free(im->code);
    im->code = code;
    im->count = n;
    im->cap = n;
}

/* Removes the pads of no bytes. */
static void drop_empty_pads(Image *im)
{
    int n = 0;
    int i;

    for (i = 0; i < im->count; i++) {
        if (im->code[i].op != OP_NOP || !im->code[i].pad || im->code[i].size != 0) {
            im->code[n++] = im->code[i];
        }
    }
    im->count = n;
}

typedef struct LabelPlace {
    int entry;
    int text;
} LabelPlace;

static void seed_sizes(Image *im, LabelPlace *labels)
{
    int text = 0;
    int i;

    for (i = 0; i < im->sym_count; i++) {
        labels[i].entry = -1;
        labels[i].text = 0;
    }
    for (i = im->count - 1; i >= 0; i--) {
        Insn *in = &im->code[i];
        uint8_t extension;

        if (in->op == OP_LABEL) {
            labels[in->ref].entry = i;
            labels[in->ref].text = text;
        } else if (in->op == OP_WORD) {
            text = 0;
        } else {
            text = 1;
            if (in->kind == OPND_NONE || in->form == NATIVE_SHORT ||
                (in->form == NATIVE_AUTO && in->kind == OPND_IMM && !packed_control(in->op) &&
                 packed_short(in->op, in->imm, 0, &extension))) {
                in->size = PACKED_SHORT_BYTES;
            } else {
                in->size = PACKED_LONG_BYTES;
            }
        }
    }
}

static void bind_labels(Image *im, int start, int end, uint32_t address)
{
    int i;

    for (i = start; i < end; i++) {
        image_place(im, im->code[i].ref, address);
    }
}

static uint32_t assign_offsets(Image *im, uint32_t *offsets, int object)
{
    uint32_t text = 0;
    uint32_t data = 0;
    int pending = 0;
    int i;

    for (i = 0; i < im->count; i++) {
        const Insn *in = &im->code[i];
        uint32_t *next = &text;

        if (in->op == OP_LABEL) {
            continue;
        }
        if (in->op == OP_NOP && in->pad) {
            im->code[i].size = (uint8_t)((text + 2u * in->imm) & 2u);
        }
        if (in->op == OP_WORD) {
            if (object) {
                next = &data;
            } else {
                text = (text + 3u) & ~3u;
            }
        }
        bind_labels(im, pending, i, *next);
        offsets[i] = *next;
        *next += (uint32_t)insn_size(in);
        pending = i + 1;
    }
    bind_labels(im, pending, im->count, text);
    return object ? ((text + 3u) & ~3u) + data : text;
}

static int known_code_label(const Insn *in, const LabelPlace *labels)
{
    return in->kind == OPND_REF && in->imm == 0 && labels[in->ref].text;
}

static uint32_t relax(Image *im, uint32_t *offsets, const LabelPlace *labels, int object)
{
    uint32_t size;
    int changed;
    int i;

    do {
        size = assign_offsets(im, offsets, object);
        changed = 0;
        for (i = 0; i < im->count; i++) {
            Insn *in = &im->code[i];
            uint32_t target;
            uint8_t extension;

            if (in->size != PACKED_LONG_BYTES || in->form != NATIVE_AUTO ||
                !packed_control(in->op) || !known_code_label(in, labels)) {
                continue;
            }
            target = im->syms[in->ref].addr;
            if (labels[in->ref].entry > i) {
                target -= PACKED_LONG_BYTES - PACKED_SHORT_BYTES;
            }
            if (packed_short(in->op, target, offsets[i], &extension)) {
                in->size = PACKED_SHORT_BYTES;
                changed = 1;
            }
        }
    } while (changed);
    return size;
}

static int validate_forms(const Image *im, const uint32_t *offsets, const LabelPlace *labels,
                          int object)
{
    int i;

    for (i = 0; i < im->count; i++) {
        const Insn *in = &im->code[i];
        uint8_t extension;

        if (in->op == OP_LABEL || in->op == OP_WORD || in->kind == OPND_NONE) {
            continue;
        }
        if (packed_control(in->op) &&
            ((in->kind == OPND_IMM && (in->imm & 1u) != 0) ||
             (in->kind == OPND_REF && labels[in->ref].entry >= 0 && !known_code_label(in, labels)))) {
            return 0;
        }
        if (in->size != PACKED_SHORT_BYTES) {
            continue;
        }
        if ((in->kind == OPND_REF && (!packed_control(in->op) || !known_code_label(in, labels))) ||
            (object && packed_control(in->op) && in->kind != OPND_REF)) {
            return 0;
        }
        if (!packed_short(in->op, image_operand(im, i), offsets[i], &extension)) {
            return 0;
        }
    }
    return 1;
}

static ImageLayout reserve_bss(Image *im, uint32_t size, int object)
{
    uint32_t address;
    int i;

    if ((!object && size == 0) || size > IMAGE_LIMIT) {
        return IMAGE_TOO_LARGE;
    }
    im->size = size;
    im->bss_start = (size + 3u) & ~3u;
    address = im->bss_start;
    for (i = 0; i < im->sym_count; i++) {
        if (im->syms[i].is_bss) {
            if (im->syms[i].bss_size > IMAGE_LIMIT - address) {
                return IMAGE_TOO_LARGE;
            }
            image_place(im, i, address);
            address += im->syms[i].bss_size;
        }
    }
    im->bss_end = address;
    im->heap_start = (address + 7u) & ~7u;
    return im->heap_start <= IMAGE_LIMIT ? IMAGE_LAID_OUT : IMAGE_TOO_LARGE;
}

ImageLayout image_layout(Image *im, int object)
{
    size_t n = (size_t)(im->count > 0 ? im->count : 1);
    size_t syms = (size_t)(im->sym_count > 0 ? im->sym_count : 1);
    uint32_t *offsets = malloc(n * sizeof *offsets);
    LabelPlace *labels = malloc(syms * sizeof *labels);
    ImageLayout result;
    uint32_t size;

    if (offsets == NULL || labels == NULL) {
        abort();
    }
    insert_pads(im);
    image_order_literals(im, object);
    offsets = realloc(offsets, (size_t)(im->count > 0 ? im->count : 1) * sizeof *offsets);
    if (offsets == NULL) {
        abort();
    }
    seed_sizes(im, labels);
    size = relax(im, offsets, labels, object);
    result = validate_forms(im, offsets, labels, object) ? reserve_bss(im, size, object) : IMAGE_BAD_FORM;
    drop_empty_pads(im);
    free(offsets);
    free(labels);
    return result;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
