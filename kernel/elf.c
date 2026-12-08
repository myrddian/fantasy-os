/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "elf.h"

#include "../compiler/elf_text.h"

#include <string.h>

/* Checks an object against spec/abi/packed-native-v6.md#elf-objects-v2 before load.c uses it. A
 * file that is not an ELF32 ET_REL object for e_machine C032, or is a library object without
 * __cc_entry at offset 0 of .text, is not a program (-9). An object whose headers, tables, names,
 * symbols or relocations break the spec, or whose header, section header table and sections
 * overlap in the file, is corrupt (-8). An accepted object's every table, name and relocated
 * word lies inside the file or its section, so linking it cannot stray.
 *
 * The file is word aligned, as the system heap gives it, and the spec starts every section and
 * the section header table at a multiple of 4, which is checked, so the tables are read as
 * little-endian words. */

#define HEADER_BYTES 52u
#define SECTION_HEADER_WORDS 10u
#define TYPE_AND_MACHINE 0xC0320001u /* e_type 1 (ET_REL), e_machine C032 */
#define SHENTSIZE_AND_PHNUM 0x00280000u
#define SHNUM_AND_SHSTRNDX 0x00060009u
#define ELF_FLAGS_V6 6u
#define R_CONS32_32 1u
#define R_CONS32_N32 2u

enum { SH_NAME, SH_TYPE, SH_FLAGS, SH_ADDR, SH_OFFSET, SH_SIZE, SH_LINK, SH_INFO, SH_ALIGN };

static const char *const section_names[ELF_SECTIONS] = {
    "", ".text", ".data", ".bss", ".symtab", ".strtab", ".shstrtab", ".rel.text", ".rel.data",
};
static const uint32_t section_types[ELF_SECTIONS] = { 0, 1, 1, 8, 2, 3, 3, 9, 9 };
static const uint32_t section_align[ELF_SECTIONS] = { 0, 2, 4, 4, 4, 1, 1, 4, 4 };
static const uint8_t ident[7] = { 0x7F, 'E', 'L', 'F', 1, 1, 1 };

static const uint32_t *words_at(const uint8_t *file, uint32_t offset)
{
    return (const uint32_t *)(const void *)(file + offset);
}

/* The header and the section header table's place: -9 for a file that is no CONS-32 object. */
static int32_t check_header(const uint8_t *file, uint32_t size, uint32_t *shoff)
{
    const uint32_t *h = words_at(file, 0);

    if (size < HEADER_BYTES || memcmp(file, ident, sizeof ident) != 0 || h[4] != TYPE_AND_MACHINE ||
        h[5] != 1u || h[9] != ELF_FLAGS_V6) {
        return KERR_NOT_PROGRAM;
    }
    *shoff = h[8];
    if (h[11] != SHENTSIZE_AND_PHNUM || h[12] != SHNUM_AND_SHSTRNDX || *shoff % 4u != 0 ||
        *shoff > size || size - *shoff < ELF_SECTIONS * SECTION_HEADER_WORDS * 4u) {
        return KERR_CORRUPT;
    }
    return 0;
}

/* Whether the NUL-terminated string at offset of table is want. */
static bool names(const ElfObject *object, uint32_t table, uint32_t offset, const char *want)
{
    uint32_t length = (uint32_t)strlen(want);

    return offset < object->length[table] && object->length[table] - offset > length &&
           memcmp(object->file + object->offset[table] + offset, want, length + 1u) == 0;
}

/* Each section's type, extent and name, and the sizes of its entries. */
static int32_t check_sections(ElfObject *object, uint32_t size, uint32_t shoff)
{
    const uint32_t *headers = words_at(object->file, shoff);
    uint32_t k;

    for (k = 0; k < ELF_SECTIONS; k++) {
        const uint32_t *sh = headers + k * SECTION_HEADER_WORDS;

        object->offset[k] = sh[SH_OFFSET];
        object->length[k] = sh[SH_SIZE];
        if (sh[SH_TYPE] != section_types[k] || sh[SH_ALIGN] != section_align[k]) {
            return KERR_CORRUPT;
        }
        if (k == ELF_NULL || k == ELF_BSS) {
            continue;
        }
        if (object->offset[k] % 4u != 0 || object->offset[k] > size ||
            size - object->offset[k] < object->length[k]) {
            return KERR_CORRUPT;
        }
    }
    for (k = 1; k < ELF_SECTIONS; k++) {
        uint32_t name = headers[k * SECTION_HEADER_WORDS + SH_NAME];

        if (!names(object, ELF_SHSTRTAB, name, section_names[k])) {
            return KERR_CORRUPT;
        }
    }
    object->symbol_count = object->length[ELF_SYMTAB] / (ELF_SYMBOL_WORDS * 4u);
    object->first_global = headers[ELF_SYMTAB * SECTION_HEADER_WORDS + SH_INFO];
    if (object->length[ELF_TEXT] % 2u != 0 || object->length[ELF_DATA] % 4u != 0 ||
        object->length[ELF_BSS] % 4u != 0 ||
        object->length[ELF_SYMTAB] % (ELF_SYMBOL_WORDS * 4u) != 0 ||
        object->length[ELF_REL_TEXT] % (ELF_REL_WORDS * 4u) != 0 ||
        object->length[ELF_REL_DATA] % (ELF_REL_WORDS * 4u) != 0 ||
        object->first_global > object->symbol_count) {
        return KERR_CORRUPT;
    }
    return 0;
}

