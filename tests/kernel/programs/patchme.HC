// PATCHME, for the MCP end-to-end test: it prints the value and address of a word in its .data,
// waits for a key with GetChar, then prints the value again, so a debugger can patch the word with
// memory_write while it waits.
#include <kernel.h>

volatile U32 value = 0x1234;
// The same 2 KiB as BADPTR's pad (tests/kernel/programs/badptr.c), so PATCHME takes as many pages
// as BADPTR and loads into the block BADPTR leaves.
U8 patchme_pad[2048] = { 1 };

"PATCHME value %08x at %08x\n", value, &value;
GetChar;
"PATCHME value %08x\n", value;
