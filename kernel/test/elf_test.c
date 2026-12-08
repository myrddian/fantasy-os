/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

#include <string.h>

#include "../elf.h"
#include "../../compiler/elf_text.h"

/* elf_parse (kernel/elf.c) on NOLIBC's object from the system disk, read into a word-aligned
 * buffer, and on copies with one or two words damaged. NOLIBC links no C library, so it is small,
 * and its names are fewer than its section names. */

#define OBJECT_WORDS 512u

static uint32_t object[OBJECT_WORDS];
static uint32_t damaged[OBJECT_WORDS];
static uint8_t scratch[OBJECT_WORDS / 2u];

/* elf_parse of the object after the change of the word at byte offset at to value, and of
 * the word at at2 to value2 (at2 = at for one change). */
static int32_t parse_damaged2(uint32_t size, uint32_t at, uint32_t value, uint32_t at2,
                              uint32_t value2)
{
    ElfObject parsed;

    memcpy(damaged, object, size);
    damaged[at / 4u] = value;
    if (at2 != at) {
        damaged[at2 / 4u] = value2;
    }
    return elf_parse((uint8_t *)damaged, size, &parsed, scratch, sizeof scratch);
}

static int32_t parse_damaged(uint32_t size, uint32_t at, uint32_t value)
{
    return parse_damaged2(size, at, value, at, value);
}

/* .strtab moved onto .shstrtab, which ends in NUL and is longer, so its own checks pass and only
 * the overlap check gives -8. */
static int32_t parse_overlapped(uint32_t size, const ElfObject *parsed)
{
    uint32_t strtab = object[8] + ELF_STRTAB * 40u; /* e_shoff, then the section header */

    return parse_damaged2(size, strtab + 16u, parsed->offset[ELF_SHSTRTAB], strtab + 20u,
                          parsed->length[ELF_SHSTRTAB]);
}

/* Check that even a named text symbol at offset zero must be a global function entry. */
static bool rejects_non_function_entry(uint32_t bytes, const ElfObject *parsed)
{
    ElfSymbol symbol;
    uint32_t i;

    for (i = parsed->first_global; i < parsed->symbol_count; i++) {
        elf_symbol(parsed, i, &symbol);
        if (strcmp(symbol.name, "__cc_entry") == 0) {
            uint32_t at = parsed->offset[ELF_SYMTAB] + 16u * i + 12u;
            uint32_t info = object[at / 4u];

            return parse_damaged(bytes, at, info & ~0x0fu) == KERR_NOT_PROGRAM &&
                   parse_damaged(bytes, at, info & ~0xf0u) == KERR_NOT_PROGRAM;
        }
    }
    return false;
}

/* The entry calls an import. Its packed field needs an even, text-valued target. */
static bool rejects_bad_transfers(uint32_t bytes, const ElfObject *parsed)
{
    const uint8_t *file = (const uint8_t *)object;
    const uint32_t *rel = elf_words(parsed, ELF_REL_TEXT);
    uint32_t count = parsed->length[ELF_REL_TEXT] / 8u;
    uint32_t i;

    for (i = 0; i < count; i++, rel += 2) {
        ElfSymbol symbol;
        uint32_t field = parsed->offset[ELF_TEXT] + rel[0];

        elf_symbol(parsed, rel[1] >> 8, &symbol);
        if (file[field - 1u] == 0x10u && symbol.section == ELF_SHN_UNDEF) {
            uint32_t info = parsed->offset[ELF_REL_TEXT] + 8u * i + 4u;
            uint32_t bit = 1u << (8u * (field % 4u));
            uint32_t section = parsed->offset[ELF_SYMTAB] + 16u * (rel[1] >> 8) + 12u;
            uint32_t absolute_info = (object[section / 4u] & 0xffffu) | (ELF_SHN_ABS << 16);

            return parse_damaged(bytes, field & ~3u, object[field / 4u] | bit) == KERR_CORRUPT &&
                   parse_damaged(bytes, info, (ELF_DATA << 8) | 2u) == KERR_CORRUPT &&
                   parse_damaged(bytes, section, absolute_info) == KERR_CORRUPT;
        }
    }
    return false;
}

