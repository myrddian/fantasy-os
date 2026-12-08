/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// The shell's editor and its in-memory command history.
#define HISTORY_COUNT 32
#define LINE_ATTR 0x07
#define EVENT_KEY 1u
#define EVENT_CHAR 7u
#define KEY_PRESS 0x10000u
#define KEY_HOME 74
#define KEY_DELETE 76
#define KEY_END 77
#define KEY_RIGHT 79
#define KEY_LEFT 80
#define KEY_DOWN 81
#define KEY_UP 82

static U8 history[HISTORY_COUNT][LINE_MAX + 1];
static I32 history_next;
static I32 history_size;

class EditableLine {
    U8 *text;
    I32 length;
    I32 caret;
    const U8 *directory;
    I32 directory_length;
    I32 prefix;
    I32 width, height;
    I32 column, row;
    U8 draft[LINE_MAX + 1];
    I32 draft_caret;
    I32 recalled;
};

static U0 Remember(U8 *line)
{
    U8 *word = line;
    while (*word == ' ') {
        word++;
    }
    if (*word == 0) {
        return;
    }
    I32 latest = (history_next + HISTORY_COUNT - 1) % HISTORY_COUNT;
    if (history_size > 0 && strcmp(history[latest], line) == 0) {
        return;
    }
    strcpy(history[history_next], line);
    history_next = (history_next + 1) % HISTORY_COUNT;
    if (history_size < HISTORY_COUNT) {
        history_size++;
    }
}

static Bool Recall(class EditableLine *edit, I32 offset)
{
    I32 next = edit->recalled + offset;
    if (next < 0 || next > history_size) {
        return false;
    }
    if (edit->recalled == 0) {
        strcpy(edit->draft, edit->text);
        edit->draft_caret = edit->caret;
    }
    I32 slot = (history_next + HISTORY_COUNT - next) % HISTORY_COUNT;
    strcpy(edit->text, next == 0 ? edit->draft : history[slot]);
    edit->length = strlen(edit->text);
    edit->caret = next == 0 ? edit->draft_caret : edit->length;
    edit->recalled = next;
    return true;
}

static I32 EditRow(class EditableLine *edit, I32 offset)
{
    return edit->row + (edit->column + offset) / edit->width;
}

static I32 EditColumn(class EditableLine *edit, I32 offset)
{
    return (edit->column + offset) % edit->width;
}

static U8 DisplayByte(class EditableLine *edit, I32 offset)
{
    if (offset < edit->directory_length) {
        return edit->directory[offset];
    }
    if (offset < edit->prefix) {
        return offset == edit->directory_length ? '>' : ' ';
    }
    offset -= edit->prefix;
    return offset < edit->length ? edit->text[offset] : ' ';
}

// Keep the tail visible when it fits below the caret, and pan for consoles with fewer rows.
static U0 DrawEdit(class EditableLine *edit, I32 first, I32 old_length)
{
    I32 position = edit->prefix + edit->caret;
    I32 end = edit->prefix + edit->length;
    I32 caret_row = EditRow(edit, position);
    I32 tail_row = EditRow(edit, end);
    I32 target = tail_row - caret_row < edit->height ? tail_row : caret_row;
    I32 stop = edit->prefix + (old_length > edit->length ? old_length : edit->length);

    if (caret_row < 0) {
        edit->row -= caret_row;
        first = 0;
        stop = (edit->height - edit->row) * edit->width - edit->column;
    } else if (target >= edit->height) {
        I32 scroll = target - edit->height + 1;
        ConGoto(0, edit->height - 1);
        for (I32 i = 0; i < scroll && i < edit->height; i++) {
            cons32_putc('\n');
        }
        edit->row -= scroll;
        first = 0;
    }
    for (I32 i = first; i < stop; i++) {
        I32 row = EditRow(edit, i);
        if (row >= edit->height) {
            break;
        }
        if (row >= 0) {
            ConPutAt(EditColumn(edit, i), row, DisplayByte(edit, i), LINE_ATTR);
        }
    }
    ConGoto(EditColumn(edit, position), EditRow(edit, position));
}

