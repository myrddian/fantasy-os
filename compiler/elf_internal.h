#ifndef CONS32_COMPILER_ELF_INTERNAL_H
#define CONS32_COMPILER_ELF_INTERNAL_H

#include "elf_file.h"
#include "elf_out.h"

/* The state of elf_out.c while it builds an object's sections; elf_file.c writes the file. */

typedef struct ElfOut {
    const Image *im;
    int *entry_sec;   /* per list entry: SEC_TEXT or SEC_DATA */
    int *sym_sec;     /* per image symbol: a SEC_ value, or SHN_ABS */
    uint32_t *sym_off; /* offset in its section, or the absolute address */
    int *sym_index;   /* index in .symtab, or 0 when the symbol has no entry */
    int first_global;
    Buffer sec[SEC_COUNT];
} ElfOut;

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
