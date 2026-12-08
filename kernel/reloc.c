/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "reloc.h"

#include <string.h>

static uint32_t align_text(const ElfObject *object)
{
    return (object->length[ELF_TEXT] + 3u) & ~3u;
}

/* Size of the placed image with a word-aligned data section. Zero means overflow. */
uint32_t reloc_image_size(const ElfObject *object)
{
    uint32_t end;
    uint32_t data = object->length[ELF_DATA];
    uint32_t bss = object->length[ELF_BSS];

    if (object->length[ELF_TEXT] > UINT32_MAX - 3u || data > UINT32_MAX - align_text(object)) {
        return 0;
    }
    end = align_text(object) + data;
    return bss > UINT32_MAX - end ? 0 : end + bss;
}

/* Section addresses, after the caller has reserved reloc_image_size bytes. */
uint32_t reloc_section_base(const ElfObject *object, uint32_t block, uint32_t section)
{
    uint32_t base = block;

    if (section > ELF_TEXT) {
        base += align_text(object);
    }
    if (section > ELF_DATA) {
        base += object->length[ELF_DATA];
    }
    return base;
}

/* Copies .text and .data from the file into the block and clears .bss. */
void reloc_place(const ElfObject *object, uint32_t block)
{
    uint32_t data = reloc_section_base(object, block, ELF_DATA);
    uint32_t bss = reloc_section_base(object, block, ELF_BSS);
    uint32_t text_bytes = object->length[ELF_TEXT];

    memcpy((void *)block, object->file + object->offset[ELF_TEXT], text_bytes);
    if ((text_bytes & 2u) != 0) {
        memset((void *)(block + text_bytes), 0xff, 2u);
    }
    memcpy((void *)data, object->file + object->offset[ELF_DATA], object->length[ELF_DATA]);
    memset((void *)bss, 0, object->length[ELF_BSS]);
}

/* Gives every symbol its final address, kept in place of its st_value: a defined one its
 * section's base plus its value, an absolute one its value and an undefined one what resolve
 * gives its name. Returns NULL, or the first undefined name that resolve does not know. */
const char *reloc_resolve(const ElfObject *object, uint32_t block, RelocResolve resolve, void *ctx)
{
    ElfSymbol symbol;
    uint32_t address;
    uint32_t i;

    for (i = 1; i < object->symbol_count; i++) {
        elf_symbol(object, i, &symbol);
        if (symbol.section == ELF_SHN_ABS) {
            continue;
        }
        if (symbol.section != ELF_SHN_UNDEF) {
            address = reloc_section_base(object, block, symbol.section) + symbol.value;
        } else if ((address = resolve(symbol.name, ctx)) == 0) {
            return symbol.name;
        }
        elf_set_value(object, i, address);
    }
    return NULL;
}

/* A text operand can cross an aligned bus word. The image is still private while it is patched. */
static void relocate_operand(uint8_t *field, uint32_t symbol)
{
    uint32_t addend = (uint32_t)field[0] | ((uint32_t)field[1] << 8) |
                      ((uint32_t)field[2] << 16) | ((uint32_t)field[3] << 24);
    uint32_t value = symbol + addend;

    field[0] = (uint8_t)value;
    field[1] = (uint8_t)(value >> 8);
    field[2] = (uint8_t)(value >> 16);
    field[3] = (uint8_t)(value >> 24);
}

/* Adds S, the symbol's final address, to the in-place little-endian addend. */
static void relocate(const ElfObject *object, uint32_t block, uint32_t rel, uint32_t section)
{
    const uint32_t *r = elf_words(object, rel);
    const uint32_t *symbols = elf_words(object, ELF_SYMTAB);
    uint32_t base = reloc_section_base(object, block, section);
    uint32_t count = object->length[rel] / (ELF_REL_WORDS * 4u);
    uint32_t i;

    for (i = 0; i < count; i++, r += ELF_REL_WORDS) {
        uint32_t symbol = symbols[(r[1] >> 8) * ELF_SYMBOL_WORDS + 1u];
        uint32_t address = base + r[0];

        if (section == ELF_TEXT) {
            relocate_operand((uint8_t *)address, symbol);
        } else {
            *(uint32_t *)address += symbol;
        }
    }
}

/* Applies the relocations of .text and .data, once reloc_resolve has succeeded. */
void reloc_apply(const ElfObject *object, uint32_t block)
{
    relocate(object, block, ELF_REL_TEXT, ELF_TEXT);
    relocate(object, block, ELF_REL_DATA, ELF_DATA);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
