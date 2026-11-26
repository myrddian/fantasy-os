#include "kernel.h"

#include <stdlib.h>
#include <string.h>

#include "cons32.h"

/* Kernel start (spec/abi/kernel-v1.md#boot). The code at address 0 calls _start and halts with
 * its result, but _start never returns. It runs on the native default stacks, whose tops are
 * slot 63, only long enough to clear BSS, then moves onto slot 0, the idle task's, and
 * continues in boot. The kernel is built with -nostart, so this file also replaces the
 * runtime's abort, exit and abs. */

extern char __bss_start[];
extern char __bss_end[];

static uint32_t boot_context[CONTEXT_WORDS];

/* Runs on slot 0 with interrupts off. It has no return address, so it must never return. */
static void boot(void)
{
    memory_heap_init();
    cons32_console_init();
    memory_pool_init();
    symbols_init();
    info_init();
    Print("CONS-32 kernel %u\n", KERNEL_VERSION);
    KernelMain();
    Panic("KernelMain returned");
}

int _start(void)
{
    memset(__bss_start, 0, (size_t)(__bss_end - __bss_start));
    slots_fresh_context(0, &boot, 0, boot_context);
    __builtin_switch_context(0, boot_context);
    return 0;
}

/* Until tasks exist there is nothing to end but the kernel. */
void abort(void)
{
    Panic("abort");
}

void exit(int status)
{
    (void)status;
    Panic("exit");
}

int abs(int x)
{
    return x < 0 ? -x : x;
}
