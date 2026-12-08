/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// The shell's shared declarations (spec/abi/kernel-v1.md#shell). The shell is one program object
// and one translation unit: shell.HC includes files.HC, tasks.HC and monitor.HC, so every helper
// can be static. A global function would be exported into the system symbol table and clash with
// a program that defines the same name. It reaches the kernel only through its exports.
#ifndef SHELL_H
#define SHELL_H

#include <cons32.h>
#include <kernel.h>
#include <stdlib.h>
#include <string.h>

#define LINE_MAX 512
#define ARGS_MAX (LINE_MAX / 2 + 1) // every word a line can hold

class Command {
    U8 *name; // lowercase; commands are matched case-insensitively
    U8 *usage;
    U8 *summary;
    I32 min_args;
    I32 max_args;
    U0 (*run)(I32 argc, U8 **argv);
    Bool native_form; // Options and operands beyond the built-in form use the packaged program.
};

// shell.HC: errors and arguments.
static U0 Fail(U8 *verb, const U8 *path, I32 code);
static U0 BadArgument(U8 *command, U8 *text, U8 *what);
static Bool ParseHex(U8 *text, U32 *out);
static Bool ParseDecimal(U8 *text, I32 *out);

// files.HC
static U0 CmdLs(I32 argc, U8 **argv);
static U0 CmdCd(I32 argc, U8 **argv);
static U0 CmdCat(I32 argc, U8 **argv);
static U0 CmdMkdir(I32 argc, U8 **argv);
static U0 CmdRm(I32 argc, U8 **argv);

// tasks.HC
static U0 CmdPs(I32 argc, U8 **argv);
static U0 CmdKill(I32 argc, U8 **argv);

// monitor.HC
static U0 CmdPeek(I32 argc, U8 **argv);
static U0 CmdPoke(I32 argc, U8 **argv);
static U0 CmdSym(I32 argc, U8 **argv);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
