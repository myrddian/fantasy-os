/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_COMPILER_ELF_OUT_H
#define CONS32_COMPILER_ELF_OUT_H

#include "buffer.h"
#include "emit.h"

/*
 * The relocatable object writer of cons32cc (spec/abi/packed-native-v6.md). It works from the laid-out
 * image list of an object build (codegen with object set): instructions go to .text and data
 * words to .data in list order, BSS blocks to .bss, and every operand or data word that names a
 * symbol in a section or an undefined one becomes a relocation with its addend in place.
 * A symbol placed at a fixed address outside the image (a HolyC32 device) is absolute.
 */
void elf_write(const Image *im, Buffer *b);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
