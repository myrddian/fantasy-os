/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// cp SRC DST: copies a file. When DST is an existing directory the copy is DST/basename(SRC). It
// refuses a directory SRC and a DST that names SRC itself, in any case. It reads the whole source
// before it writes, so DST is never truncated before the source is read.
#include "tool.HC"
#include "path.HC"

#define CP_USAGE "cp SRC DST"

static I32 Copy(const U8 *src, const U8 *dst)
{
    U8 target[TOOL_PATH_MAX];
    U8 *data;
    U32 size;
    Bool exact;
    I32 result;

    if (ToolIsDir(src)) {
        ToolFailText("copy", src, "is a directory");
        return 1;
    }
    if (!ToolTarget(src, dst, target, sizeof(target))) {
        ToolFail("write", dst, KERR_INVALID);
        return 1;
    }
    if (ToolSamePath(src, target, &exact)) {
        ToolFailSame("copy", src, target);
        return 1;
    }
    result = ToolReadAll(src, &data, &size);
    if (result < 0) {
        ToolFail("copy", src, result);
        return 1;
    }
    result = FileWrite(target, data, size);
    free(data);
    if (result < 0) {
        ToolFail("write", target, result);
        return 1;
    }
    return 0;
}

I32 main(I32 argc, U8 **argv)
{
    U32 flags;
    I32 first = ToolOptions(argc, argv, "", &flags);

    if (first < 0 || argc - first != 2) {
        return ToolUsage(CP_USAGE);
    }
    ToolTrimAll(argc, argv, first);
    return Copy(argv[first], argv[first + 1]);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
