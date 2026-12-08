/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// vi's : commands, typed on the status line: :w [NAME], :wq [NAME], :q and :q!. Each one says what
// it did on the status line until the next key.
#ifndef VI_EX_HC
#define VI_EX_HC

#include "buffer.HC"
#include "view.HC"
#include "../path.HC"

#define EX_MAX 300 // the bytes a command may have
#define EX_ESCAPE 0x1B

// Reads a command after the prompt, : or the / of a search, into text, which has room for EX_MAX
// bytes and a NUL, showing the prompt and the text on the status line with the cursor after it.
// Backspace takes back a byte and, with none left, cancels, as Escape does. Return ends the
// command. Returns false when cancelled.
static Bool ExRead(U8 prompt, U8 *text)
{
    U8 typed[EX_MAX + 2];
    U32 length = 1;

    typed[0] = prompt;
    for (;;) {
        I32 event;
        U32 c;

        typed[length] = 0;
        ViewStatusText(typed);
        ConGoto(length < ViewWidth ? length : ViewWidth - 1, ViewRows);
        event = GetEvent();
        c = event & 0x1FFFFF;
        if (event >> 24 != 7) { // key events, the type in bits 31:24, are no part of a command
            continue;
        }
        if (c == '\n' || c == '\r') {
            break;
        }
        if (c == EX_ESCAPE) {
            return false;
        }
        if (c == '\b' || c == 0x7F) {
            if (--length == 0) {
                return false;
            }
        } else if (c >= ' ' && c <= '~' && length <= EX_MAX) {
            typed[length++] = c;
        }
    }
    strcpy(text, typed + 1);
    return true;
}

// Says "error: cannot write 'PATH': TEXT", the tools' error line.
static U0 ExFail(const U8 *path, I32 code)
{
    ViewSay("error: cannot write '");
    ViewAppend(ViewMessage, path);
    ViewAppend(ViewMessage, "': ");
    ViewAppend(ViewMessage, ErrorText(code));
}

// Writes the buffer to name, or to its own file when name is NULL, and says how it went.
// Returns whether the write succeeded.
static Bool ExWrite(U8 *name)
{
    U8 *path = name != NULL ? name : Buf.name;
    U32 written;
    I32 result;

    if (path[0] == 0) {
        ViewSay("no file name");
        return false;
    }
    if (name != NULL) {
        ToolTrim(name);
    }
    result = BufSave(path, &written);
    if (result < 0) {
        ExFail(path, result);
        return false;
    }
    ViewSay(ToolBase(Buf.name));
    ViewAppend(ViewMessage, ": ");
    ViewAppendNumber(ViewMessage, written);
    ViewAppend(ViewMessage, " lines written");
    return true;
}

// Runs one command. Returns whether vi quits.
static Bool ExRun(U8 *text)
{
    U8 *arg;
    U8 *end;

    while (*text == ' ') {
        text++;
    }
    end = text + strlen(text);
    while (end > text && end[-1] == ' ') {
        *--end = 0;
    }
    arg = strchr(text, ' ');
    if (arg != NULL) {
        *arg++ = 0;
        while (*arg == ' ') {
            arg++;
        }
    }
    if (text[0] == 0) {
        return false;
    }
    if (strcmp(text, "w") == 0 || strcmp(text, "wq") == 0) {
        return ExWrite(arg) && text[1] == 'q';
    }
    if (arg == NULL && strcmp(text, "q!") == 0) {
        return true;
    }
    if (arg == NULL && strcmp(text, "q") == 0) {
        if (Buf.changed) {
            ViewSay("unsaved changes; :q! to discard");
        }
        return !Buf.changed;
    }
    ViewSay("unknown command: ");
    ViewAppend(ViewMessage, text);
    if (arg != NULL) {
        ViewAppend(ViewMessage, " ");
        ViewAppend(ViewMessage, arg);
    }
    return false;
}

// : in normal mode: reads a command and runs it. Returns whether vi quits.
static Bool ExCommand()
{
    U8 text[EX_MAX + 1];

    if (!ExRead(':', text)) {
        return false;
    }
    return ExRun(text);
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
