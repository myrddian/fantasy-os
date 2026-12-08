/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_STDLIB_H
#define CONS32_STDLIB_H

#include <stddef.h>

/* Two libraries implement these, and the target decides which (spec/abi/elf-v1.md#the-c-library):
 *
 * - An image built with --compile-all gets the runtime heap that start.c sets up, from the BSS
 *   end to the heap end of its layout (spec/abi/c-calling-v1.md#program-memory-layout). It does not detect
 *   misuse: a free or realloc of a pointer that malloc, calloc or realloc did not return, a
 *   second free and any use of a block after it is freed are undefined. A program function with
 *   one of these names is a redefinition error. abort and exit halt the machine: abort leaves TOS
 *   0xDEADBEEF, exit its status.
 * - A program object, linked by ld with the C library, gets the library's buddy heap over page
 *   runs that grow from the pool (spec/abi/kernel-v2.md#task-heaps). A free or realloc of a
 *   pointer that is not a live block, such as a second free, calls abort. A program that defines
 *   one of these names itself keeps its own definition. exit(n) ends the calling task with exit
 *   code n, and abort prints "abort" and ends it with -1.
 *
 * In both, free(NULL) and realloc(NULL, n) are valid, and malloc returns NULL when the heap cannot
 * hold the request. */
void *malloc(size_t size);
void *calloc(size_t count, size_t size);
void *realloc(void *ptr, size_t size);
void free(void *ptr);

/* Neither returns. */
void abort(void);
void exit(int status);

int abs(int x);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
