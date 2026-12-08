/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// The command history (GUI plan G2 Task 4): the last 100 command lines run on the command line,
// oldest first, kept in /HOME/<user>/HISTORY.TXT one a line, so Up and Down walk them after a
// reboot too. A line is kept without its leading and trailing blanks, and a line equal to the
// newest is not added again. The file is written whole after each command, so it never holds
// more than 100 lines; a longer file edited by hand gives its last 100 lines that fit.

#define HISTORY_FILE "/HISTORY.TXT"
#define HISTORY_TEXT_MAX (GUI_HISTORY_MAX * (GUI_CMDLINE_MAX + 1))

static U8 history_text[HISTORY_TEXT_MAX + 1];
static Bool history_failed; // a failed write is logged once

static U0 HistoryPath(class GuiState *g, U8 *path)
{
    strcpy(path, g->home);
    strcat(path, HISTORY_FILE);
}

// Adds length bytes of line as the newest entry, dropping the oldest when there are 100.
static U0 HistoryPut(class GuiState *g, U8 *line, I32 length)
{
    if (g->history_count == GUI_HISTORY_MAX) {
        memmove(g->history[0], g->history[1], (GUI_HISTORY_MAX - 1) * (GUI_CMDLINE_MAX + 1));
        g->history_count--;
    }
    memcpy(g->history[g->history_count], line, length);
    g->history[g->history_count][length] = 0;
    g->history_count++;
}

// The length of the length bytes at text without blanks and a carriage return at their end, and
// with *text moved past the blanks at their start.
static I32 HistoryTrim(U8 **text, I32 length)
{
    while (length > 0 && **text == ' ') {
        ++*text;
        length--;
    }
    while (length > 0 && ((*text)[length - 1] == ' ' || (*text)[length - 1] == '\r')) {
        length--;
    }
    return length;
}

// Reads HISTORY.TXT: its last HISTORY_TEXT_MAX bytes, less a first line cut short there. Blank
// lines and lines over 100 characters are left out.
static U0 HistoryLoad(class GuiState *g)
{
    U8 path[GUI_PATH_MAX];
    I32 size;
    I32 offset;
    I32 length;
    U8 *text = history_text;
    U8 *limit;
    U8 *end;

    HistoryPath(g, path);
    size = FileSize(path);
    offset = size > HISTORY_TEXT_MAX ? size - HISTORY_TEXT_MAX : 0;
    if (size <= 0 || FileReadAt(path, history_text, HISTORY_TEXT_MAX, offset) < 0) {
        g->history_at = g->history_count;
        return;
    }
    limit = history_text + size - offset;
    *limit = 0;
    if (offset > 0) {
        end = memchr(text, '\n', limit - text);
        text = end ? end + 1 : limit;
    }
    while (text < limit) {
        end = memchr(text, '\n', limit - text);
        end = end ? end : limit;
        length = HistoryTrim(&text, end - text);
        if (length > 0 && length <= GUI_CMDLINE_MAX) {
            HistoryPut(g, text, length);
        }
        text = end + 1;
    }
    g->history_at = g->history_count;
}

// Writes every entry to HISTORY.TXT, one a line.
static U0 HistoryWrite(class GuiState *g)
{
    U8 path[GUI_PATH_MAX];
    I32 length = 0;
    I32 size;
    I32 result;
    I32 i;

    for (i = 0; i < g->history_count; i++) {
        size = strlen(g->history[i]);
        memcpy(history_text + length, g->history[i], size);
        length += size;
        history_text[length++] = '\n';
    }
    HistoryPath(g, path);
    result = FileWrite(path, history_text, length);
    if (result != 0 && !history_failed) {
        "GUI history error %d\n", result;
    }
    history_failed = result != 0;
}

// Adds the command line just run, unless it is blank or the newest entry already, and ends any
// walk of the history.
static U0 HistoryAdd(class GuiState *g, U8 *line)
{
    I32 length = HistoryTrim(&line, strlen(line));

    if (length > 0 && (g->history_count == 0 ||
                       strncmp(g->history[g->history_count - 1], line, length) != 0 ||
                       g->history[g->history_count - 1][length] != 0)) {
        HistoryPut(g, line, length);
        HistoryWrite(g);
    }
    g->history_at = g->history_count;
}

// Whether line's first word is word.
static Bool HistoryWordIs(U8 *line, U8 *word)
{
    I32 length = strlen(word);

    return strncmp(line, word, length) == 0 && (line[length] == 0 || line[length] == ' ');
}

// The newest entry that is not a save or forget command, for save NAME, or NULL.
static U8 *HistoryLast(class GuiState *g)
{
    I32 i;

    for (i = g->history_count - 1; i >= 0; i--) {
        if (!HistoryWordIs(g->history[i], "save") && !HistoryWordIs(g->history[i], "forget")) {
            return g->history[i];
        }
    }
    return NULL;
}

// Up (step -1) and Down (+1): the command line shows the older or newer entry, and is empty past
// the newest.
static U0 HistoryRecall(class GuiState *g, I32 step)
{
    I32 at = g->history_at + step;

    if (at < 0 || at > g->history_count) {
        return;
    }
    g->history_at = at;
    if (at == g->history_count) {
        g->cmdline[0] = 0;
    } else {
        strcpy(g->cmdline, g->history[at]);
    }
    g->cmdline_message[0] = 0;
    g->dirty |= GUI_DIRTY_CMDLINE;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
