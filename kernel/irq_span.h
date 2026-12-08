/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_KERNEL_IRQ_SPAN_H
#define CONS32_KERNEL_IRQ_SPAN_H

#include "kernel.h"

/* irq_span.c: the handler's span with interrupts off, for the input drain's budget. */
#define SPAN_NONE 0u
#define SPAN_LOCK 1u  /* IE was just set at a lock span's or a window's end, or by a switch */
#define SPAN_FRESH 2u /* IE was just set after the input resume's short span */
#define SPAN_LIMIT 8295u
#define SPAN_CHAIN_GAP 300u /* clocks from a handler's end to the next one's clock read, re-entered */
/* The clock's low word into v, leaving a task's half-read CLOCK_LO/CLOCK_HI pair as it was. */
#define SPAN_CLOCK(v)                                                                              \
    do {                                                                                           \
        uint32_t saved_latch = __builtin_rdctx(17);                                                \
        (v) = __builtin_rdctx(15);                                                                 \
        __builtin_wrctx(17, saved_latch);                                                          \
    } while (0)
/* Each is written by the interrupt handler and read by the code it interrupts (__shared). */
extern __shared uint32_t span_chain;
extern __shared uint32_t span_start; /* the clock at which the handler's span began */
extern __shared uint32_t span_end;   /* the clock as the last handler ended */
uint32_t span_elapsed(void);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
