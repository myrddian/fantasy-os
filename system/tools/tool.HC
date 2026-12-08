/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// The tools' shared helpers (ADR 0015): error and usage lines in the shell's wording, options,
// directory listings and whole files; path.HC holds the path helpers. Each tool is one program
// and one translation unit that includes these files, so every helper is static and no tool
// exports a name.
#ifndef TOOL_HC
#define TOOL_HC

#include <cons32.h>
#include <kernel.h>
#include <stdlib.h>
#include <string.h>
#include "error_text.HC"

#define TOOL_PATH_MAX 256 // a canonical path's 255 bytes and its NUL (spec/abi/kernel-v1.md)
#define TOOL_LIST_FIRST 1024
#define TOOL_LIST_MOST 1048576

// error: cannot <verb> '<path>': <text>
static U0 ToolFailText(U8 *verb, const U8 *path, U8 *text)
{
    "error: cannot %s '%s': %s\n", verb, path, text;
}

// error: cannot <verb> '<path>': <what the code means>
static U0 ToolFail(U8 *verb, const U8 *path, I32 code)
{
    ToolFailText(verb, path, ErrorText(code));
}

// error: cannot <verb> '<path>': same file as '<other>'
static U0 ToolFailSame(U8 *verb, const U8 *path, const U8 *other)
{
    "error: cannot %s '%s': same file as '%s'\n", verb, path, other;
}

// usage: <name and arguments>. Returns 1, the exit code of a usage error.
static I32 ToolUsage(U8 *text)
{
    "usage: %s\n", text;
    return 1;
}

// Reads the options before the operands: each word that starts with - and is not - alone holds
// option letters, and -- ends them. Sets bit i of flags for letters[i]. Returns the index of the
// first operand, or -1 for a letter that letters does not hold.
static I32 ToolOptions(I32 argc, U8 **argv, U8 *letters, U32 *flags)
{
    I32 i;

    *flags = 0;
    for (i = 1; i < argc; i++) {
        U8 *c = argv[i];

        if (c[0] != '-' || c[1] == 0) {
            return i;
        }
        if (strcmp(c, "--") == 0) {
            return i + 1;
        }
        for (c++; *c != 0; c++) {
            U8 *at = strchr(letters, *c);

            if (at == NULL) {
                return -1;
            }
            *flags |= 1u << (at - letters);
        }
    }
    return argc;
}

// Lists a directory into a new buffer, which the caller frees. A listing that does not fit (-3)
// is tried again in a buffer twice the size. Returns the entry count or a negative code.
static I32 ToolList(const U8 *path, U8 **out)
{
    U32 size;

    for (size = TOOL_LIST_FIRST; size <= TOOL_LIST_MOST; size *= 2) {
        U8 *buf = malloc(size);
        I32 result;

        if (buf == NULL) {
            return KERR_NO_SPACE;
        }
        result = DirList(path, buf, size);
        if (result >= 0) {
            *out = buf;
            return result;
        }
        free(buf);
        if (result != KERR_NO_SPACE) {
            return result;
        }
    }
    return KERR_NO_SPACE;
}

// Takes the next entry of a listing that ToolList made, from *cursor on, in place: ends its name
// and drops the / after a directory's. Returns the name, or NULL after the last entry.
static U8 *ToolEntry(U8 **cursor, Bool *is_dir)
{
    U8 *name = *cursor;
    U8 *end = strchr(name, '\n');

    if (end == NULL) {
        return NULL;
    }
    *end = 0;
    *cursor = end + 1;
    *is_dir = end > name && end[-1] == '/';
    if (*is_dir) {
        end[-1] = 0;
    }
    return name;
}

// Reads a whole file into a new buffer with a NUL after its bytes, which the caller frees. A file
// that grows between FileSize and FileRead is read again, at most four times in all. Returns 0
// or a negative code.
static I32 ToolReadAll(const U8 *path, U8 **out, U32 *size)
{
    I32 want = FileSize(path);
    I32 tries;

    for (tries = 0; tries < 4 && want >= 0; tries++) {
        U8 *buf = malloc(want + 1);
        I32 got;

        if (buf == NULL) {
            return KERR_NO_SPACE;
        }
        got = FileRead(path, buf, want);
        if (got >= 0 && got <= want) {
            buf[got] = 0;
            *out = buf;
            *size = got;
            return 0;
        }
        free(buf);
        want = got;
    }
    return want < 0 ? want : KERR_BUSY;
}

static Bool ToolIsDir(const U8 *path)
{
    KFileStat stat;

    return FileStat(path, &stat) == 0 && stat.is_dir;
}

// Parses a decimal or 0x hex number into *value. Returns false for no digits, a stray byte or a
// number past 32 bits.
static Bool ToolNumber(const U8 *text, U32 *value)
{
    U32 base = 10;
    U32 result = 0;

    if (text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
        base = 16;
        text += 2;
    }
    if (*text == 0) {
        return false;
    }
    for (; *text != 0; text++) {
        U32 digit;
        U32 c = *text;

        if (c >= '0' && c <= '9') {
            digit = c - '0';
        } else if (base == 16 && c >= 'a' && c <= 'f') {
            digit = c - 'a' + 10;
        } else if (base == 16 && c >= 'A' && c <= 'F') {
            digit = c - 'A' + 10;
        } else {
            return false;
        }
        if (result > (0xFFFFFFFFu - digit) / base) {
            return false;
        }
        result = result * base + digit;
    }
    *value = result;
    return true;
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