static U0 StartEdit(class EditableLine *edit)
{
    ConWhere(&edit->column, &edit->row);
    cons32_set_attr(LINE_ATTR);
    "%s> ", edit->directory;
    I32 end_row;
    ConWhere(NULL, &end_row);
    edit->row = end_row - (edit->column + edit->prefix) / edit->width;
    if (edit->length != 0) {
        DrawEdit(edit, edit->prefix, 0);
    }
}

// If a background task printed, leave its text intact and resume the edit at a fresh prompt.
static U0 SyncEdit(class EditableLine *edit)
{
    I32 x, y;
    I32 position = edit->prefix + edit->caret;
    ConWhere(&x, &y);
    if (x != EditColumn(edit, position) || y != EditRow(edit, position)) {
        if (x != 0) {
            cons32_putc('\n');
        }
        StartEdit(edit);
    }
}

static U0 InsertByte(class EditableLine *edit, I32 ch)
{
    if (edit->length == LINE_MAX) {
        return;
    }
    I32 position = edit->caret;
    I32 old_length = edit->length;
    memmove(edit->text + position + 1, edit->text + position, old_length - position + 1);
    edit->text[position] = ch;
    edit->length++;
    edit->caret++;
    if (position == old_length) {
        cons32_putc(ch);
        if (EditRow(edit, edit->prefix + edit->caret) >= edit->height) {
            edit->row--;
        }
    } else {
        DrawEdit(edit, edit->prefix + position, old_length);
    }
}

static U0 DeleteByte(class EditableLine *edit, I32 position)
{
    if (position < 0 || position >= edit->length) {
        return;
    }
    I32 old_length = edit->length;
    memmove(edit->text + position, edit->text + position + 1, old_length - position);
    edit->length--;
    edit->caret = position;
    DrawEdit(edit, edit->prefix + position, old_length);
}

static U0 EditKey(class EditableLine *edit, U32 key)
{
    switch (key) {
    case KEY_LEFT:
        if (edit->caret > 0) {
            edit->caret--;
        }
        break;
    case KEY_RIGHT:
        if (edit->caret < edit->length) {
            edit->caret++;
        }
        break;
    case KEY_HOME:
        edit->caret = 0;
        break;
    case KEY_END:
        edit->caret = edit->length;
        break;
    case KEY_DELETE:
        DeleteByte(edit, edit->caret);
        return;
    case KEY_UP:
    case KEY_DOWN: {
        I32 old_length = edit->length;
        if (Recall(edit, key == KEY_UP ? 1 : -1)) {
            DrawEdit(edit, edit->prefix, old_length);
        }
        return;
    }
    default:
        return;
    }
    DrawEdit(edit, edit->prefix + edit->length, edit->length);
}

static U0 ReadLine(U8 *line)
{
    class EditableLine edit = {0};
    edit.text = line;
    edit.directory = DirCurrent;
    edit.directory_length = strlen(edit.directory);
    edit.prefix = edit.directory_length + 2;
    line[0] = 0;
    ConSize(&edit.width, &edit.height);
    StartEdit(&edit);
    for (;;) {
        U32 event = GetEvent();
        if (event >> 24 == EVENT_KEY && (event & KEY_PRESS) != 0) {
            U32 key = event & 0xFFFFu;
            if (key == KEY_HOME || key == KEY_DELETE || key == KEY_END ||
                (key >= KEY_RIGHT && key <= KEY_UP)) {
                SyncEdit(&edit);
                EditKey(&edit, key);
            }
        } else if (event >> 24 == EVENT_CHAR) {
            I32 ch = event & 0x1FFFFFu;
            SyncEdit(&edit);
            if (ch == '\n' || ch == '\r') {
                edit.caret = edit.length;
                DrawEdit(&edit, edit.prefix + edit.length, edit.length);
                cons32_putc('\n');
                Remember(line);
                return;
            }
            if (ch == '\b' || ch == 0x7F) {
                DeleteByte(&edit, edit.caret - 1);
            } else if (ch >= ' ' && ch <= '~') {
                InsertByte(&edit, ch);
            }
        }
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
