/* make's heap request on CONS-32 (spec/abi/kernel-v2.md#task-heaps): 32 pool pages to start,
 * 128 KiB, the most make in /SRC/CC (test-selfhost) holds when it starts from 16 pages. Only the
 * CONS-32 build of make links this file. */
unsigned int __cc_heap_pages = 32;

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
