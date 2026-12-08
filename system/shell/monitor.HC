/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// The monitor commands: peek and poke words of RAM, and look up symbols. The shell shares one
// address space with the kernel and every program, so peek and poke reach RAM directly, after a
// check that the words lie in RAM: the device range has side effects and past it is a bus error.
// RAM ends at the size the RAM_SIZE register reports (spec/abi/kernel-v2.md#memory-map).
#include "shell.h"

#define RAM_END (*CONS32_RAM_SIZE)
#define PEEK_MOST 256
#define WORDS_PER_LINE 4

// Whether count words from address are aligned and lie in RAM, saying why not.
static Bool InRam(U32 address, U32 count)
{
    if (address % 4 != 0) {
        "error: address %08x is not word aligned\n", address;
        return false;
    }
    if (address >= RAM_END || count > (RAM_END - address) / 4) {
        "error: address %08x is outside RAM (00000000 to %08x)\n", address, RAM_END - 1;
        return false;
    }
    return true;
}

static U0 CmdPeek(I32 argc, U8 **argv)
{
    U32 address;
    I32 count = 1;
    I32 i;

    if (!ParseHex(argv[1], &address)) {
        BadArgument(argv[0], argv[1], "a hex address");
        return;
    }
    if (argc > 2 && (!ParseDecimal(argv[2], &count) || count < 1 || count > PEEK_MOST)) {
        BadArgument(argv[0], argv[2], "a count from 1 to 256");
        return;
    }
    if (!InRam(address, count)) {
        return;
    }
    for (i = 0; i < count; i++) {
        if (i % WORDS_PER_LINE == 0) {
            "%08x:", address + 4 * i;
        }
        " %08x", *(volatile U32 *)(address + 4 * i);
        if (i % WORDS_PER_LINE == WORDS_PER_LINE - 1 || i == count - 1) {
            "\n";
        }
    }
}

static U0 CmdPoke(I32 argc, U8 **argv)
{
    U32 address;
    U32 value;

    if (!ParseHex(argv[1], &address)) {
        BadArgument(argv[0], argv[1], "a hex address");
        return;
    }
    if (!ParseHex(argv[2], &value)) {
        BadArgument(argv[0], argv[2], "a hex value");
        return;
    }
    if (InRam(address, 1)) {
        *(volatile U32 *)address = value;
    }
}

// sym name shows the shim address of an exported name. sym addr, written with a leading digit,
// shows the symbol the address belongs to as name+offset, the offset in decimal bytes.
static U0 CmdSym(I32 argc, U8 **argv)
{
    U8 *text = argv[1];
    const U8 *name;
    U32 address;
    U32 offset;

    if (text[0] < '0' || text[0] > '9') {
        address = SymLookup(text);
        if (address == 0) {
            "error: no symbol '%s'\n", text;
        } else {
            "%s %08x\n", text, address;
        }
        return;
    }
    if (!ParseHex(text, &address)) {
        BadArgument(argv[0], text, "a name or a hex address");
        return;
    }
    name = SymName(address, &offset);
    if (name == NULL) {
        "error: no symbol at %08x\n", address;
    } else {
        "%s+%u\n", name, offset;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
