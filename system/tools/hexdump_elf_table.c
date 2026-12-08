/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "hexdump_elf.h"

#include <stdlib.h>
#include <string.h>

#define TABLE_PAGE 7u
#define TABLE_NAME_BYTES 88u
#define ELF_SECTION_WORDS 10u

static void table_name(const char *name, bool records)
{
    uint32_t length = (uint32_t)strlen(name);
    uint32_t count = length < TABLE_NAME_BYTES ? length : TABLE_NAME_BYTES;
    if (records) {
        Print("%u\t", (uint32_t)(count != length));
        for (uint32_t i = 0; i < count; i++) {
            Print("%02x", (uint32_t)(uint8_t)name[i]);
        }
    } else {
        for (uint32_t i = 0; i < count; i++) {
            uint8_t c = (uint8_t)name[i];
            cons32_putc(c >= ' ' && c <= '~' ? c : '?');
        }
        if (count != length) {
            Print("...");
        }
    }
    Print("\n");
}

static void section_row(const ElfObject *obj, uint32_t i, bool records)
{
    const uint32_t *header = (const uint32_t *)(const void *)obj->file;
    const uint32_t *table = (const uint32_t *)(const void *)(obj->file + header[8]);
    const uint32_t *sh = table + i * ELF_SECTION_WORDS;
    if (records) {
        Print("%u\t%s\t%s\t%u\t%u\t%u\t%u\n", i, hexdump_section_names[i], hexdump_section_types[sh[1]],
              obj->offset[i], obj->length[i], sh[2], sh[8]);
    } else {
        Print("%u %-11s %-8s off %08x  %u bytes  flags %x align %u\n", i, hexdump_section_names[i],
              hexdump_section_types[sh[1]], obj->offset[i], obj->length[i], sh[2], sh[8]);
    }
}

static void symbol_row(const ElfObject *obj, uint32_t i, bool records)
{
    ElfSymbol s;
    elf_symbol(obj, i, &s);
    uint32_t size = elf_words(obj, ELF_SYMTAB)[i * ELF_SYMBOL_WORDS + 2u];
    const char *type = s.type < 4u ? hexdump_symbol_types[s.type] : "?";
    const char *bind = s.bind == 0 ? "LOCAL" : (s.bind == ELF_STB_GLOBAL ? "GLOBAL" : "?");
    if (records) {
        Print("%u\t%u\t%u\t%s\t%s\t%s\t", i, s.value, size, bind, type, hexdump_symbol_section(&s));
    } else {
        Print("%u %08x  %u B  %s %s %s  ", i, s.value, size, bind, type, hexdump_symbol_section(&s));
    }
    table_name(hexdump_symbol_name(&s), records);
}

static uint32_t reloc_count(const ElfObject *obj, uint32_t rel)
{
    return obj->length[rel] / (4u * ELF_REL_WORDS);
}

static void relocation_row(const ElfObject *obj, uint32_t i, bool records)
{
    uint32_t text_count = reloc_count(obj, ELF_REL_TEXT);
    bool text = i < text_count;
    uint32_t section = text ? ELF_TEXT : ELF_DATA;
    uint32_t rel = text ? ELF_REL_TEXT : ELF_REL_DATA;
    uint32_t index = text ? i : i - text_count;
    const uint32_t *record = elf_words(obj, rel) + index * ELF_REL_WORDS;
    uint32_t sym = record[1] >> 8;
    uint32_t addend = hexdump_relocation_addend(obj->file + obj->offset[section] + record[0]);
    const char *type = text ? "R_CONS32_N32" : "R_CONS32_32";
    ElfSymbol s;
    elf_symbol(obj, sym, &s);
    if (records) {
        Print("%u\t%s\t%u\t%s\t%u\t%u\t", i, hexdump_section_names[section], record[0], type, sym, addend);
    } else {
        Print("%u %s+%08x  %s  sym %u  addend %08x  ", i, hexdump_section_names[section],
              record[0], type, sym, addend);
    }
    table_name(hexdump_symbol_name(&s), records);
}

int32_t HexdumpElfTable(const char *path, const char *view, uint32_t start, bool records)
{
    bool sections = strcmp(view, "sections") == 0;
    bool symbols = strcmp(view, "symbols") == 0;
    if (!sections && !symbols && strcmp(view, "relocations") != 0) {
        Print("hexdump: choose sections, symbols or relocations\n");
        return 1;
    }
    ElfObject obj;
    uint32_t version;
    int32_t status = hexdump_read_elf(path, &obj, &version);
    if (status != 0) {
        Print("hexdump: cannot inspect '%s' (error %d)\n", path, status);
        return 1;
    }
    uint32_t total = sections ? ELF_SECTIONS : obj.symbol_count;
    if (!sections && !symbols) {
        total = reloc_count(&obj, ELF_REL_TEXT) + reloc_count(&obj, ELF_REL_DATA);
    }
    uint32_t end = start < total && total - start > TABLE_PAGE ? start + TABLE_PAGE : total;
    if (records) {
        Print("ELF\t%s\t%u\t%u\t%u\n", view, version, total, end < total ? end : 0);
    } else {
        Print("ELF %s (%u), version %u\n", view, total, version);
    }
    for (uint32_t i = start; i < end; i++) {
        if (sections) {
            section_row(&obj, i, records);
        } else if (symbols) {
            symbol_row(&obj, i, records);
        } else {
            relocation_row(&obj, i, records);
        }
    }
    if (!records && end < total) {
        Print("Next index: %u\n", end);
    }
    free(obj.file);
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
