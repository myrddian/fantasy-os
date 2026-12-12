/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_KERNEL_TIMING_H
#define CONS32_KERNEL_TIMING_H

#include "kernel.h"

#if __CONS32_PROFILE__
#define IRQ_TIMER_1 (1u << 1)

void clock_read(KEdge *edge);
void timer_arm(uint32_t deadline);
void alarm_interrupt(void);
void alarm_task_end(Task *task);
void frame_interrupt(void);
void blit_interrupt(void);
void publish_interrupt(void);
void device_interrupts(uint32_t pending);
void graphics_waiters_wake(void);
void graphics_wait_task_end(Task *task);
bool graphics_waiting(const Task *task);
int32_t blit_wait_v2(void);
void sound_interrupt(void);
void event_task_end(Task *task);
#define EVENT_WAIT_FRAME 1u
#define EVENT_WAIT_BLIT 2u
uint32_t event_waiting(const Task *task);
bool event_lists_sound(void);
bool sound_owned(const Task *task);
void sound_wait_end(Task *task);
#endif

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
