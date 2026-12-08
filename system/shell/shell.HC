/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// The console shell (spec/abi/kernel-v1.md#shell): it prints the prompt, reads a line from the
// console and runs the command it names. The kernel runs it as /BIN/SHELL and starts it again
// whenever it ends. The commands are in files.HC, tasks.HC and monitor.HC, which this file
// includes with the shared error texts of system/include/error_text.HC, so the whole shell is one
// translation unit whose functions are all static.
#include "shell.h"
#include "files.HC"
#include "tasks.HC"
#include "monitor.HC"
#include "line_edit.HC"
#include "error_text.HC"
#include "kernel-version.h"

#define SHELL_RELEASE "0.1.0"

static U0 CmdHelp(I32 argc, U8 **argv);
static U0 CmdVersion(I32 argc, U8 **argv)
{
    "CONS-32 kernel %s\n", KernelRelease();
    "CONS-32 shell %s+%s\n", SHELL_RELEASE, CONS32_BUILD_NUMBER;
}

class Command commands[] = {
    { "help", "help [name]", "List commands or open a help page", 0, 0, &CmdHelp, true },
    { "ls", "ls [path]", "List a directory", 0, 1, &CmdLs, true },
    { "cd", "cd path", "Change directory", 1, 1, &CmdCd },
    { "cat", "cat path", "Show a file", 1, 1, &CmdCat, true },
    { "mkdir", "mkdir path", "Make a directory", 1, 1, &CmdMkdir, true },
    { "rm", "rm path", "Remove a file or empty directory", 1, 1, &CmdRm, true },
    { "run", "run path [args] [&]", "Run a program, in the background with &", 1, ARGS_MAX - 1,
      NULL },
    { "mem", "mem", "Show memory usage", 0, 0, &CmdMem, true },
    { "ver", "ver", "Show kernel and shell versions", 0, 0, &CmdVersion },
    { "ps", "ps", "List the tasks", 0, 0, &CmdPs },
    { "kill", "kill id", "Kill a task", 1, 1, &CmdKill },
    { "peek", "peek addr [count]", "Show words of RAM", 1, 2, &CmdPeek },
    { "poke", "poke addr value", "Write a word of RAM", 2, 2, &CmdPoke },
    { "sym", "sym name|addr", "Look up a symbol by name or address", 1, 1, &CmdSym },
};

#define COMMAND_COUNT (sizeof(commands) / sizeof(commands[0]))

static U0 CmdHelp(I32 argc, U8 **argv)
{
    U32 i;

    "Commands:\n";
    for (i = 0; i < COMMAND_COUNT; i++) {
        "  %-19s %s\n", commands[i].usage, commands[i].summary;
    }
    "Type a program name to run it. Use | to pass its text to another program.\n";
    "help NAME for a program's help\n";
}

// error: cannot <verb> '<path>': <what the code means>
static U0 Fail(U8 *verb, const U8 *path, I32 code)
{
    "error: cannot %s '%s': %s\n", verb, path, ErrorText(code);
}

static class Command *FindCommand(U8 *name)
{
    U32 i;

    for (i = 0; i < COMMAND_COUNT; i++) {
        if (strcmp(commands[i].name, name) == 0) {
            return &commands[i];
        }
    }
    return NULL;
}

// error: '<text>' is not <what>; usage: <the command's usage>
static U0 BadArgument(U8 *command, U8 *text, U8 *what)
{
    "error: '%s' is not %s; usage: %s\n", text, what, FindCommand(command)->usage;
}

static I32 DigitValue(U8 c)
{
    switch (c) {
    case '0' ... '9':
        return c - '0';
    case 'a' ... 'f':
        return c - 'a' + 10;
    case 'A' ... 'F':
        return c - 'A' + 10;
    }
    return -1;
}

// One to eight hex digits, after an optional 0x.
static Bool ParseHex(U8 *text, U32 *out)
{
    U32 value = 0;
    I32 digits = 0;

    if (text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
        text += 2;
    }
    for (; *text != 0; text++) {
        I32 digit = DigitValue(*text);

        if (digit < 0 || digits == 8) {
            return false;
        }
        value = value * 16 + digit;
        digits++;
    }
    *out = value;
    return digits > 0;
}

// One to nine decimal digits.
static Bool ParseDecimal(U8 *text, I32 *out)
{
    I32 value = 0;
    I32 digits = 0;

    for (; *text != 0; text++) {
        if (*text < '0' || *text > '9' || digits == 9) {
            return false;
        }
        value = value * 10 + *text - '0';
        digits++;
    }
    *out = value;
    return digits > 0;
}

static U0 Lowercase(U8 *text)
{
    for (; *text != 0; text++) {
        if (*text >= 'A' && *text <= 'Z') {
            *text += 'a' - 'A';
        }
    }
}

static class Command *LookupCommand(const U8 *name)
{
    U8 folded[LINE_MAX + 1];

    strcpy(folded, name);
    Lowercase(folded);
    return FindCommand(folded);
}

#include "parse.HC"
#include "redirect.HC"
#include "pipeline.HC"

static Bool NativeForm(class Command *command, I32 argc, U8 **argv, Bool background)
{
    return command->native_form && argc > 1 &&
           (argc - 1 > command->max_args || (argv[1][0] == '-' && argv[1][1] != 0) ||
            background);
}

static U0 Dispatch(U8 *text)
{
    class ShellLine line = {0};
    I32 count = ParseLine(text, &line);

    if (count > 1) {
        RunPipeline(&line, count, false);
        return;
    }
    I32 argc = line.stages[0].argc;
    if (count == 0 || argc == 0) {
        return;
    }
    U8 **argv = line.argv;
    Bool background = argc > 1 && line.stages[0].background;
    class Command *command = LookupCommand(argv[0]);
    if (command == NULL || NativeForm(command, argc, argv, background || line.background) ||
        (line.output != NULL && command->run == &CmdMem)) {
        if (line.output != NULL) {
            RunPipeline(&line, 1, false);
        } else {
            RunCommand(argc, argv, false, background);
        }
    } else if (argc - 1 - (command->run == NULL && background ? 1 : 0) < command->min_args) {
        "error: missing argument; usage: %s\n", command->usage;
    } else if (argc - 1 > command->max_args) {
        "error: too many arguments; usage: %s\n", command->usage;
    } else if (command->run == NULL) {
        if (line.output != NULL) {
            RunPipeline(&line, 1, true);
        } else {
            RunCommand(argc - 1, argv + 1, true, background);
        }
    } else {
        argv[0] = command->name;
        if (line.output != NULL) {
            RedirectBuiltin(&line, command, argc, argv);
        } else {
            command->run(argc, argv);
        }
    }
}

static U0 Shell()
{
    U8 line[LINE_MAX + 1];

    "CONS-32 shell. Type help for the commands.\n";
    for (;;) {
        ReadLine(line);
        Dispatch(line);
    }
}

Shell;

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
