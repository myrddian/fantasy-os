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
