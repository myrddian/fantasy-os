/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

/* The crash record's backtrace through functions without a frame (ADR 0034): crash_c divides by
 * zero three frameless calls below crash_task, and the record names each caller. */

#define REASON_DIVIDE 9u
#define OPCODE_ENTER 0x30u

enum { RECORD_SEQUENCE = 0, RECORD_REASON = 6, RECORD_BACKTRACE_COUNT = 18, RECORD_BACKTRACE = 19 };

static volatile uint32_t divisor;
static volatile uint32_t result;

/* Each keeps its parameter on the data stack across the call, so none has a frame. */
static uint32_t crash_c(uint32_t x)
{
    return x / divisor;
}

static uint32_t crash_b(uint32_t x)
{
    return crash_c(x + 1u) + x;
}

static uint32_t crash_a(uint32_t x)
{
    return crash_b(x + 1u) + x;
}

static void crash_task(void)
{
    result = crash_a(1u);
}

static bool frameless(uint32_t (*fn)(uint32_t))
{
    return *(const uint8_t *)fn != OPCODE_ENTER;
}

static bool inside(uint32_t address, uint32_t start, uint32_t end)
{
    return address > start && address < end;
}

bool test_trap_frameless(void)
{
    const uint32_t *record = kernel_crash_record;
    const uint32_t *trace = &record[RECORD_BACKTRACE];
    uint32_t sequence = record[RECORD_SEQUENCE];
    int32_t id = TaskSpawnFn(&crash_task, "frameless", TASK_BACKGROUND, 1);

    CHECK(frameless(&crash_c) && frameless(&crash_b) && frameless(&crash_a));
    CHECK(id > 0 && TaskWait(id) == -1 && record[RECORD_SEQUENCE] == sequence + 1);
    CHECK(record[RECORD_REASON] == REASON_DIVIDE && record[RECORD_BACKTRACE_COUNT] >= 3);
    CHECK(inside(trace[0], (uint32_t)&crash_b, (uint32_t)&crash_a));
    CHECK(inside(trace[1], (uint32_t)&crash_a, (uint32_t)&crash_task));
    CHECK(inside(trace[2], (uint32_t)&crash_task, (uint32_t)&frameless));
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
