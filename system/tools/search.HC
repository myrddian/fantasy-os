/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "tree.HC"
#include "match.HC"

#define SEARCH_USAGE "search [-i] [-m] ROOT PATTERN [OFFSET]"
#define SEARCH_INSENSITIVE 1u
#define SEARCH_MACHINE 2u
#define SEARCH_PAGE 4u
#define SEARCH_PREVIEW 80u

class SearchQuery {
    const U8 *pattern;
    U32 pattern_length, flags, skip, printed;
    Bool more;
};

static U0 ShowMatch(class SearchQuery *query, const U8 *path, U32 stamp, U32 number,
                    const U8 *line, U32 length)
{
    U32 preview = length < SEARCH_PREVIEW ? length : SEARCH_PREVIEW;
    if (query->flags & SEARCH_MACHINE) {
        "M\t%u\t%u\t%u\t%s\t", stamp, number, (U32)(preview != length), path;
        for (U32 i = 0; i < preview; i++) {
            "%02x", (U32)line[i];
        }
    } else {
        "%s:%u (version %u) ", path, number, stamp;
        for (U32 i = 0; i < preview; i++) {
            cons32_putc(line[i]);
        }
        if (preview != length) {
            "...";
        }
    }
    "\n";
}

static U0 SearchText(class SearchQuery *query, const U8 *path, U32 stamp, U8 *text, U32 size)
{
    U8 *limit = text + size;
    U32 number = 1;
    while (text < limit && !query->more) {
        U8 *end = memchr(text, '\n', limit - text);
        if (end == NULL) {
            end = limit;
        }
        U32 length = end - text;
        if (length != 0 && text[length - 1] == '\r') {
            length--;
        }
        if (MatchHolds(text, length, query->pattern, query->pattern_length, query->flags & SEARCH_INSENSITIVE)) {
            if (query->skip != 0) {
                query->skip--;
            } else if (query->printed == SEARCH_PAGE) {
                query->more = true;
            } else {
                ShowMatch(query, path, stamp, number, text, length);
                query->printed++;
            }
        }
        number++;
        text = end == limit ? limit : end + 1;
    }
}

static Bool SearchFile(const U8 *path, Bool is_dir, U0 *context)
{
    class SearchQuery *query = context;
    if (query->more || is_dir) {
        return true;
    }
    KFileStat before, after;
    I32 status = FileStat(path, &before);
    U8 *text;
    U32 size;
    if (status == 0) {
        status = ToolReadAll(path, &text, &size);
    }
    if (status != 0) {
        ToolFail("read", path, status);
        return false;
    }
    status = FileStat(path, &after);
    if (status == 0 && (before.stamp != after.stamp || before.size != size || after.is_dir)) {
        status = KERR_BUSY;
    }
    if (status != 0) {
        ToolFail("read", path, status);
    } else if (memchr(text, 0, size) == NULL) {
        SearchText(query, path, before.stamp, text, size);
    }
    free(text);
    return status == 0;
}

I32 main(I32 argc, U8 **argv)
{
    class SearchQuery query = {0};
    I32 first = ToolOptions(argc, argv, "im", &query.flags);
    U32 offset = 0;
    if (first < 0 || argc - first < 2 || argc - first > 3 || argv[first + 1][0] == 0 ||
        (argc - first == 3 && !ToolNumber(argv[first + 2], &offset)) || offset > 0xFFFFFFFAu) {
        return ToolUsage(SEARCH_USAGE);
    }
    ToolTrim(argv[first]);
    query.pattern = argv[first + 1];
    query.pattern_length = strlen(query.pattern);
    query.skip = offset;
    if (!TreeWalk(argv[first], &SearchFile, &query)) {
        return 2;
    }
    U32 next = query.more ? offset + query.printed : 0;
    if (query.flags & SEARCH_MACHINE) {
        "NEXT\t%u\n", next;
    } else if (next != 0) {
        "Next offset: %u\n", next;
    }
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
