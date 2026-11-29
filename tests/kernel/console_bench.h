#ifndef CONS32_TESTS_KERNEL_CONSOLE_BENCH_H
#define CONS32_TESTS_KERNEL_CONSOLE_BENCH_H

/* What the console benchmark's files share (console_bench.c, console_bench_hold.c). */

#include "../../kernel/kernel.h"

/* The export named name, or NULL for one this kernel does not have. */
const void *bench_export(const char *name);

/* Starts phase id, 0 for the work between phases, which the host does not report. */
void bench_phase(uint32_t id);

/* console_bench_hold.c: the lending phases, for a kernel that exports GraphicsLend. */
void bench_hold(void);

#endif
