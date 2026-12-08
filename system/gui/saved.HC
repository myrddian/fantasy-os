/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// Saved commands (GUI plan G2 Task 4). /HOME/<user>/COMMANDS.TXT holds NAME=command line lines and
// may be edited by hand, so it is read line by line at start (Review Focus 3). A blank line is no
// command. A line with no =, a name that is empty, over 40 characters or holds a space, a / or an
// =, a command line that is empty or over 100 characters, and a line past the 32nd command are
// skipped and counted, and the count is logged as GUI commands skipped N. A later line replaces
// an earlier one of the same name. Names compare case-insensitively, as file names do.
//   save NAME     saves the last command line, other than a save or forget, as NAME
//   forget NAME   removes the saved command NAME
// Both rewrite the file keeping every other line as written, the skipped ones too.

#define SAVED_FILE "/COMMANDS.TXT"
#define SAVED_TEXT_MAX 8192

static U8 saved_text[SAVED_TEXT_MAX + 1];
static U8 saved_out[SAVED_TEXT_MAX + GUI_NAME_MAX + GUI_CMDLINE_MAX + 3];

static U0 SavedPath(class GuiState *g, U8 *path)
{
    strcpy(path, g->home);
    strcat(path, SAVED_FILE);
}

// Whether the length bytes at name may name a saved command.
static Bool SavedNameValid(U8 *name, I32 length)
{
    return length >= 1 && length <= GUI_NAME_MAX && !memchr(name, ' ', length) &&
           !memchr(name, '/', length) && !memchr(name, '=', length);
}

// The index of the saved command whose name is the length bytes at name, or -1.
static I32 SavedIndex(class GuiState *g, U8 *name, I32 length)
{
    I32 i;

    for (i = 0; i < g->saved_count; i++) {
        if (strlen(g->saved[i].name) == length && CompleteSame(g->saved[i].name, name, length)) {
            return i;
        }
    }
    return -1;
}

static class GuiSaved *SavedFind(class GuiState *g, U8 *name)
{
    I32 i = SavedIndex(g, name, strlen(name));

    return i < 0 ? NULL : &g->saved[i];
}

// Saves name (name_length bytes) as line (line_length bytes), replacing a command of that name.
// Returns false when 32 other commands are saved already.
static Bool SavedSet(class GuiState *g, U8 *name, I32 name_length, U8 *line, I32 line_length)
{
    I32 i = SavedIndex(g, name, name_length);

    if (i < 0 && g->saved_count == GUI_SAVED_MAX) {
        return false;
    }
    if (i < 0) {
        i = g->saved_count++;
        memcpy(g->saved[i].name, name, name_length);
        g->saved[i].name[name_length] = 0;
    }
    memcpy(g->saved[i].line, line, line_length);
    g->saved[i].line[line_length] = 0;
    return true;
}

// One line of COMMANDS.TXT, length bytes without its line feed. Returns false for a bad line.
static Bool SavedLine(class GuiState *g, U8 *text, I32 length)
{
    U8 *equals;
    I32 name_length;
    I32 line_length;
    I32 i;

    i = 0;
    while (i < length && (text[i] == ' ' || text[i] == '\r')) {
        i++;
    }
    if (i == length) {
        return true;
    }
    if (text[length - 1] == '\r') {
        length--;
    }
    equals = memchr(text, '=', length);
    if (equals == NULL) {
        return false;
    }
    name_length = equals - text;
    line_length = length - name_length - 1;
    if (!SavedNameValid(text, name_length) || line_length < 1 || line_length > GUI_CMDLINE_MAX) {
        return false;
    }
    return SavedSet(g, text, name_length, equals + 1, line_length);
}

// Reads COMMANDS.TXT at start. A file over SAVED_TEXT_MAX bytes gives its whole lines that fit.
static U0 SavedLoad(class GuiState *g)
{
    U8 path[GUI_PATH_MAX];
    I32 size;
    I32 skipped = 0;
    U8 *text = saved_text;
    U8 *limit;
    U8 *end;

    SavedPath(g, path);
    size = FileRead(path, saved_text, SAVED_TEXT_MAX);
    if (size < 0) {
        return;
    }
    limit = saved_text + (size < SAVED_TEXT_MAX ? size : SAVED_TEXT_MAX);
    while (text < limit) {
        end = memchr(text, '\n', limit - text);
        if (end == NULL && size > SAVED_TEXT_MAX) {
            break;
        }
        end = end ? end : limit;
        if (!SavedLine(g, text, end - text)) {
            skipped++;
        }
        text = end + 1;
    }
    if (skipped > 0) {
        "GUI commands skipped %d\n", skipped;
    }
}