/* elf_parse of the object with the two bytes at text offset at set to first and second. */
static int32_t parse_halfword(uint32_t size, const ElfObject *parsed, uint32_t at, uint8_t first,
                              uint8_t second)
{
    ElfObject reparsed;
    uint8_t *text = (uint8_t *)damaged + parsed->offset[ELF_TEXT];

    memcpy(damaged, object, size);
    text[at] = first;
    text[at + 1u] = second;
    return elf_parse((uint8_t *)damaged, size, &reparsed, scratch, sizeof scratch);
}

/* Damage to .text itself, refused by the scan as cons32cc compiles it (compiler/elf_text.c): an
 * illegal opcode, FE FE, a short branch into the operand of a long instruction that follows a
 * short one, and the last instruction, a short one, made the prefix of a truncated long one. */
static bool rejects_bad_text(uint32_t size, const ElfObject *parsed)
{
    ElfText text = {(const uint8_t *)object + parsed->offset[ELF_TEXT], parsed->length[ELF_TEXT],
                    NULL};
    ElfInstruction ins;
    uint32_t pc = 0;
    uint32_t last = 0;
    uint32_t short_before_long = 0;

    while (pc < text.size && elf_text_decode(&text, pc, &ins)) {
        if (ins.size == 6u && short_before_long == 0 && pc >= 2u && last == pc - 2u) {
            short_before_long = pc;
        }
        last = pc;
        pc += ins.size;
    }
    return pc == text.size && short_before_long != 0 && text.size - last == 2u &&
           parse_halfword(size, parsed, 0, 0x44u, 0) == KERR_CORRUPT &&
           parse_halfword(size, parsed, 0, 0xFEu, 0xFEu) == KERR_CORRUPT &&
           parse_halfword(size, parsed, short_before_long - 2u, OP_JMP, 1) == KERR_CORRUPT &&
           parse_halfword(size, parsed, last, 0xFEu, OP_LIT) == KERR_CORRUPT;
}

/* elf_parse refuses what breaks elf-v1.md: -9 for no CONS-32 object, -8 for a corrupt one. */
bool test_elf_parse_checks(void)
{
    ElfObject parsed;
    int32_t size = FileRead("/BIN/TST/NOLIBC", (uint8_t *)object, sizeof object);
    uint32_t rel;
    uint32_t symtab;

    CHECK(size > 0 && (uint32_t)size <= sizeof object);
    CHECK(elf_parse((uint8_t *)object, (uint32_t)size, &parsed, scratch, sizeof scratch) == 0);
    rel = parsed.offset[ELF_REL_TEXT];
    symtab = parsed.offset[ELF_SYMTAB];
    CHECK(parsed.length[ELF_REL_TEXT] > 0);
    CHECK(rejects_non_function_entry((uint32_t)size, &parsed));
    CHECK(rejects_bad_transfers((uint32_t)size, &parsed));
    CHECK(rejects_bad_text((uint32_t)size, &parsed));
    CHECK(parse_damaged((uint32_t)size, 16, 0xC0330001u) == KERR_NOT_PROGRAM);
    CHECK(parse_damaged((uint32_t)size, 36, 0) == KERR_NOT_PROGRAM);
    CHECK(parse_damaged((uint32_t)size, 48, 0x0006000Au) == KERR_CORRUPT);
    CHECK(parse_damaged((uint32_t)size, rel, parsed.length[ELF_TEXT]) == KERR_CORRUPT);
    CHECK(parse_damaged((uint32_t)size, rel + 4u, (object[rel / 4u + 1u] & ~0xffu) | 1u) == KERR_CORRUPT);
    CHECK(parse_damaged((uint32_t)size, rel, object[rel / 4u] - 2u) == KERR_CORRUPT);
    CHECK(parse_damaged((uint32_t)size, rel, object[rel / 4u] + 2u) == KERR_CORRUPT); /* mid-operand */
    CHECK(parse_damaged((uint32_t)size, symtab + 16u, parsed.length[ELF_STRTAB]) == KERR_CORRUPT);
    CHECK(parsed.length[ELF_SHSTRTAB] > parsed.length[ELF_STRTAB]);
    CHECK(parse_overlapped((uint32_t)size, &parsed) == KERR_CORRUPT);
    CHECK(elf_parse((uint8_t *)object, 51, &parsed, scratch, sizeof scratch) == KERR_NOT_PROGRAM);
    return elf_parse((uint8_t *)object, (uint32_t)size - 4u, &parsed, scratch, sizeof scratch) == KERR_CORRUPT;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
