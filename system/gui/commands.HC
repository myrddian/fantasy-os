/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// The command line's commands (GUI plan G2 Tasks 3 and 4). A line is a name and its arguments,
// split at blanks, with no quoting. The name is looked up in this order:
// 1. the built-ins, a table that later tasks add rows to:
//      split        splits the focused pane and opens SHELL in the new half
//      close        closes the focused pane, ending its program and the tasks it started
//      frame NAME   shows that frame, making it if new
//      save NAME    saves the last command line as NAME (saved.HC)
//      forget NAME  removes the saved command NAME (saved.HC)
//      held         lists the held full-screen programs (fullscreen.HC)
//      resume ID    gives the held program ID the screen again (fullscreen.HC)
//      pixels W H COMMAND  runs COMMAND in a new pixel pane of W x H pixels (pixel_pane.HC)
//      scene COMMAND       runs COMMAND in a new scene pane, leasing it the scene engine
//                          (scene_pane.HC)
//      theme NAME   switches to the theme in /SYS/THEMES/NAME.THM, or keeps the current one and
//                   shows cannot load theme: NAME when it does not load (look.HC)
// 2. the saved commands (saved.HC), which win over a program of the same name: the saved line,
//    then the line's arguments, runs in place of the line, once, without a saved-command lookup;
// 3. a program: a name with a / is a path, used as it is; a bare name tries /BIN/NAME, /DEMO/NAME
//    and /HOME/<user>/BIN/NAME, in that order, in upper case (names compare case-insensitively).
//    It runs with the arguments in a new pane, split from the focused one along its longer side,
//    which gets the focus: a pixel pane when /SYS/PIXELS.TXT lists it, else a text pane. The pane
//    keeps its output, with done N in its title, once it ends.
// Anything else shows not found: NAME.

class GuiCommand {
    U8 *name;
    I32 (*run)(class GuiState *g, U8 *args); // the new pane, COMMAND_NO_PANE or COMMAND_FAILED
};

static I32 CommandSplit(class GuiState *g, U8 *args)
{
    I32 pane = PaneSplit(g, g->focus >= 0 ? &g->panes[g->focus] : NULL, GUI_SHELL, NULL);

    if (pane < 0) {
        return COMMAND_FAILED;
    }
    FocusSet(g, pane);
    return pane;
}

static I32 CommandClose(class GuiState *g, U8 *args)
{
    if (g->focus >= 0) {
        PaneClose(g, g->focus);
    }
    return COMMAND_NO_PANE;
}

static I32 CommandFrame(class GuiState *g, U8 *args)
{
    if (!*args || strlen(args) > GUI_NAME_MAX || strchr(args, ' ')) {
        CmdlineMessage(g, "usage: frame NAME, a name of up to 40 characters", "");
        return COMMAND_FAILED;
    }
    FrameSwitch(g, args);
    return COMMAND_NO_PANE;
}

static I32 CommandTheme(class GuiState *g, U8 *args)
{
    if (!*args || strlen(args) > GUI_NAME_MAX - 4 || strchr(args, ' ') || strchr(args, '/')) {
        CmdlineMessage(g, "usage: theme NAME, a name of up to 36 characters", "");
        return COMMAND_FAILED;
    }
    if (ThemeSwitch(g, args) != 0) {
        CmdlineMessage(g, "cannot load theme: ", args);
        return COMMAND_FAILED;
    }
    return COMMAND_NO_PANE;
}

#define GUI_COMMANDS 10

static class GuiCommand gui_commands[GUI_COMMANDS] = {
    {"split", &CommandSplit},
    {"close", &CommandClose},
    {"frame", &CommandFrame},
    {"save", &CommandSave},
    {"forget", &CommandForget},
    {"held", &CommandHeld},
    {"resume", &CommandResume},
    {"pixels", &CommandPixels},
    {"scene", &CommandScene},
    {"theme", &CommandTheme},
};

// The name of built-in number i, or NULL past the last, for completion and save.
static U8 *CommandBuiltin(I32 i)
{
    return i >= 0 && i < GUI_COMMANDS ? gui_commands[i].name : NULL;
}

