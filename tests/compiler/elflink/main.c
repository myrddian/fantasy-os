/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "elflink.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * elflink -o out.c32n -base ADDR obj... (spec/abi/elf-v1.md#elflink). Lays out every object's
 * .text and .data from ADDR in command-line order, then every .bss, resolves the globals across
 * the objects, applies both packed relocation types and writes a C32N v6 image with the stub of stub.c at 0. The
 * entry is the __cc_entry of the one program object among them.
 */

#define IMAGE_LIMIT 0x00E00000u

static int place(Link *l, Section *s, uint32_t *addr, const char *path)
{
    if (s->size > IMAGE_LIMIT - *addr) {
        return link_error(l, "the image does not fit below 00E00000 at", path);
    }
    s->addr = *addr;
    *addr += s->size;
    return 1;
}

/* Concatenate text sections, each at the next word as ld lays them out, align data at the next
 * word, then reserve BSS. */
static int lay_out(Link *l, uint32_t base)
{
    uint32_t addr = base;
    int i;

    for (i = 0; i < l->count; i++) {
        addr = (addr + 3u) & ~3u;
        if (!place(l, &l->objs[i].sec[SEC_TEXT], &addr, l->objs[i].path)) {
            return 0;
        }
    }
    l->text_end = addr;
    addr = (addr + 3u) & ~3u;
    for (i = 0; i < l->count; i++) {
        if (!place(l, &l->objs[i].sec[SEC_DATA], &addr, l->objs[i].path)) {
            return 0;
        }
    }
    l->image_end = addr;
    l->stub.bss_start = addr;
    for (i = 0; i < l->count; i++) {
        if (!place(l, &l->objs[i].sec[SEC_BSS], &addr, l->objs[i].path)) {
            return 0;
        }
    }
    l->stub.bss_end = addr;
    l->stub.heap_start = (addr + 7u) & ~7u;
    if (l->stub.heap_start > IMAGE_LIMIT) {
        return link_error(l, "the heap starts above 00E00000 after", l->objs[l->count - 1].path);
    }
    return 1;
}

static int linked_target(const Link *l, uint32_t address, const uint32_t defined[STUB_DEFINED])
{
    int i;

    for (i = 0; i < STUB_DEFINED; i++) {
        if (defined[i] == address) {
            return 1;
        }
    }
    for (i = 0; i < l->count; i++) {
        const Object *o = &l->objs[i];
        uint32_t base = o->sec[SEC_TEXT].addr;

        if (address >= base && elf_text_start(&o->text, address - base)) {
            return 1;
        }
    }
    return 0;
}

/* The reader proved all patch positions. Check resolved control targets before patching. */
static void relocate(Link *l, uint8_t *image, const Object *o, int target, int rel,
                     const uint32_t defined[STUB_DEFINED])
{
    const Section *t = &o->sec[target];
    uint32_t r;

    memcpy(image + t->addr, o->file + t->offset, t->size);
    for (r = 0; r < o->sec[rel].size / 8u; r++) {
        const uint8_t *entry = o->file + o->sec[rel].offset + 8u * r;
        uint32_t offset = get_u32(entry);
        uint32_t info = get_u32(entry + 4);
        uint8_t *at = image + t->addr + offset;
        uint32_t value = get_u32(at) + o->resolved[info >> 8];
        Op op;

        if (target == SEC_TEXT && elf_text_operand(&o->text, offset, &op) &&
            elf_text_transfer(op) && !linked_target(l, value, defined)) {
            link_error(l, "control relocation does not name an instruction start in", o->path);
        } else {
            put_u32(at, value);
        }
    }
}

static int write_image(const char *path, const uint8_t *image, uint32_t size)
{
    static const uint8_t header[8] = { 'C', '3', '2', 'N', 6, 0, 0, 0 };
    FILE *f = fopen(path, "wb");
    int ok;

    if (f == NULL) {
        fprintf(stderr, "elflink: cannot write %s\n", path);
        return 0;
    }
    ok = fwrite(header, 1, sizeof header, f) == sizeof header &&
         fwrite(image, 1, size, f) == size;
    ok = fclose(f) == 0 && ok;
    if (!ok) {
        fprintf(stderr, "elflink: cannot write %s\n", path);
    }
    return ok;
}

/* Lays out, resolves and relocates the loaded objects and writes the image. */
static int link_objects(Link *l, uint32_t base, const char *out)
{
    uint32_t defined[STUB_DEFINED];
    uint8_t *image;
    int i;
    int ok;

    if (base < stub_build(NULL, &l->stub, defined) || base % 4u != 0 || !lay_out(l, base)) {
        if (l->errors == 0) {
            fprintf(stderr, "elflink: -base must be a multiple of 4 past the stub\n");
        }
        return 0;
    }
    find_entry(l);
    collect_globals(l, defined);
    resolve(l);
    image = calloc(l->image_end, 1);
    if (image == NULL) {
        return link_error(l, "out of memory for", out);
    }
    if (l->text_end % 4u != 0) {
        put_u16(image + l->text_end, 0xffffu);
    }
    for (i = 1; i < l->count; i++) {
        const Section *before = &l->objs[i - 1].sec[SEC_TEXT];

        if (before->addr + before->size != l->objs[i].sec[SEC_TEXT].addr) {
            put_u16(image + before->addr + before->size, 0x0043u); /* NOP */
        }
    }
    for (i = 0; i < l->count; i++) {
        relocate(l, image, &l->objs[i], SEC_TEXT, SEC_REL_TEXT, defined);
        relocate(l, image, &l->objs[i], SEC_DATA, SEC_REL_DATA, defined);
    }
    stub_build(image, &l->stub, defined);
    ok = l->errors == 0 && write_image(out, image, l->image_end);
    free(image);
    return ok;
}

static const char usage[] = "usage: elflink -o out.c32n -base ADDR obj...\n";

int main(int argc, char **argv)
{
    static Link l;
    const char *out = NULL;
    const char *base_text = NULL;
    char *end = NULL;
    unsigned long base = 0;
    int ok = 1;
    int i;

    for (i = 1; i < argc; i++) {
        if ((strcmp(argv[i], "-o") == 0 || strcmp(argv[i], "-base") == 0) && i + 1 < argc) {
            *(argv[i][1] == 'o' ? &out : &base_text) = argv[i + 1];
            i++;
        } else if (argv[i][0] != '-' && l.count < MAX_OBJECTS) {
            ok = object_load(&l.objs[l.count], argv[i]) && ok;
            l.count++;
        } else {
            ok = 0;
        }
    }
    if (base_text != NULL) {
        base = strtoul(base_text, &end, 16);
    }
    if (out == NULL || base_text == NULL || *end != '\0' || base >= IMAGE_LIMIT || l.count == 0) {
        fputs(usage, stderr);
        ok = 0;
    }
    ok = ok && link_objects(&l, (uint32_t)base, out);
    for (i = 0; i < l.count; i++) {
        object_free(&l.objs[i]);
    }
    return ok ? 0 : 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
