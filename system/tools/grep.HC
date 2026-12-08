/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// Literal text search. A direct search treats NUL bytes as unprinted text; recursive searches
// skip files with NUL bytes so object files do not fill the console.
#include "tree.HC"
#include "match.HC"
#include "text_line.HC"

#define GREP_USAGE "grep [-i] [-n] [-v] [-r] PATTERN PATH..."
#define GREP_IGNORE_CASE 1
#define GREP_NUMBER 2
#define GREP_INVERT 4
#define GREP_RECURSIVE 8

class GrepSearch {
    const U8 *pattern;
    U32 flags;
    Bool found;
};

// Prints the selected lines of the size bytes of text, which hold a NUL after them and may hold
// NULs inside. Returns how many it printed.
static U32 GrepText(U8 *text, U32 size, const U8 *label, const U8 *pattern, U32 flags)
{
    U32 pattern_length = strlen(pattern);
    U8 *limit = text + size;
    U32 number = 0;
    U32 printed = 0;

    while (text < limit) {
        U8 *end = memchr(text, '\n', limit - text);
        Bool selected;

        if (end == NULL) {
            end = limit;
        }
        number++;
        selected = MatchHolds(text, end - text, pattern, pattern_length, flags & GREP_IGNORE_CASE) !=
                   ((flags & GREP_INVERT) != 0);
        if (selected) {
            if (label != NULL) {
                "%s:", label;
            }
            if (flags & GREP_NUMBER) {
                "%u:", number;
            }
            ToolPrintLine(text, end - text);
            printed++;
        }
        text = end == limit ? limit : end + 1;
    }
    return printed;
}

// Searches one file. Returns 2 for a file that cannot be read, 0 if it printed a line, else 1.
static I32 GrepFile(const U8 *path, const U8 *label, const U8 *pattern, U32 flags)
{
    U8 *text;
    U32 size;
    I32 result = ToolReadAll(path, &text, &size);
    U32 printed;

    if (result < 0) {
        ToolFail("read", path, result);
        return 2;
    }
    printed = (flags & GREP_RECURSIVE) != 0 && memchr(text, 0, size) != NULL ? 0 :
        GrepText(text, size, label, pattern, flags);
    free(text);
    return printed > 0 ? 0 : 1;
}

static Bool GrepVisit(const U8 *path, Bool is_dir, U0 *context)
{
    if (is_dir) {
        return true;
    }
    class GrepSearch *search = context;
    I32 result = GrepFile(path, path, search->pattern, search->flags);
    search->found = search->found || result == 0;
    return result != 2;
}

static I32 GrepTree(I32 argc, U8 **argv, I32 first, U32 flags)
{
    class GrepSearch search;
    search.pattern = argv[first];
    search.flags = flags;
    search.found = false;
    Bool ok = true;
    I32 i;
    for (i = first + 1; i < argc; i++) {
        ok = TreeWalk(argv[i], &GrepVisit, &search) && ok;
    }
    return ok ? (search.found ? 0 : 1) : 2;
}

static I32 GrepPipe(const U8 *pattern, U32 flags)
{
    U32 capacity = 256, length = 0, number = 0;
    U32 pattern_length = strlen(pattern);
    U8 *line = malloc(capacity);
    I32 status = 1;

    if (line == NULL) {
        ToolFail("read", "pipe", KERR_NO_SPACE);
        return 2;
    }
    for (;;) {
        I32 c = GetChar();
        if (c < 0 || c == '\n') {
            if (c < 0 && length == 0) {
                break;
            }
            number++;
            Bool match = MatchHolds(line, length, pattern, pattern_length, flags & GREP_IGNORE_CASE);
            if (match != ((flags & GREP_INVERT) != 0)) {
                if (flags & GREP_NUMBER) {
                    "%u:", number;
                }
                ToolPrintLine(line, length);
                status = 0;
            }
            length = 0;
            if (c < 0) {
                break;
            }
        } else {
            if (length + 1 == capacity) {
                U8 *larger = realloc(line, capacity * 2);
                if (larger == NULL) {
                    ToolFail("read", "pipe", KERR_NO_SPACE);
                    status = 2;
                    break;
                }
                line = larger;
                capacity *= 2;
            }
            line[length++] = c;
        }
    }
    free(line);
    return status;
}

I32 main(I32 argc, U8 **argv)
{
    U32 flags;
    I32 first = ToolOptions(argc, argv, "invr", &flags);
    I32 status = 1;
    I32 i;

    if (first >= 0 && argc - first == 1 && (flags & GREP_RECURSIVE) == 0 && PipeInput()) {
        return GrepPipe(argv[first], flags);
    }
    if (first < 0 || argc - first < 2) {
        ToolUsage(GREP_USAGE);
        return 2;
    }
    ToolTrimAll(argc, argv, first + 1);
    if ((flags & GREP_RECURSIVE) != 0) {
        return GrepTree(argc, argv, first, flags);
    }
    for (i = first + 1; i < argc; i++) {
        I32 result = GrepFile(argv[i], argc - first > 2 ? argv[i] : NULL, argv[first], flags);

        if (result == 2 || (result == 0 && status != 2)) {
            status = result;
        }
    }
    return status;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
