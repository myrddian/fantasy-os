/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_KERNEL_RELOC_H
#define CONS32_KERNEL_RELOC_H

/* Placing and relocating an ELF object that elf_parse accepted (spec/abi/packed-native-v6.md#elf-objects-v2),
 * shared by the program loader (load.c) and the boot stage (boot/stage.c). The object is placed in
 * one block with .text at its start, then word-aligned .data and .bss. */

#include "elf.h"

/* The address of an undefined symbol's name, or 0 for a name the caller does not know. */
typedef uint32_t (*RelocResolve)(const char *name, void *ctx);

uint32_t reloc_image_size(const ElfObject *object);
uint32_t reloc_section_base(const ElfObject *object, uint32_t block, uint32_t section);
void reloc_place(const ElfObject *object, uint32_t block);
const char *reloc_resolve(const ElfObject *object, uint32_t block, RelocResolve resolve, void *ctx);
void reloc_apply(const ElfObject *object, uint32_t block);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