// Splits line in place: returns its first word, or NULL for a blank line, and points args at the
// rest, from its first non-blank, without trailing blanks.
static U8 *CommandWords(U8 *line, U8 **args)
{
    U8 *end = line + strlen(line);
    U8 *rest;

    while (end > line && end[-1] == ' ') {
        *--end = 0;
    }
    while (*line == ' ') {
        line++;
    }
    if (!*line) {
        return NULL;
    }
    rest = line;
    while (*rest && *rest != ' ') {
        rest++;
    }
    if (*rest) {
        *rest++ = 0;
    }
    while (*rest == ' ') {
        rest++;
    }
    *args = rest;
    return line;
}

// Whether path names a file, so a program to run.
static Bool CommandFile(U8 *path)
{
    KFileStat stat;

    return FileStat(path, &stat) == 0 && !stat.is_dir;
}

// Finds the program that name runs and writes its path to path. Returns whether there is one.
static Bool CommandProgram(class GuiState *g, U8 *name, U8 *path)
{
    U8 bin[GUI_PATH_MAX];
    U8 *dirs[3];
    I32 length = strlen(name);
    I32 i;
    I32 j;

    if (strchr(name, '/')) {
        if (length >= GUI_PATH_MAX) {
            return false;
        }
        strcpy(path, name);
        return CommandFile(path);
    }
    strcpy(bin, g->home);
    strcat(bin, "/BIN/");
    dirs[0] = "/BIN/";
    dirs[1] = "/DEMO/";
    dirs[2] = bin;
    for (i = 0; i < 3; i++) {
        if (strlen(dirs[i]) + length >= GUI_PATH_MAX) {
            continue;
        }
        strcpy(path, dirs[i]);
        for (j = 0; j <= length; j++) {
            path[strlen(dirs[i]) + j] = name[j] >= 'a' && name[j] <= 'z' ? name[j] - 32 : name[j];
        }
        if (CommandFile(path)) {
            return true;
        }
    }
    return false;
}

// Runs path with args in a new pane split from the focused one, which gets the focus. The pane is
// of the kind g->opening names, or a pixel pane of the listed size when it names a text pane and
// /SYS/PIXELS.TXT lists path.
static I32 CommandOpen(class GuiState *g, U8 *path, U8 *args)
{
    class Pane *focused = g->focus >= 0 ? &g->panes[g->focus] : NULL;
    I32 pane;

    if (g->opening.kind == PANE_TEXT) {
        PixelsListed(path, &g->opening);
    }
    pane = PaneSplit(g, focused, path, *args ? args : NULL);
    g->opening.kind = PANE_TEXT;

    if (pane < 0) {
        CmdlineMessage(g, "no room for a pane: ", path);
        return COMMAND_FAILED;
    }
    FocusSet(g, pane);
    return pane;
}

// Runs text, looking its name up in the saved commands when saved is set.
static I32 CommandLine(class GuiState *g, U8 *text, Bool saved)
{
    U8 line[2 * GUI_CMDLINE_MAX + 2];
    U8 expanded[2 * GUI_CMDLINE_MAX + 2];
    U8 path[GUI_PATH_MAX];
    class GuiSaved *command;
    U8 *name;
    U8 *args;
    I32 i;

    strncpy(line, text, 2 * GUI_CMDLINE_MAX + 1);
    line[2 * GUI_CMDLINE_MAX + 1] = 0;
    name = CommandWords(line, &args);
    if (name == NULL) {
        return COMMAND_NO_PANE;
    }
    for (i = 0; i < GUI_COMMANDS; i++) {
        if (strcmp(gui_commands[i].name, name) == 0) {
            return gui_commands[i].run(g, args);
        }
    }
    command = saved ? SavedFind(g, name) : NULL;
    if (command != NULL) {
        strcpy(expanded, command->line);
        if (*args && strlen(expanded) + 1 + strlen(args) < sizeof(expanded)) {
            strcat(expanded, " ");
            strcat(expanded, args);
        }
        return CommandLine(g, expanded, false);
    }
    if (CommandProgram(g, name, path)) {
        return CommandOpen(g, path, args);
    }
    CmdlineMessage(g, "not found: ", name);
    return COMMAND_NOT_FOUND;
}

// Runs a command line (at most 100 characters): a built-in, a saved command or a program. Returns
// the new pane's number, or COMMAND_NO_PANE, COMMAND_NOT_FOUND or COMMAND_FAILED.
static I32 CommandRun(class GuiState *g, U8 *line)
{
    return CommandLine(g, line, true);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
