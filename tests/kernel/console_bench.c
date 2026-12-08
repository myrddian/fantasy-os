/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "console_bench.h"

#include <string.h>

/* The console benchmark's guest (make bench-console, tools/consolebench). KernelMain runs each
 * console operation a fixed number of times on the system console, which is shown, through the
 * functions the export table names, so it measures what a program's call costs past its shim.
 * Before each phase it writes the phase's number to PHASE, and the host times the phase in clocks
 * and records the longest span with interrupts off. Its first seven phases use only calls that
 * every kernel since v1 exports, so the same file benchmarks older kernels. The resize phases run
 * only on a kernel that exports ConResize (kernel-v6.md): 128 x 64 to 80 x 30 and back on a quiet
 * console, then the same while a task prints on it a character per call, whose own spans with
 * interrupts off are short, so the phase's longest span is the resize's, then 128 x 64 to
 * 128 x 63 and back with the printer, the longest pass of the widest rows. A kernel that exports
 * ConCreatePixels also makes and frees the largest pixel console, then (phase 28) kills a task
 * that holds a freed one's surface, then (phase 29) lets a task trap. One that exports GraphicsLend
 * runs the lending phases of console_bench_hold.c, then the console switching phases of
 * console_bench_switch.c. The chained-span phases 30 to 36 are console_bench_chain.c's, and the
 * input FIFO phases 37 to 39 console_bench_input.c's. */

#define PHASE ((volatile uint32_t *)0x1100u)
#define PASSED 0x600Du

#define PUTC_COUNT 2000  /* cells, fewer than the screen's 2,400, so none scrolls */
#define PUTS_COUNT 40    /* strings of 40 characters, none of which scrolls */
#define SCROLL_COUNT 200 /* newlines on the last row, each of which scrolls */
#define PRINT_COUNT 300  /* formatted lines, each of which scrolls once on a full screen */
#define PUTAT_COUNT 4800 /* two screens of ConPutAt */
#define CLEAR_COUNT 10
#define IDLE_SPINS 20000
#define RESIZE_COUNT 20 /* resizes in each resize phase */
#define PIXELS_COUNT 4  /* 1024 x 768 pixel consoles made and freed */

typedef void (*PutcFn)(int c);
typedef void (*PutsFn)(const char *s);
typedef int (*PrintFn)(const char *fmt, ...);
typedef void (*GotoFn)(int32_t x, int32_t y);
typedef void (*ClearFn)(void);
typedef void (*PutAtFn)(int32_t x, int32_t y, uint8_t ch, uint8_t attr);
typedef int32_t (*ResizeFn)(int32_t id, int32_t w, int32_t h);
typedef int32_t (*CreatePixelsFn)(int32_t w, int32_t h);
static const char LINE40[] = "The quick brown fox jumps over a lazy do";

/* The export named name, or NULL for one this kernel does not have. */
const void *bench_export(const char *name)
{
    uint32_t i;

    for (i = 0; i < kernel_export_count; i++) {
        if (strcmp(kernel_exports[i].name, name) == 0) {
            return kernel_exports[i].target;
        }
    }
    return NULL;
}

static const void *export_named(const char *name)
{
    const void *target = bench_export(name);

    if (target == NULL) {
        kernel_halt(0xBAD0u);
    }
    return target;
}

void bench_phase(uint32_t id)
{
    *PHASE = id;
}

/* Interrupts on and no console work: the longest span here is the interrupt handlers' own. */
static void bench_idle(void)
{
    volatile uint32_t spin = 0;
    uint32_t i;

    bench_phase(1);
    for (i = 0; i < IDLE_SPINS; i++) {
        spin++;
    }
}

static void bench_putc(PutcFn putc_fn)
{
    uint32_t i;

    bench_phase(2);
    for (i = 0; i < PUTC_COUNT; i++) {
        putc_fn('a' + (int)(i % 26u));
    }
}

static void bench_puts(PutsFn puts_fn)
{
    uint32_t i;

    bench_phase(3);
    for (i = 0; i < PUTS_COUNT; i++) {
        puts_fn(LINE40);
    }
}

static void bench_scroll(PutcFn putc_fn)
{
    uint32_t i;

    bench_phase(4);
    for (i = 0; i < SCROLL_COUNT; i++) {
        putc_fn('\n');
    }
}

static void bench_print(PrintFn print_fn)
{
    uint32_t i;

    bench_phase(5);
    for (i = 0; i < PRINT_COUNT; i++) {
        print_fn("Line %d of the bench, %x: %s\n", (int)i, i * 7u, "some text");
    }
}

static void bench_put_at(PutAtFn put_at_fn)
{
    uint32_t i;

    bench_phase(6);
    for (i = 0; i < PUTAT_COUNT; i++) {
        put_at_fn((int32_t)(i % 80u), (int32_t)((i / 80u) % 30u), (uint8_t)('A' + i % 26u), 0x1F);
    }
}

