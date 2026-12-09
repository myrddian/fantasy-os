/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// The file commands: cd, cat, mkdir and rm. Paths are absolute or relative to the shell's
// current directory, as the kernel resolves them.
#include "shell.h"

static U0 CmdCd(I32 argc, U8 **argv)
{
    I32 result = DirChange(argv[1]);

    if (result < 0) {
        Fail("change to", argv[1], result);
    }
}

// Shows a file's bytes as they are, and ends the last line if the file does not. A file that
// grew since FileSize shows only the bytes that fit.
static U0 CmdCat(I32 argc, U8 **argv)
{
    I32 size = FileSize(argv[1]);
    I32 read;
    U8 *buf;
    I32 i;

    if (size < 0) {
        Fail("show", argv[1], size);
        return;
    }
    buf = malloc(size + 1);
    if (buf == NULL) {
        Fail("show", argv[1], KERR_NO_SPACE);
        return;
    }
    read = FileRead(argv[1], buf, size);
    if (read < 0) {
        Fail("show", argv[1], read);
    }
    if (read > size) {
        read = size;
    }
    for (i = 0; i < read; i++) {
        cons32_putc(buf[i]);
    }
    if (read > 0 && buf[read - 1] != '\n') {
        "\n";
    }
    free(buf);
}

static U0 CmdMkdir(I32 argc, U8 **argv)
{
    I32 result = DirMake(argv[1]);

    if (result < 0) {
        Fail("make", argv[1], result);
    }
}

static U0 CmdRm(I32 argc, U8 **argv)
{
    I32 result = FileDelete(argv[1]);

    if (result < 0) {
        Fail("remove", argv[1], result);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
