/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// mv SRC DST: renames or moves a file or directory with FileRename. When DST is an existing
// directory, other than SRC itself in another case, the result is DST/basename(SRC). A DST that
// names SRC in the same case is refused; in another case only the name's case changes.
#include "tool.HC"
#include "path.HC"

#define MV_USAGE "mv SRC DST"

static I32 Move(const U8 *src, const U8 *dst)
{
    U8 target[TOOL_PATH_MAX];
    Bool exact;
    Bool fits;
    I32 result;

    if (ToolSamePath(src, dst, &exact)) {
        if (exact) {
            ToolFailSame("move", src, dst);
            return 1;
        }
        fits = ToolJoin("", dst, target, sizeof(target));
    } else {
        fits = ToolTarget(src, dst, target, sizeof(target));
    }
    if (!fits) {
        ToolFail("move to", dst, KERR_INVALID);
        return 1;
    }
    if (ToolSamePath(src, target, &exact) && exact) {
        ToolFailSame("move", src, target);
        return 1;
    }
    result = FileRename(src, target);
    if (result == KERR_EXISTS) {
        ToolFail("move to", target, result);
        return 1;
    }
    if (result < 0) {
        ToolFail("move", src, result);
        return 1;
    }
    return 0;
}

I32 main(I32 argc, U8 **argv)
{
    U32 flags;
    I32 first = ToolOptions(argc, argv, "", &flags);

    if (first < 0 || argc - first != 2) {
        return ToolUsage(MV_USAGE);
    }
    ToolTrimAll(argc, argv, first);
    return Move(argv[first], argv[first + 1]);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
