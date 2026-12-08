/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <stdint.h>

/* A KernelMain for kernel.sh: it frees the same page twice, and the second PagesFree panics. The
 * kernel's internal header is not on this file's include path, so it declares the pool calls. */

uint32_t PagesAlloc(uint32_t n);
void PagesFree(uint32_t base, uint32_t n);

void KernelMain(void)
{
    uint32_t page = PagesAlloc(1);

    PagesFree(page, 1);
    PagesFree(page, 1);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
