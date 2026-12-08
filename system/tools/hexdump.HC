/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// hexdump [-r] [-s OFFSET] [-n COUNT] FILE inspects ELF objects or prints raw bytes.
// The raw view shows 16 bytes to a line: the 8-digit hex offset,
// the bytes in hex with an extra space after the eighth, then the printable ASCII between bars.
// A short last line is padded so the bars line up. OFFSET and COUNT are decimal or 0x hex. It
// reads the file in pieces of HEXDUMP_PIECE bytes, so a large file needs no large buffer.
#include "tool.HC"
#include "path.HC"

#define HEXDUMP_USAGE "hexdump [-r] [-s OFFSET] [-n COUNT] FILE"
#define HEXDUMP_ELF_USAGE "hexdump sections|symbols|relocations [--from INDEX] FILE"
#define HEXDUMP_PIECE 4096 // a multiple of 16, so only the last line of a dump can be short
#define HEXDUMP_LINE 80

I32 HexdumpElf(const U8 *path);
I32 HexdumpElfTable(const U8 *path, const U8 *view, U32 start, Bool records);

static U32 HexDigit(U32 value)
{
    return "0123456789abcdef"[value & 15];
}

// Prints one line for the count bytes (1 to 16) at bytes, which stand at offset in the file.
static U0 HexdumpLine(U32 offset, const U8 *bytes, U32 count)
{
    U8 line[HEXDUMP_LINE];
    U32 at = 0;
    U32 i;

    for (i = 8; i > 0; i--) {
        line[at++] = HexDigit(offset >> ((i - 1) * 4));
    }
    line[at++] = ' ';
    for (i = 0; i < 16; i++) {
        line[at++] = ' ';
        if (i == 8) {
            line[at++] = ' ';
        }
        if (i < count) {
            line[at++] = HexDigit(bytes[i] >> 4);
            line[at++] = HexDigit(bytes[i]);
        } else {
            line[at++] = ' ';
            line[at++] = ' ';
        }
    }
    line[at++] = ' ';
    line[at++] = ' ';
    line[at++] = '|';
    for (i = 0; i < count; i++) {
        line[at++] = bytes[i] >= 0x20 && bytes[i] <= 0x7E ? bytes[i] : '.';
    }
    line[at++] = '|';
    line[at] = 0;
    "%s\n", line;
}

// Dumps count bytes of path from offset on, fewer when the file ends first. Returns 0 or 1.
static I32 Hexdump(const U8 *path, U32 offset, U32 count, Bool raw)
{
    U8 piece[HEXDUMP_PIECE];
    I32 size = FileSize(path);

    if (size < 0) {
        ToolFail("read", path, size);
        return 1;
    }
    if (!raw && size >= 4) {
        I32 got = FileReadAt(path, piece, 4, 0);

        if (got < 4) {
            ToolFail("read", path, got < 0 ? got : KERR_BUSY);
            return 1;
        }
        if (memcmp(piece, "\x7f" "ELF", 4) == 0) {
            return HexdumpElf(path);
        }
    }
    if (offset >= size) {
        return 0;
    }
    if (count > size - offset) {
        count = size - offset;
    }
    while (count > 0) {
        U32 want = count < HEXDUMP_PIECE ? count : HEXDUMP_PIECE;
        I32 got = FileReadAt(path, piece, want, offset);
        U32 i;

        if (got < 0 || got < offset + want) { // a file that shrank must not dump stale bytes
            ToolFail("read", path, got < 0 ? got : KERR_BUSY);
            return 1;
        }
        for (i = 0; i < want; i += 16) {
            HexdumpLine(offset + i, piece + i, want - i < 16 ? want - i : 16);
        }
        offset += want;
        count -= want;
    }
    return 0;
}

I32 main(I32 argc, U8 **argv)
{
    U32 offset = 0;
    U32 count = 0xFFFFFFFFu;
    Bool raw = false;
    Bool records = false, selected = false;
    const U8 *view = NULL;
    U32 start = 0;
    I32 i = 1;

    for (; i < argc; i++) {
        if (view == NULL && i + 1 < argc &&
            (strcmp(argv[i], "sections") == 0 || strcmp(argv[i], "symbols") == 0 ||
             strcmp(argv[i], "relocations") == 0)) {
            view = argv[i];
            continue;
        }
        if (argv[i][0] != '-' || argv[i][1] == 0) {
            break;
        }
        if (strcmp(argv[i], "--") == 0) {
            i++;
            break;
        }
        if (strcmp(argv[i], "-r") == 0) {
            raw = true;
            continue;
        }
        if (strcmp(argv[i], "--records") == 0) {
            records = true;
            continue;
        }
        if (view == NULL && strcmp(argv[i], "--elf") == 0 && i + 1 < argc) {
            view = argv[++i];
            continue;
        }
        if (strcmp(argv[i], "--from") == 0 && i + 1 < argc && ToolNumber(argv[i + 1], &start)) {
            selected = true;
            i++;
            continue;
        }
        if (i + 1 >= argc || (strcmp(argv[i], "-s") != 0 && strcmp(argv[i], "-n") != 0) ||
            !ToolNumber(argv[i + 1], argv[i][1] == 's' ? &offset : &count)) {
            return ToolUsage(HEXDUMP_USAGE);
        }
        raw = true;
        i++;
    }
    if (argc - i != 1) {
        return ToolUsage(HEXDUMP_USAGE);
    }
    ToolTrim(argv[i]);
    if (view != NULL || records || selected) {
        if (view == NULL || raw) {
            return ToolUsage(HEXDUMP_ELF_USAGE);
        }
        return HexdumpElfTable(argv[i], view, start, records);
    }
    return Hexdump(argv[i], offset, count, raw);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
