/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

/* check_relocations (kernel/elf.c) reduced to its own loop, as reloc-today.s32, with the same
 * stub text_relocation, for cons32cc to compile. COUNT valid entries: offset 4k, info 0x109.
 * Built with COUNT 20 and 220. */
#include <stdbool.h>
#include <stdint.h>

#define ELF_REL_TEXT 4u
#define ELF_REL_WORDS 2u
#define ELF_SYMBOL_WORDS 4u
#define ELF_SHN_ABS 0xfff1u
#define R_CONS32_32 1u
#define R_CONS32_N32 9u
#define ELF_TEXT 1u
#define ELF_DATA 2u

typedef struct Object {
    uint32_t length[8];
    uint32_t symbol_count;
} Object;

static Object object;
static uint32_t entries[2 * 220];
static uint32_t symbols[8];

static bool text_relocation(const void *text, uint32_t offset, const uint32_t *symbol)
{
    return offset != 0xffffffffu && symbol != 0;
}

static int32_t check(const Object *object, const uint32_t *r, const uint32_t *symbols,
                     uint32_t count, uint32_t rel)
{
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
            return -1;
        }
        symbol = symbols + index * ELF_SYMBOL_WORDS;
        if ((symbol[3] >> 16) == ELF_SHN_ABS ||
            (in_text ? !text_relocation(0, offset, symbol) : offset % 4u != 0)) {
            return -1;
        }
        previous = offset;
    }
    return 0;
}

int _start(void)
{
    uint32_t k;

    for (k = 0; k < 220u; k++) {
        entries[2u * k] = 4u * k;
        entries[2u * k + 1u] = 0x109u;
    }
    object.length[ELF_TEXT] = 0x100000u;
    object.symbol_count = 2;
    return check(&object, entries, symbols, COUNT, ELF_REL_TEXT);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
