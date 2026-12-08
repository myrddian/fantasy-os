/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_TIMER_TEST_H
#define CONS32_TIMER_TEST_H

#include "../../../kernel/kernel.h"

#define RESULT ((volatile uint32_t *)0x1100u)
#define BOOT_READY 0x41563035u
#define PASSED 0x600Du

#define CHECK(test) do { if (!(test)) fail(__FILE__, __LINE__); } while (0)

void fail(const char *file, uint32_t line);
void clock_and_alarm_edges(void);
void alarm_order_and_cleanup(void);
void event_waits(void);
void irq_edge_races(void);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