/* The header, the section header table and the file extents of every section but .bss must be
 * disjoint, so writing the final addresses into .symtab (elf_set_value) cannot change a checked
 * name, relocation or table. Empty extents overlap nothing. The slots of the null section and
 * .bss, which have no file extent, hold the header and the section header table. */
static int32_t check_disjoint(const ElfObject *object, uint32_t shoff)
{
    uint32_t start[ELF_SECTIONS];
    uint32_t end[ELF_SECTIONS];
    uint32_t i;
    uint32_t j;

    start[ELF_NULL] = 0;
    end[ELF_NULL] = HEADER_BYTES;
    start[ELF_BSS] = shoff;
    end[ELF_BSS] = shoff + ELF_SECTIONS * SECTION_HEADER_WORDS * 4u;
    for (i = 1; i < ELF_SECTIONS; i++) {
        if (i != ELF_BSS) {
            start[i] = object->offset[i];
            end[i] = object->offset[i] + object->length[i];
        }
    }
    for (i = 0; i < ELF_SECTIONS; i++) {
        for (j = i + 1; j < ELF_SECTIONS; j++) {
            if (start[i] < end[i] && start[j] < end[j] && start[i] < end[j] && start[j] < end[i]) {
                return KERR_CORRUPT;
            }
        }
    }
    return 0;
}

/* Every name ends inside .strtab, and every defined symbol lies in its section. */
static int32_t check_symbols(const ElfObject *object, const ElfText *text)
{
    uint32_t strings = object->length[ELF_STRTAB];
    uint32_t i;

    if (strings == 0 || object->file[object->offset[ELF_STRTAB] + strings - 1u] != 0) {
        return KERR_CORRUPT;
    }
    for (i = 0; i < object->symbol_count; i++) {
        const uint32_t *s = elf_words(object, ELF_SYMTAB) + i * ELF_SYMBOL_WORDS;
        uint32_t section = s[3] >> 16;

        if (s[0] >= strings) {
            return KERR_CORRUPT;
        }
        if (section == ELF_TEXT) {
            bool end_marker = (s[3] & 0xfu) != ELF_STT_FUNC && s[1] == text->size;

            if (end_marker || elf_text_start(text, s[1])) {
                continue;
            }
        } else if (section >= ELF_DATA && section <= ELF_BSS && s[1] <= object->length[section]) {
            continue;
        }
        if (section != ELF_SHN_UNDEF && section != ELF_SHN_ABS) {
            return KERR_CORRUPT;
        }
    }
    return 0;
}

/* A relocated transfer resolves to an even import address or a known text start. */
static bool text_relocation(const ElfText *text, uint32_t offset, const uint32_t *symbol)
{
    uint32_t section = symbol[3] >> 16;
    ElfInstruction ins;

    if (!elf_text_long(text, offset, &ins)) {
        return false;
    }
    if (!elf_text_transfer(ins.op)) {
        return true;
    }
    return ins.operand % 2u == 0 &&
           (section == ELF_SHN_UNDEF ||
            (section == ELF_TEXT && elf_text_start(text, symbol[1] + ins.operand)));
}

