#include "../../kernel/kernel.h"

#include <string.h>

/* The console benchmark's guest (make bench-console, tools/consolebench). KernelMain runs each
 * console operation a fixed number of times on the system console, which is shown, through the
 * functions the export table names, so it measures what a program's call costs past its shim.
 * Before each phase it writes the phase's number to PHASE, and the host times the phase in clocks
 * and records the longest span with interrupts off. It uses only calls that every kernel since
 * v1 exports, so the same file benchmarks older kernels. */

#define PHASE ((volatile uint32_t *)0x1100u)
#define PASSED 0x600Du

#define PUTC_COUNT 2000  /* cells, fewer than the screen's 2,400, so none scrolls */
#define PUTS_COUNT 40    /* strings of 40 characters, none of which scrolls */
#define SCROLL_COUNT 200 /* newlines on the last row, each of which scrolls */
#define PRINT_COUNT 300  /* formatted lines, each of which scrolls once on a full screen */
#define PUTAT_COUNT 4800 /* two screens of ConPutAt */
#define CLEAR_COUNT 10
#define IDLE_SPINS 20000

typedef void (*PutcFn)(int c);
typedef void (*PutsFn)(const char *s);
typedef int (*PrintFn)(const char *fmt, ...);
typedef void (*GotoFn)(int32_t x, int32_t y);
typedef void (*ClearFn)(void);
typedef void (*PutAtFn)(int32_t x, int32_t y, uint8_t ch, uint8_t attr);

static const char LINE40[] = "The quick brown fox jumps over a lazy do";

static const void *export_named(const char *name)
{
    uint32_t i;

    for (i = 0; i < kernel_export_count; i++) {
        if (strcmp(kernel_exports[i].name, name) == 0) {
            return kernel_exports[i].target;
        }
    }
    kernel_halt(0xBAD0u);
    return NULL;
}

static void phase(uint32_t id)
{
    *PHASE = id;
}

/* Interrupts on and no console work: the longest span here is the interrupt handlers' own. */
static void bench_idle(void)
{
    volatile uint32_t spin = 0;
    uint32_t i;

    phase(1);
    for (i = 0; i < IDLE_SPINS; i++) {
        spin++;
    }
}

static void bench_putc(PutcFn putc_fn)
{
    uint32_t i;

    phase(2);
    for (i = 0; i < PUTC_COUNT; i++) {
        putc_fn('a' + (int)(i % 26u));
    }
}

static void bench_puts(PutsFn puts_fn)
{
    uint32_t i;

    phase(3);
    for (i = 0; i < PUTS_COUNT; i++) {
        puts_fn(LINE40);
    }
}

static void bench_scroll(PutcFn putc_fn)
{
    uint32_t i;

    phase(4);
    for (i = 0; i < SCROLL_COUNT; i++) {
        putc_fn('\n');
    }
}

static void bench_print(PrintFn print_fn)
{
    uint32_t i;

    phase(5);
    for (i = 0; i < PRINT_COUNT; i++) {
        print_fn("Line %d of the bench, %x: %s\n", (int)i, i * 7u, "some text");
    }
}

static void bench_put_at(PutAtFn put_at_fn)
{
    uint32_t i;

    phase(6);
    for (i = 0; i < PUTAT_COUNT; i++) {
        put_at_fn((int32_t)(i % 80u), (int32_t)((i / 80u) % 30u), (uint8_t)('A' + i % 26u), 0x1F);
    }
}

static void bench_clear(ClearFn clear_fn)
{
    uint32_t i;

    phase(7);
    for (i = 0; i < CLEAR_COUNT; i++) {
        clear_fn();
    }
}

void KernelMain(void)
{
    PutcFn putc_fn = (PutcFn)export_named("cons32_putc");
    PutsFn puts_fn = (PutsFn)export_named("cons32_puts");
    PrintFn print_fn = (PrintFn)export_named("Print");
    GotoFn goto_fn = (GotoFn)export_named("ConGoto");
    ClearFn clear_fn = (ClearFn)export_named("ConClear");
    PutAtFn put_at_fn = (PutAtFn)export_named("ConPutAt");

    phase(0);
    clear_fn();
    bench_idle();
    phase(0);
    clear_fn();
    bench_putc(putc_fn);
    phase(0);
    clear_fn();
    bench_puts(puts_fn);
    phase(0);
    goto_fn(0, 29);
    bench_scroll(putc_fn);
    phase(0);
    bench_print(print_fn);
    phase(0);
    bench_put_at(put_at_fn);
    bench_clear(clear_fn);
    phase(0);
    kernel_halt(PASSED);
}
