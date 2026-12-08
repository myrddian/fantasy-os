/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// mem: print a snapshot of CONS-32 memory usage.
#include "tool.HC"

#define MEM_USAGE "mem"
#define MEM_PAGE_KIB 4u

I32 main(I32 argc, U8 **argv)
{
    KMemInfo info;
    I32 result;

    if (argc != 1) {
        return ToolUsage(MEM_USAGE);
    }
    result = MemInfo(&info);
    if (result < 0) {
        "mem: %s\n", ErrorText(result);
        return 1;
    }
    "RAM: %u MiB\n", *CONS32_RAM_SIZE >> 20;
    "Page pool: %u / %u KiB used, %u KiB free\n",
        info.pool_pages_used * MEM_PAGE_KIB, info.pool_pages_total * MEM_PAGE_KIB,
        (info.pool_pages_total - info.pool_pages_used) * MEM_PAGE_KIB;
    "Largest free run: %u KiB\n", info.pool_largest_free_run * MEM_PAGE_KIB;
    "Code pages: %u KiB used\n", info.code_pages_used * MEM_PAGE_KIB;
    "System heap: %u / %u bytes used\n", info.heap_bytes_used, info.heap_bytes_total;
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
