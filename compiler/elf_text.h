/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_COMPILER_ELF_TEXT_H
#define CONS32_COMPILER_ELF_TEXT_H

#include "opcode.h"

#include <stdint.h>

typedef struct ElfText {
    const uint8_t *bytes;
    uint32_t size;
    uint8_t *starts;
} ElfText;

typedef struct ElfInstruction {
    Op op;
    uint32_t size;
    uint32_t operand;
} ElfInstruction;

/* Decodes a stock opcode. Short transfer operands are byte offsets from the text section start. */
int elf_text_decode(const ElfText *text, uint32_t offset, ElfInstruction *out);

/* One bit per halfword. The caller allocates starts and temporary targets at this size. */
uint32_t elf_text_map_bytes(uint32_t size);
int elf_text_scan(const ElfText *text, uint8_t *targets);
int elf_text_start(const ElfText *text, uint32_t offset);
/* A complete long instruction, at a start the scan found, whose operand begins at offset. */
int elf_text_long(const ElfText *text, uint32_t offset, ElfInstruction *out);
/* A complete long operand beginning at offset, returning the owning opcode. */
int elf_text_operand(const ElfText *text, uint32_t offset, Op *op);
int elf_text_transfer(Op op);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