static void bench_clear(ClearFn clear_fn)
{
    uint32_t i;

    bench_phase(7);
    for (i = 0; i < CLEAR_COUNT; i++) {
        clear_fn();
    }
}

/* Prints on its console a character per call until it is killed. */
static void printer(void)
{
    uint32_t i;

    for (i = 0;; i++) {
        cons32_putc(i % 16u == 15u ? '\n' : 'p');
    }
}

/* RESIZE_COUNT resizes of console id, alternating between w x h and 128 x 64. */
static void bench_resizes(ResizeFn resize_fn, int32_t id, uint32_t id_phase, int32_t w, int32_t h)
{
    uint32_t i;

    bench_phase(id_phase);
    for (i = 0; i < RESIZE_COUNT; i++) {
        resize_fn(id, i % 2u == 0 ? w : 128, i % 2u == 0 ? h : 64);
        TaskYield();
    }
}

/* The resize phases, on a console of its own, the second and third with the printer on it. */
static void bench_resize(ResizeFn resize_fn)
{
    int32_t id = ConCreate(128, 64);
    int32_t task;

    bench_resizes(resize_fn, id, 8, 80, 30);
    bench_phase(0);
    ConChildren(id);
    task = TaskSpawnFn(&printer, "printer", TASK_SYSTEM, 1);
    ConChildren(0);
    TaskYield();
    bench_resizes(resize_fn, id, 9, 80, 30);
    bench_phase(0);
    bench_resizes(resize_fn, id, 10, 128, 63);
    bench_phase(0);
    TaskKill(task);
    TaskWait(task);
    ConFree(id);
}

/* The largest pixel console, made and freed: its two pool scans, and its 768 KiB surface zeroed a
 * step at a time. */
static void bench_pixels(CreatePixelsFn create_fn)
{
    uint32_t i;

    bench_phase(11);
    for (i = 0; i < PIXELS_COUNT; i++) {
        ConFree(create_fn(1024, 768));
    }
}

/* Waits on its console until it is killed. */
static void sitter(void)
{
    for (;;) {
        TaskSleep(10);
    }
}

/* A task end that frees an orphan surface: a task on the largest pixel console holds its surface
 * once the console is freed (spec/abi/kernel-v6.md#pixel-consoles), and its kill frees it. */
static void bench_orphan(CreatePixelsFn create_fn)
{
    int32_t id = create_fn(1024, 768);
    int32_t task;

    ConChildren(id);
    task = TaskSpawnFn(&sitter, "sitter", TASK_SYSTEM, 1);
    ConChildren(0);
    TaskYield();
    ConFree(id);
    bench_phase(28);
    TaskKill(task);
    bench_phase(0);
    TaskWait(task);
}

/* Calls address 0, which traps. */
static void trapper(void)
{
    ((void (*)(void))0)();
}

/* A task that traps, ended by the kernel (phase 29): its end runs on its own stack slot. */
static void bench_trap(void)
{
    int32_t task = TaskSpawnFn(&trapper, "trapper", TASK_BACKGROUND, 1);

    bench_phase(29);
    TaskWait(task);
    bench_phase(0);
}

void KernelMain(void)
{
    PutcFn putc_fn = (PutcFn)export_named("cons32_putc");
    PutsFn puts_fn = (PutsFn)export_named("cons32_puts");
    PrintFn print_fn = (PrintFn)export_named("Print");
    GotoFn goto_fn = (GotoFn)export_named("ConGoto");
    ClearFn clear_fn = (ClearFn)export_named("ConClear");
    PutAtFn put_at_fn = (PutAtFn)export_named("ConPutAt");

    bench_phase(0);
    clear_fn();
    bench_idle();
    bench_phase(0);
    clear_fn();
    bench_putc(putc_fn);
    bench_phase(0);
    clear_fn();
    bench_puts(puts_fn);
    bench_phase(0);
    goto_fn(0, 29);
    bench_scroll(putc_fn);
    bench_phase(0);
    bench_print(print_fn);
    bench_phase(0);
    bench_chain_plain();
    bench_put_at(put_at_fn);
    bench_clear(clear_fn);
    bench_phase(0);
    if (bench_export("ConResize") != NULL) {
        bench_resize((ResizeFn)bench_export("ConResize"));
    }
    if (bench_export("ConCreatePixels") != NULL) {
        bench_pixels((CreatePixelsFn)bench_export("ConCreatePixels"));
        bench_phase(0);
        bench_orphan((CreatePixelsFn)bench_export("ConCreatePixels"));
        bench_trap();
    }
    if (bench_export("GraphicsLend") != NULL) {
        bench_switch_text_only(ConCreate(0, 0));
        bench_input_text_only();
        bench_hold();
        bench_switch();
        bench_scene();
        bench_chain_show();
    }
    kernel_halt(PASSED);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