static int32_t check_relocations(const ElfObject *object, const ElfText *text, uint32_t rel)
{
    const uint32_t *r = elf_words(object, rel);
    const uint32_t *symbols = elf_words(object, ELF_SYMTAB);
    uint32_t count = object->length[rel] / (ELF_REL_WORDS * 4u);
    uint32_t previous = 0;
    uint32_t i;
    bool in_text = rel == ELF_REL_TEXT;
    uint32_t type = in_text ? R_CONS32_N32 : R_CONS32_32;
    uint32_t length = object->length[in_text ? ELF_TEXT : ELF_DATA];

    for (i = 0; i < count; i++, r += ELF_REL_WORDS) {
        uint32_t offset = r[0];
        uint32_t info = r[1];
        uint32_t index = info >> 8;
        const uint32_t *symbol;

        if ((info & 0xffu) != type || index == 0 || index >= object->symbol_count ||
            offset > length || length - offset < 4u || (i != 0 && offset <= previous)) {
            return KERR_CORRUPT;
        }
        symbol = symbols + index * ELF_SYMBOL_WORDS;
        if ((symbol[3] >> 16) == ELF_SHN_ABS ||
            (in_text ? !text_relocation(text, offset, symbol) : offset % 4u != 0)) {
            return KERR_CORRUPT;
        }
        previous = offset;
    }
    return 0;
}

/* Only a function already validated as an instruction start can be the program entry. */
static bool is_program(const ElfObject *object)
{
    ElfSymbol symbol;
    uint32_t i;

    for (i = object->first_global; i < object->symbol_count; i++) {
        elf_symbol(object, i, &symbol);
        if (strcmp(symbol.name, "__cc_entry") == 0) {
            return symbol.bind == ELF_STB_GLOBAL && symbol.type == ELF_STT_FUNC &&
                   symbol.section == ELF_TEXT && symbol.value == 0;
        }
    }
    return false;
}

/* A bit per text halfword for opcode boundaries, and another for short transfer targets. */
uint32_t elf_scratch_bytes(uint32_t file_size)
{
    return 2u * elf_text_map_bytes(file_size);
}

static int32_t check_text_and_links(const ElfObject *object, uint8_t *scratch, uint32_t scratch_size)
{
    uint32_t length = object->length[ELF_TEXT];
    uint32_t map_size = elf_text_map_bytes(length);
    ElfText text = {object->file + object->offset[ELF_TEXT], length, scratch};
    int32_t result;

    if (scratch_size < 2u * map_size || scratch == NULL) {
        return KERR_NO_SPACE;
    }
    if (!elf_text_scan(&text, scratch + map_size)) {
        return KERR_CORRUPT;
    }
    result = check_symbols(object, &text);
    if (result == 0) {
        result = check_relocations(object, &text, ELF_REL_TEXT);
    }
    if (result == 0) {
        result = check_relocations(object, &text, ELF_REL_DATA);
    }
    return result;
}

/* Validates an inspectable object, including library objects. The temporary maps do not
 * survive the parse. The loader also requires an executable entry. */
int32_t elf_inspect(uint8_t *file, uint32_t size, ElfObject *object, uint8_t *scratch,
                  uint32_t scratch_size)
{
    uint32_t shoff;
    int32_t result = check_header(file, size, &shoff);

    memset(object, 0, sizeof *object);
    object->file = file;
    if (result == 0) {
        result = check_sections(object, size, shoff);
    }
    if (result == 0) {
        result = check_disjoint(object, shoff);
    }
    if (result == 0) {
        result = check_text_and_links(object, scratch, scratch_size);
    }
    return result;
}

int32_t elf_parse(uint8_t *file, uint32_t size, ElfObject *object, uint8_t *scratch,
                  uint32_t scratch_size)
{
    int32_t result = elf_inspect(file, size, object, scratch, scratch_size);

    return result == 0 && !is_program(object) ? KERR_NOT_PROGRAM : result;
}

/* The words of a section that elf_parse accepted. */
const uint32_t *elf_words(const ElfObject *object, uint32_t section)
{
    return words_at(object->file, object->offset[section]);
}

void elf_symbol(const ElfObject *object, uint32_t index, ElfSymbol *out)
{
    const uint32_t *s = elf_words(object, ELF_SYMTAB) + index * ELF_SYMBOL_WORDS;

    out->name = (const char *)object->file + object->offset[ELF_STRTAB] + s[0];
    out->value = s[1];
    out->bind = (s[3] >> 4) & 0xFu;
    out->type = s[3] & 0xFu;
    out->section = s[3] >> 16;
}

/* Overwrites a symbol's st_value in the file, so load.c keeps each final address in place. */
void elf_set_value(const ElfObject *object, uint32_t index, uint32_t value)
{
    uint32_t *s = (uint32_t *)(void *)(object->file + object->offset[ELF_SYMTAB]);

    s[index * ELF_SYMBOL_WORDS + 1u] = value;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
