/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// more FILE: a full-screen pager. The page fills all rows but the last, which is the status line,
// FILE  LINE/TOTAL with (END) once the page reaches the end; long lines wrap. Keys: space the
// next page, b the page before, Return the next row, / then text and Return a forward search
// from the line after the top for a literal match, put at the top, n the search again and q
// quit, which clears the screen. It acts on character events, so each key counts once whether
// the host sends its key events or not, and on the press of Escape, which leaves a search.
#include "tool.HC"
#include "path.HC"
#include "match.HC"
#include "more_page.HC"

#define MORE_USAGE "more FILE"
#define EVENT_KEY 1 // the type of an event word, its bits 31:24
#define EVENT_CHAR 7
#define KEY_PRESS 0x10000
#define KEY_ESCAPE 41 // the SDL scancode

// Puts the next line from the one after the top that holds the pattern at the top, or shows
// "not found" and keeps the page.
static U0 MoreSearch(class Pager *p)
{
    U32 length = strlen(p->pattern);
    U32 i;

    for (i = p->line + 1; i < p->count; i++) {
        if (MatchHolds(p->text + p->starts[i], MoreLength(p, i), p->pattern, length, false)) {
            p->line = i;
            p->seg = 0;
            return;
        }
    }
    p->message = "not found";
}

// Reads a search's text on the status line, after a /. Backspace takes back a byte, and leaves
// the search when there is none; Escape leaves it. Return keeps a non-empty text as the pattern.
// Returns whether to search.
static Bool MoreAsk(class Pager *p)
{
    U8 typed[MORE_PATTERN_MAX + 2] = "/";
    U32 length = 1;

    for (;;) {
        I32 event;
        U32 c;

        typed[length] = 0;
        MoreStatus(p, typed);
        event = GetEvent();
        c = event & 0x1FFFFF;
        if (event >> 24 == EVENT_KEY && (event & KEY_PRESS) && (event & 0xFFFF) == KEY_ESCAPE) {
            return false;
        }
        if (event >> 24 != EVENT_CHAR) {
            continue;
        }
        if (c == '\n' || c == '\r') {
            break;
        }
        if (c == '\b' || c == 0x7F) {
            if (--length == 0) {
                return false;
            }
        } else if (c >= ' ' && c <= '~' && length <= MORE_PATTERN_MAX) {
            typed[length++] = c;
        }
    }
    if (length > 1) {
        strcpy(p->pattern, typed + 1);
    }
    return p->pattern[0] != 0;
}

// Acts on one character key.
static U0 MoreKey(class Pager *p, U32 c)
{
    U32 i;

    if (c == ' ' && !MoreAtEnd(p)) {
        for (i = 0; i < p->rows; i++) {
            MoreForward(p, &p->line, &p->seg);
        }
    } else if (c == 'b') {
        for (i = 0; i < p->rows; i++) {
            if (!MoreBack(p, &p->line, &p->seg)) {
                break;
            }
        }
    } else if ((c == '\n' || c == '\r') && !MoreAtEnd(p)) {
        MoreForward(p, &p->line, &p->seg);
    } else if (c == '/' && MoreAsk(p)) {
        MoreSearch(p);
    } else if (c == 'n' && p->pattern[0] != 0) {
        MoreSearch(p);
    }
}

// Shows pages until q. Key events are skipped, so a key's release keeps a message up.
static U0 MoreRun(class Pager *p)
{
    MoreDraw(p);
    for (;;) {
        I32 event = GetEvent();
        U32 c = event & 0x1FFFFF;

        if (event >> 24 != EVENT_CHAR) {
            continue;
        }
        if (c == 'q' || c == 3) { // q, or Ctrl-C as the desktop sends it
            break;
        }
        p->message = NULL;
        MoreKey(p, c);
        MoreDraw(p);
    }
    ConClear();
}

I32 main(I32 argc, U8 **argv)
{
    class Pager p;
    U32 flags;
    I32 first = ToolOptions(argc, argv, "", &flags);
    I32 width;
    I32 height;
    U32 size;
    I32 result;

    if (first < 0 || argc - first != 1) {
        return ToolUsage(MORE_USAGE);
    }
    ToolTrim(argv[first]);
    memset(&p, 0, sizeof(p));
    p.name = argv[first];
    result = ToolReadAll(p.name, &p.text, &size);
    if (result < 0) {
        ToolFail("read", p.name, result);
        return 1;
    }
    if (!MoreIndex(&p, size)) {
        ToolFail("read", p.name, KERR_NO_SPACE);
        free(p.text);
        return 1;
    }
    ConSize(&width, &height);
    p.width = width;
    p.rows = height - 1;
    MoreRun(&p);
    free(p.starts);
    free(p.text);
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
