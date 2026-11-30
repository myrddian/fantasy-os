/* Loads a word from 01000000, past RAM, which traps with a bus error (reason 12).
 *
 * The MCP debug test (tests/integration/kernel/debug.sh) then runs PATCHME, which must load into
 * the block BADPTR leaves. The loader (kernel/load.c) reads the file into the lowest free run of
 * pages for the file and its scratch (an eighth of the file more), takes the lowest free run for
 * the image, then frees the file's run. PATCHME lands where BADPTR did when both take the same
 * number of pages for each. Both link the same C library and their own code differs by a few
 * hundred bytes, so both carry this same 2 KiB of data, which puts each file with its scratch
 * near the middle of 4 pages and each image near the middle of 3, as far as a page from any
 * boundary either way (tests/kernel/programs/patchme.HC has the same pad). */

unsigned char badptr_pad[2048] = { 1 };

int main(void)
{
    return *(volatile int *)0x01000000;
}
