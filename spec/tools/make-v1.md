<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# make v1

`make` rebuilds programs from a `MAKEFILE` on CONS-32 and on the host ([ADR 0015](../../docs/adr/0015-system-utilities.md#the-compiler-and-the-build-tools)). It is written in the compiler's C subset in `tools/make/` and reaches the host only through `compiler/sys.h`, so one source builds `build/cons32-make` for the Mac and `/BIN/MAKE` for the system disk. `/BIN/MAKE` asks the loader for 32 heap pages ([programs](../abi/kernel-v1.md#programs)).

## Command line

```text
make [-f FILE] [TARGET]
```

`FILE` is read instead of `MAKEFILE`, relative to the current directory unless it starts with `/`. `TARGET` is built instead of the default target, the first target of the first rule. Any other option, a second target or a `-f` without a file is a usage error. `make` exits with status 0 when every target it needed is up to date or was rebuilt, and 1 on any error.

## Syntax

The file is read line by line. A line ends at a newline, and a carriage return before it is dropped.

- **Comments.** `#` starts a comment that runs to the end of the line, in every kind of line, commands included. There is no escape for `#`.
- **Blank lines,** and lines holding only spaces, tabs or a comment, are ignored. They do not end a rule.
- **Variables.** `NAME = value` defines NAME. NAME is one or more of `A`–`Z`, `a`–`z`, `0`–`9`, `_` and `.`, and spaces around it and around the value are dropped. The value is expanded when the line is read, so `OBJS = $(OBJS) more.o` appends. A later definition replaces the value for the lines after it.
- **Expansion.** `$(NAME)` is replaced by NAME's value in every line read after its definition: in variable values, in rule lines and in commands. `$$` is one `$`. A `$(NAME)` of a name not yet defined, an unterminated `$(`, and a `$` followed by anything else are errors.
- **Rules.** A line that is not a command and has a `:` before any `=` starts a rule, `target… : dep…`, after expansion. Targets and dependencies are words separated by spaces and tabs. A rule needs at least one target, and the dependencies may be empty. Each target of a rule gets the rule's dependencies and commands. A target named by two rules is an error. Target names are compared byte for byte, so on CONS-32, where file names are found without regard to case, `hello.o` and `HELLO.O` are two targets that name one file: a `MAKEFILE` spells each file one way.
- **Commands.** A line that starts with a tab is a command of the rule above it. A line that starts with a space while a rule takes commands, after it and before any definition, is the error `commands start with a tab`, rather than a rule or a definition. A definition or a new rule ends the rule's commands, so a command line before any rule or after a definition is the error `command outside a rule`. A command is a program and its arguments, split at runs of spaces and tabs after expansion, and run directly: there is no shell, no quoting, no redirection and no pattern or suffix rules. A command that expands to no words is dropped.
- **Other lines** that are neither a definition nor a rule are errors.

## Running commands

A command's first word names the program.

- **On CONS-32** a word with a `/` is a path, relative to the current directory unless it starts with `/`. A bare name is looked up as the shell looks it up ([program lookup](../abi/kernel-v1.md#shell)): `/BIN/NAME`, then `/DEMO/NAME`. The program runs with `TaskRunWith`, at the priority `make` runs at, with heap 0 so that its own heap request applies, and with the other words joined by single spaces as its arguments. `make` waits for it with `TaskWait` and takes the task's exit code as the command's status.
- **On the host** a bare name is looked up in `PATH`, as `posix_spawnp` does, and a word with a `/` is a path. This is the one difference between the two: host tests can therefore run small helper programs from `PATH`. The status is the exit status, or 128 plus the signal number for a program ended by a signal.

A program runs in `make`'s current directory, which on CONS-32 a task inherits from its parent, so relative paths in commands and in the `MAKEFILE` mean the same thing.

## Rebuilding

`make` builds the requested target. To build a target it first builds each of its dependencies that is a target, in order, and then decides:

- A dependency that is neither a target nor an existing file is an error that names both: `make: no rule to make 'DEP', needed by 'TARGET'`.
- The target is **out of date** when its file is missing, when a dependency's stamp is strictly greater than the target's, or when a dependency is a target that was out of date in this run. A dependency target with no file after its commands counts as out of date, so it always rebuilds what depends on it.
- An out-of-date target's commands run in order. A target that is up to date runs nothing.

Each target is built at most once per run: a target that two others depend on is decided once. A target that depends on itself, directly or through others, is an error: `make: dependency cycle: A -> B -> A`, from the first target of the cycle that `make` reached back to it. Nothing runs after a cycle is found.

A target whose commands succeed without creating its file is not an error. It works as a phony target: it is out of date on every run, so its commands run every time it is needed.

**Stamps.** On CONS-32 a file's stamp is its [FAT v2 change stamp](../disk/fat-v2.md), which every write raises. On the host it is the file's modification time in seconds, truncated to 32 bits, so host tests set distinct times with `touch -t` and never depend on timestamp resolution.

**Requested target.** A `TARGET` that is not a rule's target but names an existing file is up to date. One that names neither is the error `make: no rule to make 'TARGET'`.

## Output

Output is deterministic: it holds no times, addresses or paths other than the words of the `MAKEFILE` and the command line.

- Before each command runs, `make` writes it to standard output (the console on CONS-32), exactly as expanded, with its words joined by single spaces and a newline.
- When no command runs in the whole run, it writes `make: 'TARGET' is up to date.` for the requested target.
- Errors go to the diagnostic stream (standard error on the host and the console on CONS-32) as one line starting `make: `, and `make` exits 1. A file error carries the file and line: `make: MAKEFILE:3: undefined variable 'CC'`. A file that cannot be read is `make: cannot read 'FILE'`, and one without a rule `make: FILE: no targets`. A usage error prints `usage: make [-f FILE] [TARGET]`.
- **Failure.** The first command that exits nonzero stops `make` with `make: TARGET: command failed (N)`, N in decimal. A program that cannot be started at all, missing or not a program, stops it with `make: TARGET: cannot run 'PROGRAM'`. On CONS-32 the line before it names the `TaskRunWith` error, such as `TaskRunWith ./hello.c: -9 (not a program)` or `TaskRunWith /BIN/CC: -3 (no room)`; a program found in neither `/BIN` nor `/DEMO` has no such line. No later command or target runs.

## Limits

These limits are fixed, and exceeding any of them is an error that names it, never a silent truncation.

| Limit | Value | Message |
| --- | --- | --- |
| Bytes in a line of the file, without its newline | 1,024 | `make: FILE:N: line longer than 1024 bytes` |
| Bytes in a line after expansion | 4,096 | `make: FILE:N: line longer than 4096 bytes after expansion` |
| Variables | 64 | `make: FILE:N: more than 64 variables` |
| Rules | 256 | `make: FILE:N: more than 256 rules` |
| Targets | 256 | `make: FILE:N: more than 256 targets` |
| Dependencies of one rule | 128 | `make: FILE:N: more than 128 dependencies` |
| Commands of one rule | 32 | `make: FILE:N: more than 32 commands` |
| Words in one command | 128 | `make: FILE:N: more than 128 words` |

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
