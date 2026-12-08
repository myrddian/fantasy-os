/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_COMPILER_IMAGE_PARITY_H
#define CONS32_COMPILER_IMAGE_PARITY_H

#include "emit.h"

/*
 * image_parity.c: the half-word of each instruction, for image_layout.c. Every instruction is 2 or
 * 6 bytes and relaxing a branch shrinks it by 4, so whether an instruction starts at the odd
 * half-word of a word follows from the instructions before it and is known before layout.
 */

/* Moves a LIT.long that starts at an odd half-word, and feeds a commutative operation, before
 * the instructions that make the operation's other operand, when that puts it and the code it
 * passes on even half-words more often than on odd. Runs on the padded list (insert_pads). */
void image_order_literals(Image *im, int object);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
