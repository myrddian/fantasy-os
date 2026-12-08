/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "kernel.h"

#include <stdlib.h>

#include "cons32.h"
#include "fs.h"
#include "vcon.h"

/* Kernel start (spec/abi/kernel-v2.md#boot). The boot stage places the kernel object with its BSS
 * cleared and calls its __cc_entry, which calls _start and halts with its result, but _start
 * never returns. It runs on the native default stacks, slot 63, only long enough to fill the null
 * page and move onto slot 0, the idle task's, and continues in boot, which becomes the idle
 * task. The boot stage's pages at the bottom of RAM are dead by then. The kernel is built with
 * -nostart, so this file also replaces the runtime's abort, exit and abs for the kernel's own
 * code; programs reach other ones through their exports. */

static uint32_t boot_context[CONTEXT_WORDS];

/* Mounts the disk. A medium that is not FAT-simple v3 is reported and left unmounted, so every
 * file call fails with the error, but the kernel boots on. A layout that the medium cannot hold
 * is reported with the boot block field that failed. */
static void mount(void)
{
    int32_t result = fat_mount();
    const char *problem = fat_problem();

    if (result != 0 && problem != NULL) {
        Print("disk: not mounted, error %d: %s\n", result, problem);
    } else if (result != 0) {
        Print("disk: not mounted, error %d\n", result);
    } else {
        Print("boot: FAT-simple mounted (%u sectors)\n", fat_geometry.sectors);
    }
}

/* Runs on slot 0 with interrupts off, as the idle task. It has no return address, so it must
 * never return. KernelMain runs as task 1, "kernel", at system priority, on the system heap,
 * and ends with exit code 0 if it returns. */
static void boot(void)
{
    KMemInfo memory;

    memory_heap_init();
    memory_pool_init();
    vcon_init();
    vcon_screen_init();
    console_palette_init();
    task_init();
    Print("CONS-32 kernel %s\n", KernelRelease());
    Print("boot: memory and tasks ready (%u MiB RAM)\n", RAM_END >> 20);
    MemInfo(&memory);
    Print("boot: page pool %u KiB, kernel heap %u KiB\n",
          memory.pool_pages_total * (PAGE_SIZE / 1024u), memory.heap_bytes_total / 1024u);
    symbols_init();
    info_init();
    trap_init();
    Print("boot: %u kernel exports, debugger info and traps ready\n", symbols_count());
    Print("boot: mounting FAT-simple disk\n");
    mount();
    Print("boot: starting scheduler and console input\n");
    input_init();
    sched_start();
    if (task_spawn(&KernelMain, "kernel", TASK_SYSTEM, 0) < 0) {
        Panic("no kernel task");
    }
    TaskYield();
    for (;;) {
        bool resumed;

        vcon_settle(); /* a repaint that no console call finished, as after the rescue key */
        resumed = input_resume_open(); /* the FIFO's next drains, if a drain paused it */
        if (!resumed) {
            __builtin_waitirq(); /* else that drain may have paused the FIFO again: look again */
        }
    }
}

/* Fills the null page with FFFFFFFF, which traps with reason 8 as an instruction, so a call
 * through a NULL function pointer traps. */
static void fill_null_page(void)
{
    volatile uint32_t *page = (volatile uint32_t *)0;
    uint32_t i;

    for (i = 0; i < NULL_PAGE_WORDS; i++) {
        page[i] = 0xFFFFFFFFu;
    }
}

int _start(void)
{
    info_invalidate();
    fill_null_page();
    slots_init();
    slots_fresh_context(0, &boot, 0, boot_context);
    switch_task_context(0, boot_context);
    return 0;
}

/* Kernel code that calls abort or exit has a bug. */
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

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
