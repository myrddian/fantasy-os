/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "tool.HC"
#include "path.HC"

#define CAT_USAGE "cat [FILE...]"
#define CAT_CHUNK 512u

static I32 CatFile(const U8 *path)
{
    U8 bytes[CAT_CHUNK];
    U32 offset = 0;

    for (;;) {
        I32 size = FileReadAt(path, bytes, sizeof(bytes), offset);
        if (size < 0) {
            ToolFail("show", path, size);
            return 1;
        }
        if (offset >= (U32)size) {
            return 0;
        }
        U32 count = (U32)size - offset;
        if (count > sizeof(bytes)) {
            count = sizeof(bytes);
        }
        for (U32 i = 0; i < count; i++) {
            cons32_putc(bytes[i]);
        }
        offset += count;
        if (offset == (U32)size) {
            return 0;
        }
    }
}

I32 main(I32 argc, U8 **argv)
{
    U32 flags;
    I32 first = ToolOptions(argc, argv, "", &flags);
    I32 result = 0;

    if (first < 0 || (argc == first && !PipeInput())) {
        return ToolUsage(CAT_USAGE);
    }
    if (argc == first) {
        I32 c;
        while ((c = GetChar()) >= 0) {
            cons32_putc(c);
        }
    }
    for (I32 i = first; i < argc; i++) {
        ToolTrim(argv[i]);
        result |= CatFile(argv[i]);
    }
    return result;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
