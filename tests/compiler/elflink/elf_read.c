/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "elflink.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Reads an object and checks it against spec/abi/elf-v1.md: the header values, the exact
 * section list, and that every table and name lies inside the file. */

static const char *const sec_names[SEC_COUNT] = { "",        ".text",   ".data",     ".bss",
                                                  ".symtab", ".strtab", ".shstrtab", ".rel.text",
                                                  ".rel.data" };
static const uint32_t sec_types[SEC_COUNT] = { 0, 1, 1, 8, 2, 3, 3, 9, 9 };

uint32_t get_u16(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8);
}

uint32_t get_u32(const uint8_t *p)
{
    return get_u16(p) | (get_u16(p + 2) << 16);
}

void put_u16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

void put_u32(uint8_t *p, uint32_t v)
{
    put_u16(p, v);
    put_u16(p + 2, v >> 16);
}

static int bad(const Object *o, const char *what)
{
    fprintf(stderr, "elflink: %s: %s\n", o->path, what);
    return 0;
}

static int read_file(Object *o)
{
    FILE *f = fopen(o->path, "rb");
    long size;

    if (f == NULL) {
        return bad(o, "cannot open");
    }
    if (fseek(f, 0, SEEK_END) != 0 || (size = ftell(f)) < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return bad(o, "cannot read");
    }
    o->file_size = (size_t)size;
    o->file = malloc(o->file_size + 1u);
    if (o->file == NULL || fread(o->file, 1, o->file_size, f) != o->file_size) {
        fclose(f);
        return bad(o, "cannot read");
    }
    fclose(f);
    return 1;
}

static int check_header(const Object *o)
{
    static const uint8_t ident[7] = { 0x7F, 'E', 'L', 'F', 1, 1, 1 };
    const uint8_t *h = o->file;

    if (o->file_size < 52u || memcmp(h, ident, sizeof ident) != 0) {
        return bad(o, "not an ELF32 little-endian object");
    }
    if (get_u16(h + 16) != 1u || get_u16(h + 18) != 0xC032u || get_u32(h + 20) != 1u) {
        return bad(o, "not an ET_REL object for e_machine 0xC032");
    }
    if (get_u32(h + 36) != 6u) {
        return bad(o, "expected packed native ELF v2");
    }
    if (get_u16(h + 46) != 40u || get_u16(h + 48) != SEC_COUNT || get_u16(h + 50) != SEC_SHSTRTAB) {
        return bad(o, "unexpected section header table");
    }
    if (get_u32(h + 32) % 4u != 0 || get_u32(h + 32) > o->file_size || o->file_size - get_u32(h + 32) < 40u * SEC_COUNT) {
        return bad(o, "section headers outside the file");
    }
    return 1;
}

/* Reads the headers and checks each section's name, type and extent. */
static int overlap(uint32_t a, uint32_t n, uint32_t b, uint32_t m)
{
    return n != 0 && m != 0 && (a <= b ? b - a < n : a - b < m);
}

static int disjoint(const Object *o, uint32_t headers)
{
    int i;
    int j;

    if (overlap(0, 52u, headers, 40u * SEC_COUNT)) {
        return 0;
    }
    for (i = 1; i < SEC_COUNT; i++) {
        const Section *a = &o->sec[i];

        if (i == SEC_BSS) {
            continue;
        }
        if (overlap(a->offset, a->size, 0, 52u) ||
            overlap(a->offset, a->size, headers, 40u * SEC_COUNT)) {
            return 0;
        }
        for (j = 1; j < i; j++) {
            const Section *b = &o->sec[j];

            if (j != SEC_BSS && overlap(a->offset, a->size, b->offset, b->size)) {
                return 0;
            }
        }
    }
    return 1;
}

static int read_sections(Object *o)
{
    uint32_t headers = get_u32(o->file + 32);
    const uint8_t *shdrs = o->file + headers;
    const Section *names = &o->sec[SEC_SHSTRTAB];
    int k;

    for (k = 0; k < SEC_COUNT; k++) {
        const uint8_t *sh = shdrs + 40 * k;

        o->sec[k].offset = get_u32(sh + 16);
        o->sec[k].size = get_u32(sh + 20);
        if (get_u32(sh + 4) != sec_types[k]) {
            return bad(o, "unexpected section type");
        }
        if (k != SEC_BSS && (o->sec[k].offset % 4u != 0 || o->sec[k].offset > o->file_size ||
                             o->file_size - o->sec[k].offset < o->sec[k].size)) {
            return bad(o, "misaligned section or section outside the file");
        }
        if (k >= SEC_TEXT && k <= SEC_BSS && get_u32(sh + 32) != (k == SEC_TEXT ? 2u : 4u)) {
            return bad(o, "invalid section alignment");
        }
    }
    if (!disjoint(o, headers)) {
        return bad(o, "overlapping sections or headers");
    }
    for (k = 1; k < SEC_COUNT; k++) {
        uint32_t name = get_u32(shdrs + 40 * k);
        size_t len = strlen(sec_names[k]);

        if (name >= names->size || names->size - name <= len ||
            memcmp(o->file + names->offset + name, sec_names[k], len + 1u) != 0) {
            return bad(o, "unexpected section list");
        }
    }
    if (o->sec[SEC_TEXT].size % 2u != 0 || o->sec[SEC_DATA].size % 4u != 0 ||
        o->sec[SEC_BSS].size % 4u != 0 ||
        o->sec[SEC_SYMTAB].size % 16u != 0 || o->sec[SEC_REL_TEXT].size % 8u != 0 ||
        o->sec[SEC_REL_DATA].size % 8u != 0) {
        return bad(o, "symbol or relocation table of a partial entry");
    }
    return 1;
}

