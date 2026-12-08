/* The compiler's heap request on CONS-32 (spec/abi/kernel-v2.md#task-heaps): 64 pool pages to
 * start, 256 KiB. The heap grows as it allocates, and compiling any of CC's own sources from 16
 * pages peaks at 528 pages. Only the CONS-32 build of the compiler links this file. */
unsigned int __cc_heap_pages = 64;

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
