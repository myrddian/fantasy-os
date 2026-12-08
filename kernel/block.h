/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_KERNEL_BLOCK_H
#define CONS32_KERNEL_BLOCK_H

/* The kernel's arch layer for the word block operations, MOVEW and FILLW (ADR 0029,
 * spec/isa/native-v6.md#block-progress-and-faults): the console code (vcon_block.c) reaches them
 * through these, as programs reach the rectangle operations through cons32_block.h. The kernel's
 * memcpy, memmove and memset are the C library's profile build (compiler/runtime/profile), which
 * is the library's own arch layer under ruling R9 of ADR 0029 and names the builtins itself. Each takes a
 * count of words and returns the words still outstanding after a flagged device refusal, 0 when
 * it is done, so the caller finishes what is left with its own loop. A profile without the block
 * operations does none of the work and returns n. A block operation takes interrupts at the end of
 * each chunk of 32 words, so it never keeps them off longer than the loop it replaces. Both
 * ranges must be word-aligned and miss the live data-stack homes; the kernel's own buffers and
 * device memory do. */

#include <stdint.h>

/* Macros, not functions: the kernel's objects are compiled one at a time, so a static inline
 * function would cost a call on the console's hottest paths. */
#if __CONS32_PROFILE__
#define kernel_move_words(to, from, n) __builtin_movew((to), (from), (n))
#define kernel_fill_words(to, value, n) __builtin_fillw((to), (value), (n))
#else
#define kernel_move_words(to, from, n) ((void)(to), (void)(from), (uint32_t)(n))
#define kernel_fill_words(to, value, n) ((void)(to), (void)(value), (uint32_t)(n))
#endif

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
