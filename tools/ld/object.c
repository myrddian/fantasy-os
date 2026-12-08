/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ld.h"

#include "sys.h"

#include <stdlib.h>
#include <string.h>

/* Reads an input object and checks it against spec/abi/elf-v1.md: the header, the section list,
 * the symbols and the relocations, so that every table, name and relocated word that ld uses
 * lies inside the file. */

uint32_t ld_u16(const char *p)
{
    const unsigned char *u = (const unsigned char *)p;

    return (uint32_t)u[0] | ((uint32_t)u[1] << 8);
}

uint32_t ld_u32(const char *p)
{
    return ld_u16(p) | (ld_u16(p + 2) << 16);
}

static int bad(Link *l, const Object *o, const char *what)
{
    ld_error(l, o->path, ": ", what, NULL);
    return 0;
}

static int check_header(Link *l, const Object *o)
{
    static const char ident[7] = { 0x7F, 'E', 'L', 'F', 1, 1, 1 };
    const char *h = o->file;
    uint32_t shoff;

    if (o->size < EHDR_SIZE || memcmp(h, ident, sizeof ident) != 0) {
        return bad(l, o, "not an ELF32 little-endian object");
    }
    if (ld_u16(h + 16) != 1u || ld_u16(h + 18) != E_MACHINE_CONS32 || ld_u32(h + 20) != 1u) {
        return bad(l, o, "not an ET_REL object for e_machine 0xC032");
    }
    if (ld_u32(h + 36) != E_FLAGS_CONS32) {
        return bad(l, o, "expected packed native ELF v2");
    }
    if (ld_u16(h + 46) != SHDR_SIZE || ld_u16(h + 48) != SEC_COUNT ||
        ld_u16(h + 50) != SEC_SHSTRTAB) {
        return bad(l, o, "unexpected section header table");
    }
    shoff = ld_u32(h + 32);
    if (shoff % 4u != 0 || shoff > o->size || o->size - shoff < SHDR_SIZE * SEC_COUNT) {
        return bad(l, o, "section headers outside the file");
    }
    return 1;
}

static int inside(const Object *o, uint32_t offset, uint32_t size)
{
    return offset <= o->size && o->size - offset >= size;
}

static int overlap(uint32_t a, uint32_t n, uint32_t b, uint32_t m)
{
    return n != 0 && m != 0 && (a <= b ? b - a < n : a - b < m);
}

static int disjoint(const Object *o, uint32_t headers)
{
    int i;
    int j;

    if (overlap(0, EHDR_SIZE, headers, SHDR_SIZE * SEC_COUNT)) {
        return 0;
    }
    for (i = 1; i < SEC_COUNT; i++) {
        if (i == SEC_BSS) {
            continue;
        }
        if (overlap(o->off[i], o->len[i], 0, EHDR_SIZE) ||
            overlap(o->off[i], o->len[i], headers, SHDR_SIZE * SEC_COUNT)) {
            return 0;
        }
        for (j = 1; j < i; j++) {
            if (j != SEC_BSS && overlap(o->off[i], o->len[i], o->off[j], o->len[j])) {
                return 0;
            }
        }
    }
    return 1;
}

/* Each section's type, extent and name, and the sizes of its entries. */
static int read_sections(Link *l, Object *o)
{
    uint32_t headers = ld_u32(o->file + 32);
    const char *shdrs = o->file + headers;
    int k;

    for (k = 0; k < SEC_COUNT; k++) {
        o->off[k] = ld_u32(shdrs + SHDR_SIZE * k + 16);
        o->len[k] = ld_u32(shdrs + SHDR_SIZE * k + 20);
        if (ld_u32(shdrs + SHDR_SIZE * k + 4) != elf_sec_types[k]) {
            return bad(l, o, "unexpected section type");
        }
        if (k != SEC_BSS && (o->off[k] % 4u != 0 || !inside(o, o->off[k], o->len[k]))) {
            return bad(l, o, "misaligned section or section outside the file");
        }
        if (k >= SEC_TEXT && k <= SEC_BSS &&
            ld_u32(shdrs + SHDR_SIZE * k + 32) != (k == SEC_TEXT ? 2u : 4u)) {
            return bad(l, o, "invalid section alignment");
        }
    }
    if (!disjoint(o, headers)) {
        return bad(l, o, "overlapping sections or headers");
    }
    for (k = 1; k < SEC_COUNT; k++) {
        uint32_t name = ld_u32(shdrs + SHDR_SIZE * k);
        uint32_t length = (uint32_t)strlen(elf_sec_names[k]);

        if (name >= o->len[SEC_SHSTRTAB] || o->len[SEC_SHSTRTAB] - name <= length ||
            memcmp(o->file + o->off[SEC_SHSTRTAB] + name, elf_sec_names[k], length + 1u) != 0) {
            return bad(l, o, "unexpected section list");
        }
    }
    if (o->len[SEC_TEXT] % 2u != 0 || o->len[SEC_DATA] % 4u != 0 || o->len[SEC_BSS] % 4u != 0 ||
        o->len[SEC_SYMTAB] % SYM_SIZE != 0 || o->len[SEC_REL_TEXT] % REL_SIZE != 0 ||
        o->len[SEC_REL_DATA] % REL_SIZE != 0) {
        return bad(l, o, "a section of a partial word or entry");
    }
    o->sym_count = o->len[SEC_SYMTAB] / SYM_SIZE;
    o->first_global = ld_u32(shdrs + SHDR_SIZE * SEC_SYMTAB + 28);
    return 1;
}

/* A symbol before sh_info is local and one from it on is global. A defined symbol lies in its
 * section, only a global with a name can be undefined and only a local can be absolute. */
