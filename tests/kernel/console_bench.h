/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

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

/* console_bench_switch.c: the console switching phases, while the bench task owns graphics. */
void bench_switch(void);
void bench_switch_text_only(int32_t from);

/* console_bench_scene.c: the scene lease phases, while the bench task owns graphics. */
void bench_scene(void);

/* console_bench_chain.c: steps with a tick landed on purpose (ruling G1-R23). */
void bench_chain_plain(void);
void bench_chain_show(void);

/* console_bench_input.c: real FIFO events, drained a step at a time (ruling G1-R28). */
void bench_input_text_only(void);
void bench_input_graphics(void);
void bench_input_push(const uint32_t *list, uint32_t count);

/* console_bench_keys.c: a heavy console key late in a drain, with a tick landed. */
void bench_keys(void);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
