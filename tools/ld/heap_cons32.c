/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

/* ld's heap request on CONS-32 (spec/abi/kernel-v2.md#task-heaps): 64 pool pages to start,
 * 256 KiB. ld holds every input and the output in memory in a heap that grows, and linking CC's 73
 * objects in /SRC/CC (test-selfhost) from 16 pages peaks at 768 pages. Only the CONS-32 build of
 * ld links this file. */
unsigned int __cc_heap_pages = 64;

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
