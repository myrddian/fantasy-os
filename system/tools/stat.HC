/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "path.HC"

#define STAT_USAGE "stat PATH..."

I32 main(I32 argc, U8 **argv)
{
    U32 flags;
    I32 first = ToolOptions(argc, argv, "", &flags);
    if (first < 0 || first == argc) {
        return ToolUsage(STAT_USAGE);
    }
    Bool ok = true;
    for (I32 i = first; i < argc; i++) {
        ToolTrim(argv[i]);
        KFileStat stat;
        I32 result = FileStat(argv[i], &stat);
        if (result != 0) {
            ToolFail("stat", argv[i], result);
            ok = false;
        } else {
            "%s: %s, %u bytes, version %u\n", argv[i], stat.is_dir ? "directory" : "file",
                stat.size, stat.stamp;
        }
    }
    return ok ? 0 : 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
