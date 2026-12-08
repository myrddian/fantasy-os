/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "context.h"

uint32_t context_read(const ExecutionState *exec, uint32_t selector)
{
    switch (selector) {
    case CTX_FAULT_COUNT:
        return exec->fault_count;
    case CTX_FAULT_FIRST:
        return exec->fault_first;
    case CTX_FAULT_KIND:
        return exec->fault_kind;
    case CTX_FAULT_CONTROL:
        return exec->fault_control;
    case CTX_CLOCK_LO:
        return (uint32_t)exec->clocks;
    case CTX_CLOCK_HI:
    case CTX_CLOCK_HIGH_LATCH:
        return exec->clock_high_latch;
    case CTX_FAULT_REPLY:
        return exec->fault_reply;
    case CTX_FAULT_CAUSE:
        return exec->fault_cause;
    default:
        return 0;
    }
}

void context_write(ExecutionState *exec, uint32_t selector, uint32_t value)
{
    switch (selector) {
    case CTX_FAULT_COUNT:
        exec->fault_count = value;
        if (value == 0) {
            exec->fault_first = 0;
            exec->fault_kind = 0;
        }
        break;
    case CTX_FAULT_FIRST:
        exec->fault_first = value;
        break;
    case CTX_FAULT_KIND:
        exec->fault_kind = value;
        break;
    case CTX_FAULT_CONTROL:
        exec->fault_control = value & 1u;
        break;
    case CTX_CLOCK_HIGH_LATCH:
        exec->clock_high_latch = value;
        break;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
