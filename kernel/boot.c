#include "kernel.h"

#include <stdlib.h>
#include <string.h>

#include "cons32.h"

/* Kernel start (spec/abi/kernel-v1.md#boot). The code at address 0 calls _start and halts with
 * its result, but _start never returns: KernelMain idles, runs the shell or halts. The kernel is
 * built with -nostart, so this file also replaces the runtime's abort, exit and abs. */

extern char __bss_start[];
extern char __bss_end[];

int _start(void)
{
    memset(__bss_start, 0, (size_t)(__bss_end - __bss_start));
    memory_heap_init();
    cons32_console_init();
    memory_pool_init();
    symbols_init();
    info_init();
    Print("CONS-32 kernel %u\n", KERNEL_VERSION);
    KernelMain();
    Panic((uint8_t *)"KernelMain returned");
    return 0;
}

/* Until tasks exist there is nothing to end but the kernel. */
void abort(void)
{
    Panic((uint8_t *)"abort");
}

void exit(int status)
{
    (void)status;
    Panic((uint8_t *)"exit");
}

int abs(int x)
{
    return x < 0 ? -x : x;
}
