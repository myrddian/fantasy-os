/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_MACHINE_WATCH_H
#define CONS32_MACHINE_WATCH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "cpu_state.h"

/*
 * Host observation for cons32_machine_run_watched (ABI v19): a breakpoint table checked on each
 * NATIVE dispatch and an IR_ADDRESS sample every period edges. It reads CPU state after an edge
 * and changes nothing the guest or a snapshot can see.
 */
typedef struct {
    const uint32_t *breakpoints;
    uint32_t breakpoint_count;
    uint32_t period;    /* 0 takes no samples */
    uint32_t countdown; /* edges to the next sample, 1 to period */
    uint32_t *samples;
    uint32_t capacity;
    uint32_t count;
    uint64_t native_count;
    bool hit;
} Watch;

/* The longest quiet skip that does not pass the next sample edge. */
static inline uint32_t watch_skip_limit(const Watch *watch, uint32_t skip)
{
    if (watch != NULL && watch->period != 0 && watch->countdown < skip) {
        return watch->countdown;
    }
    return skip;
}

/* Counts edges toward the next sample, never past it, and takes the sample on reaching it. */
static inline void watch_sample(Watch *watch, const Cpu *cpu, uint32_t edges)
{
    if (watch->period == 0) {
        return;
    }
    watch->countdown -= edges;
    if (watch->countdown == 0) {
        watch->samples[watch->count++] = cpu->fetch.ir_address;
        watch->countdown = watch->period;
    }
}

/* A breakpoint hits on the edge NATIVE_COUNT advances with IR_ADDRESS in the table, which is
 * the edge debug_run's single-edge loop stops at. */
static inline void watch_dispatch(Watch *watch, const Cpu *cpu)
{
    if (cpu->fetch.native_count == watch->native_count) {
        return;
    }
    watch->native_count = cpu->fetch.native_count;
    for (uint32_t index = 0; index < watch->breakpoint_count; index++) {
        if (watch->breakpoints[index] == cpu->fetch.ir_address) {
            watch->hit = true;
        }
    }
}

/* Whether the sample buffer is full. The run stops there, so no sample is ever dropped. */
static inline bool watch_full(const Watch *watch)
{
    return watch->period != 0 && watch->count == watch->capacity;
}

/* Observes one advancing edge and says whether the run stops after it. */
static inline bool watch_edge(Watch *watch, const Cpu *cpu)
{
    watch_sample(watch, cpu, 1);
    watch_dispatch(watch, cpu);
    return watch->hit || watch_full(watch);
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
