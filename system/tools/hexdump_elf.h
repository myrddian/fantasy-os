/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_HEXDUMP_ELF_H
#define CONS32_HEXDUMP_ELF_H

#include "../../kernel/elf.h"

extern const char *const hexdump_section_names[ELF_SECTIONS];
extern const char *const hexdump_section_types[];
extern const char *const hexdump_symbol_types[4];

const char *hexdump_symbol_section(const ElfSymbol *symbol);
const char *hexdump_symbol_name(const ElfSymbol *symbol);
uint32_t hexdump_relocation_addend(const uint8_t *field);
int32_t hexdump_read_elf(const char *path, ElfObject *object, uint32_t *version);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
