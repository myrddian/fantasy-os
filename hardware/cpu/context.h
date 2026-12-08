/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_CPU_CONTEXT_H
#define CONS32_CPU_CONTEXT_H

#include "cpu_state.h"

enum context_selector {
    CTX_FAULT_COUNT = 11,
    CTX_FAULT_FIRST,
    CTX_FAULT_KIND,
    CTX_FAULT_CONTROL,
    CTX_CLOCK_LO,
    CTX_CLOCK_HI,
    CTX_CLOCK_HIGH_LATCH,
    CTX_FAULT_REPLY,
    CTX_FAULT_CAUSE
};

uint32_t context_read(const ExecutionState *exec, uint32_t selector);
void context_write(ExecutionState *exec, uint32_t selector, uint32_t value);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
