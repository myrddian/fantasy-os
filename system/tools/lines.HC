/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "path.HC"
#include "text_line.HC"

#define LINES_USAGE "lines FILE FIRST [LAST]"

static I32 ShowLines(const U8 *path, U32 first, U32 last)
{
    U8 *file;
    U32 length;
    I32 result = ToolReadAll(path, &file, &length);
    if (result != 0) {
        ToolFail("read", path, result);
        return 1;
    }
    U8 *line = file;
    U8 *limit = file + length;
    for (U32 number = 1; line < limit && number <= last; number++) {
        U8 *end = memchr(line, '\n', limit - line);
        if (end == NULL) {
            end = limit;
        }
        if (number >= first) {
            U8 *text_end = end;
            if (text_end > line && text_end[-1] == '\r') {
                text_end--;
            }
            "%u:", number;
            ToolPrintLine(line, text_end - line);
        }
        line = end == limit ? limit : end + 1;
    }
    free(file);
    return 0;
}

I32 main(I32 argc, U8 **argv)
{
    U32 flags, first, last;
    I32 at = ToolOptions(argc, argv, "", &flags);
    if (at < 0 || argc - at < 2 || argc - at > 3 ||
        !ToolNumber(argv[at + 1], &first) || first == 0) {
        return ToolUsage(LINES_USAGE);
    }
    last = first;
    if (argc - at == 3 && (!ToolNumber(argv[at + 2], &last) || last < first)) {
        return ToolUsage(LINES_USAGE);
    }
    ToolTrim(argv[at]);
    return ShowLines(argv[at], first, last);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
