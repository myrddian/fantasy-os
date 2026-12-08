/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

/* HUGE, for the session tests: its heap request is larger than the pool of any RAM, 65,536 pages
 * at most (spec/abi/kernel-v2.md#page-pool), so every TaskRun of it fails with -3, as a run in a
 * full system does. */

unsigned int __cc_heap_pages = 65537;

int main(void)
{
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
