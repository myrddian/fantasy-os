// PATCHME, for the MCP end-to-end test: it prints the value and address of a word in its .data,
// waits for a key with GetChar, then prints the value again, so a debugger can patch the word with
// memory_write while it waits.
#include <kernel.h>

volatile U32 value = 0x1234;

"PATCHME value %08x at %08x\n", value, &value;
GetChar;
"PATCHME value %08x\n", value;

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
