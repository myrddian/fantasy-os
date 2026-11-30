/* Loads a word from 01000000, past RAM, which traps with a bus error (reason 12).
 *
 * The MCP debug test (tests/integration/kernel/debug.sh) then runs PATCHME, which must load into
 * the block BADPTR leaves, so BADPTR's image must be no smaller than PATCHME's. Both link the same
 * C library and their own code is a few words, so the two differ by tens of bytes either way as
 * the compiler's output changes; the 1 KiB of data below keeps BADPTR's the larger. */

unsigned char badptr_pad[1024] = { 1 };

int main(void)
{
    return *(volatile int *)0x01000000;
}
