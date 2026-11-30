/* Loads a word from 01000000, past RAM, which traps with a bus error (reason 12).
 *
 * The MCP debug test (tests/integration/kernel/debug.sh) then runs PATCHME, which must load into
 * the block BADPTR leaves: the block allocator takes the lowest free run that fits, so BADPTR must
 * not fit a lower hole that PATCHME does not, and its freed block must fit PATCHME. Both link the
 * same C library and their own code is a few words, so their images differ by tens of bytes
 * either way as the compiler's output changes. The 1 KiB of data below keeps BADPTR the larger,
 * so any hole below that BADPTR skips PATCHME skips too, and BADPTR's block holds PATCHME. */

unsigned char badptr_pad[1024] = { 1 };

int main(void)
{
    return *(volatile int *)0x01000000;
}
