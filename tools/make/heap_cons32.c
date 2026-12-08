/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

/* make's heap request on CONS-32 (spec/abi/kernel-v2.md#task-heaps): 32 pool pages to start,
 * 128 KiB, the most make in /SRC/CC (test-selfhost) holds when it starts from 16 pages. Only the
 * CONS-32 build of make links this file. */
unsigned int __cc_heap_pages = 32;

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
