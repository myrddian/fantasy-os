/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// vi [FILE]: a small full-screen editor in the manner of vim (ADR 0015). Rows 0 to 28 show the
// file and row 29 is the status line. This file holds main and the key loop; buffer.HC holds the
// lines, view.HC the screen, normal.HC the motions and edits, insert.HC insert mode, undo.HC undo,
// search.HC / and n, and ex.HC the : commands. Keys arrive from GetEvent: characters as character
// events and the arrow keys, which move as h, j, k and l do in normal mode, as key events. Other
// key events are ignored.
#include "../tool.HC"
#include "../path.HC"
#include "buffer.HC"
#include "view.HC"
#include "undo.HC"
#include "insert.HC"
#include "normal.HC"
#include "ex.HC"
#include "search.HC"

#define VI_USAGE "vi [FILE]"
#define EVENT_KEY 1 // the type of an event word, its bits 31:24
#define EVENT_CHAR 7
#define KEY_PRESS 0x10000
#define KEY_RIGHT 79 // the SDL scancodes
#define KEY_LEFT 80
#define KEY_DOWN 81
#define KEY_UP 82

// The key an event stands for: a character, the motion of an arrow key's press, or 0 for none.
static U32 ViKey(I32 event)
{
    U32 code = event & 0xFFFF;

    if (event >> 24 == EVENT_CHAR) {
        return event & 0x1FFFFF;
    }
    if (event >> 24 != EVENT_KEY || !(event & KEY_PRESS)) {
        return 0;
    }
    if (code == KEY_LEFT) {
        return 'h';
    }
    if (code == KEY_DOWN) {
        return 'j';
    }
    if (code == KEY_UP) {
        return 'k';
    }
    return code == KEY_RIGHT ? 'l' : 0;
}

// Acts on one key in normal mode. Returns whether vi quits.
static Bool ViNormal(U32 c)
{
    if (NormalPending == 0 && NormalMotion(c)) {
        return false;
    }
    NormalVertical = false;
    if (NormalEdit(c)) {
        return false;
    }
    if (c == ':') {
        return ExCommand();
    }
    if (c == '/' || c == 'n') {
        SearchKey(c);
    }
    return false; // an unknown key does nothing
}

// Takes keys until a command quits. A key clears the message the last one left.
static U0 ViRun()
{
    ViewDraw();
    for (;;) {
        U32 c = ViKey(GetEvent());

        if (c == 0) {
            continue;
        }
        ViewMessage[0] = 0;
        if (ViNormal(c)) {
            break;
        }
        ViewDraw();
    }
    ConClear();
    ConGoto(0, 0);
}

I32 main(I32 argc, U8 **argv)
{
    U32 flags;
    I32 first = ToolOptions(argc, argv, "", &flags);
    U8 *path = NULL;
    I32 result;

    if (first < 0 || argc - first > 1) {
        return ToolUsage(VI_USAGE);
    }
    if (argc - first == 1) {
        path = argv[first];
        ToolTrim(path);
    }
    result = BufLoad(path);
    if (result < 0) {
        ToolFail("read", path, result); // only a named file fails to load
        return 1;
    }
    ViewInit();
    ViRun();
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