/* Every name must end inside .strtab and every defined symbol must name one of the sections. */
static int read_symbols(Object *o)
{
    const Section *str = &o->sec[SEC_STRTAB];
    uint32_t i;

    if (str->size == 0 || o->file[str->offset + str->size - 1u] != '\0') {
        return bad(o, ".strtab does not end with NUL");
    }
    o->sym_count = o->sec[SEC_SYMTAB].size / 16u;
    o->syms = calloc(o->sym_count + 1u, sizeof *o->syms);
    o->resolved = calloc(o->sym_count + 1u, sizeof *o->resolved);
    if (o->syms == NULL || o->resolved == NULL) {
        return bad(o, "out of memory");
    }
    for (i = 0; i < o->sym_count; i++) {
        const uint8_t *s = o->file + o->sec[SEC_SYMTAB].offset + 16u * i;
        ElfSym *sym = &o->syms[i];

        if (get_u32(s) >= str->size) {
            return bad(o, "symbol name outside .strtab");
        }
        sym->name = (const char *)o->file + str->offset + get_u32(s);
        sym->value = get_u32(s + 4);
        sym->bind = s[12] >> 4;
        sym->type = s[12] & 15u;
        sym->shndx = get_u16(s + 14);
        if (sym->shndx >= SEC_TEXT && sym->shndx <= SEC_BSS && sym->value > o->sec[sym->shndx].size) {
            return bad(o, "symbol outside its section");
        }
        if (sym->bind != STB_LOCAL && strcmp(sym->name, "__cc_entry") == 0 &&
            (sym->shndx != SEC_TEXT || sym->type != STT_FUNC || sym->value != 0)) {
            return bad(o, "invalid program entry");
        }
        if (sym->shndx == SEC_TEXT && sym->type == STT_FUNC && !elf_text_start(&o->text, sym->value)) {
            return bad(o, "function symbol is not an instruction start");
        }
        if (sym->shndx != SHN_UNDEF && sym->shndx != SHN_ABS &&
            (sym->shndx < SEC_TEXT || sym->shndx > SEC_BSS)) {
            return bad(o, "symbol in an unexpected section");
        }
    }
    return 1;
}

static int read_text(Object *o)
{
    uint32_t map = elf_text_map_bytes(o->sec[SEC_TEXT].size);
    uint8_t *targets = malloc((size_t)map + 1u);
    int valid;

    o->text.bytes = o->file + o->sec[SEC_TEXT].offset;
    o->text.size = o->sec[SEC_TEXT].size;
    o->text.starts = malloc((size_t)map + 1u);
    valid = targets != NULL && o->text.starts != NULL && elf_text_scan(&o->text, targets);
    free(targets);
    return valid || bad(o, "invalid packed text or short branch destination");
}

static int valid_reloc(const Object *o, int section, uint32_t offset, uint32_t info)
{
    uint32_t index = info >> 8;
    uint32_t type = info & 0xffu;
    const ElfSym *sym;
    Op op;

    if (index == 0 || index >= o->sym_count || offset >= o->sec[section].size ||
        o->sec[section].size - offset < 4u) {
        return 0;
    }
    sym = &o->syms[index];
    if (sym->shndx == SHN_ABS) {
        return 0;
    }
    if (section == SEC_DATA) {
        return type == R_CONS32_32 && offset % 4u == 0;
    }
    if (type != R_CONS32_N32 || !elf_text_operand(&o->text, offset, &op)) {
        return 0;
    }
    if (elf_text_transfer(op)) {
        uint32_t addend = get_u32(o->text.bytes + offset);

        return addend % 2u == 0 &&
               (sym->shndx == SHN_UNDEF ||
                (sym->shndx == SEC_TEXT && elf_text_start(&o->text, sym->value + addend)));
    }
    return 1;
}

static int read_relocations(const Object *o, int rel, int section)
{
    uint32_t count = o->sec[rel].size / 8u;
    uint32_t previous = 0;
    uint32_t r;

    for (r = 0; r < count; r++) {
        const uint8_t *entry = o->file + o->sec[rel].offset + 8u * r;
        uint32_t offset = get_u32(entry);

        if ((r != 0 && offset <= previous) || !valid_reloc(o, section, offset, get_u32(entry + 4))) {
            return bad(o, "bad or unordered packed relocation");
        }
        previous = offset;
    }
    return 1;
}

int object_load(Object *o, const char *path)
{
    memset(o, 0, sizeof *o);
    o->path = path;
    return read_file(o) && check_header(o) && read_sections(o) && read_text(o) && read_symbols(o) &&
           read_relocations(o, SEC_REL_TEXT, SEC_TEXT) && read_relocations(o, SEC_REL_DATA, SEC_DATA);
}

void object_free(Object *o)
{
    free(o->text.starts);
    free(o->file);
    free(o->syms);
    free(o->resolved);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
