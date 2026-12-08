/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "hexdump_elf.h"

#include <stdlib.h>

#define ELF_SECTION_WORDS 10u

enum { SH_TYPE = 1, SH_FLAGS = 2, SH_ALIGN = 8 };

typedef struct ElfPage {
    int32_t width;
    int32_t page_rows;
    int32_t rows_left;
} ElfPage;

const char *const hexdump_section_names[ELF_SECTIONS] = {
    "-", ".text", ".data", ".bss", ".symtab", ".strtab", ".shstrtab", ".rel.text", ".rel.data",
};
const char *const hexdump_section_types[] = {
    "NULL", "PROGBITS", "SYMTAB", "STRTAB", "?", "?", "?", "?", "NOBITS", "REL",
};
const char *const hexdump_symbol_types[4] = {"NOTYPE", "OBJECT", "FUNC", "SECTION"};

#define section_names hexdump_section_names
#define section_types hexdump_section_types
#define symbol_types hexdump_symbol_types

static bool page_row(ElfPage *page)
{
    if (page->rows_left == 0) {
        int32_t key;

        Print("-- Space or Enter: more, Q: quit --");
        do {
            key = GetChar();
            if (key < 0 || key == 'q' || key == 'Q' || key == 3) {
                Print("\n");
                return false;
            }
        } while (key != ' ' && key != '\r' && key != '\n');
        Print("\n");
        page->rows_left = page->page_rows;
    }
    page->rows_left--;
    return true;
}

/* Continue a row with a symbol name, splitting long names so they stay inside the page. */
static bool page_name(ElfPage *page, int32_t column, const char *name)
{
    for (; *name != 0; name++) {
        uint8_t c = (uint8_t)*name;

        if (column >= page->width - 1) {
            cons32_putc('\n');
            if (!page_row(page)) {
                return false;
            }
            Print("    ");
            column = 4;
        }
        cons32_putc(c >= ' ' && c <= '~' ? c : '?');
        column++;
    }
    cons32_putc('\n');
    return true;
}

static bool show_sections(ElfPage *page, const ElfObject *object)
{
    const uint32_t *header = (const uint32_t *)(const void *)object->file;
    const uint32_t *table = (const uint32_t *)(const void *)(object->file + header[8]);
    uint32_t i;

    if (!page_row(page)) {
        return false;
    }
    Print("Sections      Type     File off     Bytes     Flags Align\n");
    for (i = 0; i < ELF_SECTIONS; i++) {
        const uint32_t *sh = table + i * ELF_SECTION_WORDS;

        if (!page_row(page)) {
            return false;
        }
        Print("%u %-11s %-8s %08x %9u %9x %5u\n", i, section_names[i], section_types[sh[SH_TYPE]],
              object->offset[i], object->length[i], sh[SH_FLAGS], sh[SH_ALIGN]);
    }
    return true;
}

const char *hexdump_symbol_section(const ElfSymbol *symbol)
{
    if (symbol->section == ELF_SHN_UNDEF) {
        return "UNDEF";
    }
    if (symbol->section == ELF_SHN_ABS) {
        return "ABS";
    }
    return section_names[symbol->section];
}

const char *hexdump_symbol_name(const ElfSymbol *symbol)
{
    return symbol->name[0] != 0 ? symbol->name : hexdump_symbol_section(symbol);
}

static bool show_symbols(ElfPage *page, const ElfObject *object)
{
    uint32_t i;

    if (!page_row(page)) {
        return false;
    }
    Print("Symbols (%u, first global %u)\n", object->symbol_count, object->first_global);
    if (!page_row(page)) {
        return false;
    }
    Print("Index Value    Bind   Type    Section Name\n");
    for (i = 0; i < object->symbol_count; i++) {
        ElfSymbol symbol;
        const char *bind;
        const char *type;
        int32_t column;

        if (!page_row(page)) {
            return false;
        }
        elf_symbol(object, i, &symbol);
        bind = symbol.bind == 0 ? "LOCAL" : (symbol.bind == ELF_STB_GLOBAL ? "GLOBAL" : "?");
        type = symbol.type < sizeof symbol_types / sizeof symbol_types[0] ?
            symbol_types[symbol.type] : "?";
        column = Print("%5u %08x %-6s %-7s %-7s ", i, symbol.value, bind, type,
                       hexdump_symbol_section(&symbol));
        if (!page_name(page, column, hexdump_symbol_name(&symbol))) {
            return false;
        }
    }
    return true;
}

