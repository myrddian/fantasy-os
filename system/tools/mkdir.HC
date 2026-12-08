/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// mkdir [-p] PATH...: makes directories with DirMake. With -p the missing directories on the way
// are made too, and a directory that exists already is no error. It goes on past a PATH that fails
// and exits 1 at the end if any did.
#include "tool.HC"
#include "path.HC"

#define MKDIR_USAGE "mkdir [-p] PATH..."
#define MKDIR_PARENTS 1u

static Bool Make(const U8 *path)
{
    I32 result = DirMake(path);

    if (result < 0) {
        ToolFail("make", path, result);
        return false;
    }
    return true;
}

// Makes each directory on the way to path, and path, that is not one already.
static Bool MakeParents(const U8 *path)
{
    U8 prefix[TOOL_PATH_MAX];
    U32 length = strlen(path);
    U32 i;

    if (length >= sizeof(prefix)) {
        ToolFail("make", path, KERR_INVALID);
        return false;
    }
    memcpy(prefix, path, length + 1);
    for (i = 1; i <= length; i++) {
        if (prefix[i] == '/' || prefix[i] == 0) {
            U8 saved = prefix[i];

            prefix[i] = 0;
            if (!ToolIsDir(prefix) && !Make(prefix)) {
                return false;
            }
            prefix[i] = saved;
        }
    }
    return true;
}

I32 main(I32 argc, U8 **argv)
{
    U32 flags;
    I32 first = ToolOptions(argc, argv, "p", &flags);
    Bool ok = true;
    I32 i;

    if (first < 0 || first == argc) {
        return ToolUsage(MKDIR_USAGE);
    }
    ToolTrimAll(argc, argv, first);
    for (i = first; i < argc; i++) {
        if ((flags & MKDIR_PARENTS) != 0) {
            ok = MakeParents(argv[i]) && ok;
        } else {
            ok = Make(argv[i]) && ok;
        }
    }
    return ok ? 0 : 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
