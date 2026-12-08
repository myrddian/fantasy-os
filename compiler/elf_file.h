/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_COMPILER_ELF_FILE_H
#define CONS32_COMPILER_ELF_FILE_H

#include "buffer.h"

#include <stdint.h>

/*
 * The ELF32 little-endian container of an object (spec/abi/elf-v1.md#file-layout), shared by the
 * compiler's object writer and by ld (tools/ld). It knows the section list but not where the
 * contents come from.
 */

/* The section list of spec/abi/elf-v1.md, by index. */
enum {
    SEC_UNDEF, SEC_TEXT, SEC_DATA, SEC_BSS, SEC_SYMTAB, SEC_STRTAB, SEC_SHSTRTAB, SEC_REL_TEXT,
    SEC_REL_DATA, SEC_COUNT
};

/* Encodings of the ELF specification and the values that spec/abi/elf-v1.md chooses. */
#define SHN_UNDEF 0u
#define SHN_ABS 0xFFF1u
#define STB_LOCAL 0u
#define STB_GLOBAL 1u
#define STT_NOTYPE 0u
#define STT_OBJECT 1u
#define STT_FUNC 2u
#define STT_SECTION 3u
#define EHDR_SIZE 52u
#define SHDR_SIZE 40u
#define SYM_SIZE 16u
#define REL_SIZE 8u
#define E_MACHINE_CONS32 0xC032u
#define E_FLAGS_CONS32 6u
#define R_CONS32_32 1u  /* S + A in an aligned .data word */
#define R_CONS32_N32 2u /* S + A in a packed .text long operand */

/* Per section index: the name and sh_type that spec/abi/elf-v1.md pins. */
extern const char *const elf_sec_names[SEC_COUNT];
extern const uint32_t elf_sec_types[SEC_COUNT];

void elf_put_u16(Buffer *b, uint32_t v);
void elf_put_u32(Buffer *b, uint32_t v);
/* Stores v little-endian in the four bytes at p. */
void elf_set_u32(char *p, uint32_t v);
/* Appends one 16-byte .symtab entry, with st_size and st_other 0. */
void elf_put_symbol(Buffer *b, uint32_t name, uint32_t value, int bind, int type, uint32_t shndx);
/* Writes the ELF header, the contents of sec[1] to sec[8] in order, each padded to 4, then the
 * section headers. .shstrtab (sec[SEC_SHSTRTAB]) must be empty: this fills it. sec[SEC_BSS] has
 * no contents, and bss_size is its size. first_global is the sh_info of .symtab. */
void elf_write_file(Buffer sec[SEC_COUNT], uint32_t bss_size, uint32_t first_global, Buffer *b);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
