/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_TESTS_ELF_TEXT_REFERENCE_H
#define CONS32_TESTS_ELF_TEXT_REFERENCE_H

#include "elf_text.h"

/* The decoder before the table-driven scan, with the same contracts as elf_text.h. */
int ref_decode(const ElfText *text, uint32_t offset, ElfInstruction *out);
int ref_scan(const ElfText *text, uint8_t *targets);
int ref_start(const ElfText *text, uint32_t offset);
int ref_operand(const ElfText *text, uint32_t offset, Op *op);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
