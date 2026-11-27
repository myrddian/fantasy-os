// The console shell (spec/abi/kernel-v1.md#shell): it prints the prompt, reads a line from the
// console and runs the command it names. The kernel runs it as /BIN/SHELL and starts it again
// whenever it ends. The commands are in files.HC, tasks.HC and monitor.HC, which this file
// includes so the whole shell is one translation unit whose functions are all static.
#include "shell.h"
#include "files.HC"
#include "tasks.HC"
#include "monitor.HC"

static U0 CmdHelp(I32 argc, U8 **argv);

class Command commands[] = {
    { "help", "help", "List the commands", 0, 0, &CmdHelp },
    { "ls", "ls [path]", "List a directory", 0, 1, &CmdLs },
    { "cd", "cd path", "Change directory", 1, 1, &CmdCd },
    { "cat", "cat path", "Show a file", 1, 1, &CmdCat },
    { "mkdir", "mkdir path", "Make a directory", 1, 1, &CmdMkdir },
    { "rm", "rm path", "Remove a file or empty directory", 1, 1, &CmdRm },
    { "run", "run path [args] [&]", "Run a program, in the background with &", 1, ARGS_MAX - 1,
      &CmdRun },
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
    "Addresses and values are hex, counts and ids decimal. A bare name runs from /BIN, else /DEMO.\n";
    "run HELP NAME for a program's help\n";
}

// What a kernel error code means, for the messages.
static U8 *ErrorText(I32 code)
{
    switch (code) {
    case KERR_NOT_FOUND:
        return "not found";
    case KERR_EXISTS:
        return "already exists";
    case KERR_NO_SPACE:
        return "no space left";
    case KERR_INVALID:
        return "not valid here";
    case KERR_IO:
        return "disk error";
    case KERR_BUSY:
        return "busy";
    case KERR_TOO_MANY:
        return "too many tasks";
    case KERR_CORRUPT:
        return "corrupt data";
    case KERR_NOT_PROGRAM:
        return "not a program";
    case KERR_UNRESOLVED:
        return "it needs a symbol nobody exports";
    }
    return "unexpected error";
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

// Reads a line of printable characters into line, echoing it. Backspace edits the line, Enter
// ends it, and a character past LINE_MAX or any other control character is dropped.
static U0 ReadLine(U8 *line)
{
    I32 length = 0;

    for (;;) {
        I32 c = GetChar;

        switch (c) {
        case '\n':
        case '\r':
            "\n";
            line[length] = 0;
            return;
        case '\b':
        case 0x7F:
            if (length > 0) {
                length--;
                "\b \b";
            }
            break;
        case ' ' ... '~':
            if (length < LINE_MAX) {
                line[length++] = c;
                "%c", c;
            }
            break;
        }
    }
}

// Splits line at spaces in place. Returns the number of words and keeps the first ARGS_MAX, which
// is every word a line can hold.
static I32 Split(U8 *line, U8 **argv)
{
    I32 argc = 0;

    for (;;) {
        while (*line == ' ') {
            *line++ = 0;
        }
        if (*line == 0) {
            return argc;
        }
        if (argc < ARGS_MAX) {
            argv[argc] = line;
        }
        argc++;
        while (*line != ' ' && *line != 0) {
            line++;
        }
    }
}

static U0 Lowercase(U8 *text)
{
    for (; *text != 0; text++) {
        if (*text >= 'A' && *text <= 'Z') {
            *text += 'a' - 'A';
        }
    }
}

static U0 Dispatch(U8 *line)
{
    U8 *argv[ARGS_MAX];
    I32 argc = Split(line, argv);
    class Command *command;

    if (argc == 0) {
        return;
    }
    Lowercase(argv[0]);
    command = FindCommand(argv[0]);
    if (command == NULL) {
        "error: unknown command '%s'; type help for the list\n", argv[0];
    } else if (argc - 1 < command->min_args) {
        "error: missing argument; usage: %s\n", command->usage;
    } else if (argc - 1 > command->max_args) {
        "error: too many arguments; usage: %s\n", command->usage;
    } else {
        command->run(argc, argv);
    }
}

static U0 Shell()
{
    U8 line[LINE_MAX + 1];

    "CONS-32 shell. Type help for the commands.\n";
    for (;;) {
        "%s> ", DirCurrent;
        ReadLine(line);
        Dispatch(line);
    }
}

Shell;