uint32_t hexdump_relocation_addend(const uint8_t *field)
{
    return (uint32_t)field[0] | ((uint32_t)field[1] << 8) | ((uint32_t)field[2] << 16) |
           ((uint32_t)field[3] << 24);
}

static bool show_relocations(ElfPage *page, const ElfObject *object, uint32_t rel, uint32_t target)
{
    const uint32_t *records = elf_words(object, rel);
    const uint8_t *bytes = object->file + object->offset[target];
    uint32_t count = object->length[rel] / (ELF_REL_WORDS * 4u);
    uint32_t i;

    if (!page_row(page)) {
        return false;
    }
    Print("Relocations %s -> %s (%u)\n", section_names[rel], section_names[target], count);
    if (count != 0) {
        if (!page_row(page)) {
            return false;
        }
        Print("Offset   Type            Sym   Addend   Target\n");
    }
    for (i = 0; i < count; i++, records += ELF_REL_WORDS) {
        uint32_t index = records[1] >> 8;
        const char *type = rel == ELF_REL_TEXT ? "R_CONS32_N32" : "R_CONS32_32";
        ElfSymbol symbol;
        int32_t column;

        if (!page_row(page)) {
            return false;
        }
        elf_symbol(object, index, &symbol);
        column = Print("%08x %-15s %5u %08x ", records[0], type, index,
                       hexdump_relocation_addend(bytes + records[0]));
        if (!page_name(page, column, hexdump_symbol_name(&symbol))) {
            return false;
        }
    }
    return true;
}

static int32_t choose_operation(void)
{
    Print("1 Sections   2 Symbols   3 Relocations   4 All   Q Quit\n");
    Print("Operation [1-4, Q]: ");
    for (;;) {
        int32_t key = GetChar();
        if (key < 0 || key == 'q' || key == 'Q' || key == 3 || key == 27) {
            Print("\n");
            return 0;
        }
        if (key >= '1' && key <= '4') {
            Print("%c\n", key);
            return key - '0';
        }
    }
}

static void inspect(const ElfObject *object, int32_t operation)
{
    ElfPage page;
    int32_t height;

    ConSize(&page.width, &height);
    page.page_rows = height - 3;
    page.rows_left = page.page_rows;
    page_row(&page);
    Print("ELF32 little-endian CONS-32 relocatable object (ISA 6)\n");
    if ((operation == 1 || operation == 4) && !show_sections(&page, object)) {
        return;
    }
    if ((operation == 2 || operation == 4) && !show_symbols(&page, object)) {
        return;
    }
    if ((operation == 3 || operation == 4) && show_relocations(&page, object, ELF_REL_TEXT, ELF_TEXT)) {
        show_relocations(&page, object, ELF_REL_DATA, ELF_DATA);
    }
}

int32_t hexdump_read_elf(const char *path, ElfObject *object, uint32_t *version)
{
    KFileStat before, after;
    int32_t status = FileStat(path, &before);
    if (status != 0 || before.is_dir) {
        return status != 0 ? status : KERR_INVALID;
    }
    uint32_t size = before.size;
    uint32_t scratch_size = elf_scratch_bytes(size);
    uint8_t *image = malloc(size);
    uint8_t *scratch = malloc(scratch_size);
    int32_t result = KERR_NO_SPACE;

    if (image != NULL && scratch != NULL) {
        result = FileRead(path, image, size);
        if (result == (int32_t)size) {
            result = FileStat(path, &after);
            if (result == 0) {
                result = after.stamp == before.stamp && after.size == size && !after.is_dir ?
                    elf_inspect(image, size, object, scratch, scratch_size) : KERR_BUSY;
            }
        } else if (result >= 0) {
            result = KERR_BUSY;
        }
    }
    free(scratch);
    if (result != 0) {
        free(image);
    } else {
        *version = before.stamp;
    }
    return result;
}

int32_t HexdumpElf(const char *path)
{
    ElfObject object;
    uint32_t version;
    int32_t result = hexdump_read_elf(path, &object, &version);
    if (result == 0) {
        int32_t operation = choose_operation();
        if (operation != 0) {
            inspect(&object, operation);
        }
        free(object.file);
    } else if (result == KERR_NOT_PROGRAM) {
        Print("hexdump: '%s' is not a supported CONS-32 ELF object (use -r for raw bytes)\n", path);
    } else {
        Print("hexdump: cannot inspect '%s' (error %d)\n", path, result);
    }
    return result == 0 ? 0 : 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