static int check_symbol(Link *l, const Object *o, uint32_t i, const Sym *sym)
{
    if (sym->bind != (i < o->first_global ? STB_LOCAL : STB_GLOBAL)) {
        return bad(l, o, "a local symbol among the globals or a global among the locals");
    }
    if (sym->shndx >= SEC_TEXT && sym->shndx <= SEC_BSS) {
        if (sym->value > o->len[sym->shndx]) {
            return bad(l, o, "symbol outside its section");
        }
        if (sym->shndx == SEC_TEXT && sym->type == STT_FUNC && !elf_text_start(&o->text, sym->value)) {
            return bad(l, o, "function symbol is not an instruction start");
        }
        return 1;
    }
    if (sym->shndx == SHN_UNDEF && sym->bind == STB_LOCAL) {
        return bad(l, o, "an undefined local symbol");
    }
    if (sym->shndx == SHN_UNDEF) {
        return sym->name[0] != '\0' || bad(l, o, "an undefined symbol without a name");
    }
    if (sym->shndx == SHN_ABS && sym->bind == STB_GLOBAL) {
        return bad(l, o, "an absolute global symbol");
    }
    return sym->shndx == SHN_ABS || bad(l, o, "symbol in an unexpected section");
}

/* Every name must end inside .strtab, and every symbol after the null symbol must pass
 * check_symbol. */
static int read_symbols(Link *l, Object *o)
{
    uint32_t strings = o->len[SEC_STRTAB];
    uint32_t i;

    if (strings == 0 || o->file[o->off[SEC_STRTAB] + strings - 1u] != '\0') {
        return bad(l, o, ".strtab does not end with NUL");
    }
    if (o->sym_count < 1u || o->first_global < 1u || o->first_global > o->sym_count) {
        return bad(l, o, "unexpected .symtab sh_info");
    }
    o->syms = ld_alloc(o->sym_count, sizeof *o->syms);
    o->import = ld_alloc(o->sym_count, sizeof *o->import);
    for (i = 0; i < o->sym_count; i++) {
        const char *s = o->file + o->off[SEC_SYMTAB] + SYM_SIZE * i;
        Sym *sym = &o->syms[i];

        if (ld_u32(s) >= strings) {
            return bad(l, o, "symbol name outside .strtab");
        }
        sym->name = o->file + o->off[SEC_STRTAB] + ld_u32(s);
        sym->value = ld_u32(s + 4);
        sym->bind = ((uint32_t)(unsigned char)s[12]) >> 4;
        sym->type = ((uint32_t)(unsigned char)s[12]) & 0xFu;
        sym->shndx = ld_u16(s + 14);
        if (i > 0 && !check_symbol(l, o, i, sym)) {
            return 0;
        }
    }
    return 1;
}

static int read_text(Link *l, Object *o)
{
    uint8_t *targets;
    uint32_t map = elf_text_map_bytes(o->len[SEC_TEXT]);
    int valid;

    o->text.bytes = (const uint8_t *)o->file + o->off[SEC_TEXT];
    o->text.size = o->len[SEC_TEXT];
    o->text.starts = ld_alloc((size_t)map + 1u, 1);
    targets = ld_alloc((size_t)map + 1u, 1);
    valid = elf_text_scan(&o->text, targets);
    free(targets);
    return valid || bad(l, o, "invalid packed text or short branch destination");
}

static int valid_relocation(const Object *o, int target, uint32_t offset, uint32_t info)
{
    uint32_t index = info >> 8;
    uint32_t type = info & 0xffu;
    const Sym *symbol;
    Op op;

    if (index == 0 || index >= o->sym_count || offset >= o->len[target] ||
        o->len[target] - offset < 4u) {
        return 0;
    }
    symbol = &o->syms[index];
    if (symbol->shndx == SHN_ABS) {
        return 0;
    }
    if (target == SEC_DATA) {
        return type == R_CONS32_32 && offset % 4u == 0;
    }
    if (type != R_CONS32_N32 || !elf_text_operand(&o->text, offset, &op)) {
        return 0;
    }
    if (elf_text_transfer(op)) {
        uint32_t addend = ld_u32((const char *)o->text.bytes + offset);

        return addend % 2u == 0 &&
               (symbol->shndx == SHN_UNDEF ||
                (symbol->shndx == SEC_TEXT && elf_text_start(&o->text, symbol->value + addend)));
    }
    return 1;
}

static int read_relocations(Link *l, const Object *o, int rel, int target)
{
    uint32_t count = o->len[rel] / REL_SIZE;
    uint32_t previous = 0;
    uint32_t r;

    for (r = 0; r < count; r++) {
        const char *entry = o->file + o->off[rel] + REL_SIZE * r;
        uint32_t offset = ld_u32(entry);

        if ((r != 0 && offset <= previous) || !valid_relocation(o, target, offset, ld_u32(entry + 4))) {
            return bad(l, o, "bad or unordered packed relocation");
        }
        previous = offset;
    }
    return 1;
}

int object_load(Link *l, Object *o, const char *path)
{
    unsigned int stamp;

    memset(o, 0, sizeof *o);
    o->path = path;
    o->file = sys_read_file(path, &o->size);
    /* A file that exists but could not be read in whole most likely did not fit in the heap. */
    if (o->file == NULL && sys_stamp(path, &stamp) == 0) {
        return bad(l, o, "out of memory");
    }
    if (o->file == NULL) {
        return bad(l, o, "cannot read");
    }
    return check_header(l, o) && read_sections(l, o) && read_text(l, o) && read_symbols(l, o) &&
           read_relocations(l, o, SEC_REL_TEXT, SEC_TEXT) &&
           read_relocations(l, o, SEC_REL_DATA, SEC_DATA);
}

void object_free(Object *o)
{
    free(o->text.starts);
    free(o->file);
    free(o->syms);
    free(o->import);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
