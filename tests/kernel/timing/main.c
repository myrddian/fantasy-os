/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "fixture.h"

void fail(const char *file, uint32_t line)
{
    Print("Timing fixture failed at %s:%u\n", file, line);
    kernel_halt(line);
}

void KernelMain(void)
{
    *CONS32_MAILBOX_SEND = BOOT_READY;
    while ((*CONS32_MAILBOX_STATUS & 1u) == 0) {
    }
    if (*CONS32_MAILBOX_RECEIVE == 2) {
        irq_edge_races();
        kernel_halt(PASSED);
    }
    clock_and_alarm_edges();
    alarm_order_and_cleanup();
    event_waits();
    kernel_halt(PASSED);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