// Copies the lines of the size bytes in saved_text to saved_out, each with a line feed, except a
// command called name. Returns the bytes copied.
static I32 SavedKeep(U8 *name, I32 size)
{
    I32 name_length = strlen(name);
    I32 length = 0;
    U8 *text = saved_text;
    U8 *limit = saved_text + size;
    U8 *end;

    while (text < limit) {
        end = memchr(text, '\n', limit - text);
        end = end ? end : limit;
        if (end - text <= name_length || text[name_length] != '=' ||
            !CompleteSame(text, name, name_length)) {
            memcpy(saved_out + length, text, end - text);
            length += end - text;
            saved_out[length++] = '\n';
        }
        text = end + 1;
    }
    return length;
}

// Rewrites COMMANDS.TXT without the command called name, then with name=line when line is not
// NULL. Returns 0, or a negative code, -3 for a file too long to rewrite whole.
static I32 SavedRewrite(class GuiState *g, U8 *name, U8 *line)
{
    U8 path[GUI_PATH_MAX];
    I32 size;
    I32 length;

    SavedPath(g, path);
    size = FileRead(path, saved_text, SAVED_TEXT_MAX);
    if (size == -1) {
        size = 0;
    }
    if (size < 0 || size > SAVED_TEXT_MAX) {
        return size < 0 ? size : -3;
    }
    length = SavedKeep(name, size);
    if (line != NULL) {
        strcpy(saved_out + length, name);
        strcat(saved_out + length, "=");
        strcat(saved_out + length, line);
        length += strlen(saved_out + length);
        saved_out[length++] = '\n';
    }
    return FileWrite(path, saved_out, length);
}

// Whether name is a built-in command's.
static Bool SavedBuiltin(U8 *name)
{
    I32 i;

    for (i = 0; CommandBuiltin(i) != NULL; i++) {
        if (strlen(CommandBuiltin(i)) == strlen(name) &&
            CompleteSame(CommandBuiltin(i), name, strlen(name))) {
            return true;
        }
    }
    return false;
}

// save NAME.
static I32 CommandSave(class GuiState *g, U8 *args)
{
    U8 *last = HistoryLast(g);
    I32 length = strlen(args);

    if (!SavedNameValid(args, length)) {
        CmdlineMessage(g, "usage: save NAME, a name of up to 40 characters", "");
    } else if (SavedBuiltin(args)) {
        CmdlineMessage(g, "save: a built-in command is called ", args);
    } else if (last == NULL) {
        CmdlineMessage(g, "save: no command to save", "");
    } else if (SavedFind(g, args) == NULL && g->saved_count == GUI_SAVED_MAX) {
        CmdlineMessage(g, "save: 32 commands are saved already", "");
    } else if (SavedRewrite(g, args, last) != 0) {
        CmdlineMessage(g, "save: cannot write COMMANDS.TXT", "");
    } else {
        SavedSet(g, args, length, last, strlen(last));
        CmdlineMessage(g, "saved ", args);
        return COMMAND_NO_PANE;
    }
    return COMMAND_FAILED;
}

// forget NAME.
static I32 CommandForget(class GuiState *g, U8 *args)
{
    I32 i = SavedIndex(g, args, strlen(args));

    if (i < 0) {
        CmdlineMessage(g, "forget: no saved command ", args);
        return COMMAND_FAILED;
    }
    if (SavedRewrite(g, args, NULL) != 0) {
        CmdlineMessage(g, "forget: cannot write COMMANDS.TXT", "");
        return COMMAND_FAILED;
    }
    g->saved_count--;
    memmove(&g->saved[i], &g->saved[i + 1], (g->saved_count - i) * sizeof(g->saved[0]));
    CmdlineMessage(g, "forgot ", args);
    return COMMAND_NO_PANE;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
