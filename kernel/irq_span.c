/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "irq_span.h"

/* How long the span with interrupts off that an interrupt handler runs in has lasted, for the
 * input drain's budget (input_drain.c, ruling G1-R28). The handler starts a span when interrupts
 * were on before it, and goes on with one in two cases, as IRET and EI set IE before their
 * boundary check (native-v2), so a pending source is entered before an instruction runs:
 *
 * - right after a lock span or a window ends (kernel_unlock, kernel_window), or a switch that may
 *   set IE: span_chain is SPAN_LOCK for the instruction after the EI, and the span's start is not
 *   known, so the handler takes it as having used the whole limit;
 * - right after the last handler ended: its span goes on, from its start.
 *
 * span_chain is SPAN_FRESH after the input resume's few-instruction span (input_resume_open),
 * which counts as a new span. The bookkeeping is in sched_interrupt itself, which runs on every
 * interrupt, and costs no call there. */

__shared uint32_t span_chain;
__shared uint32_t span_start;
__shared uint32_t span_end;

/* How long the handler's span has run. sched_interrupt sets span_start as it is entered: the
 * entry's clock, the last handler's span_start when it is entered within SPAN_CHAIN_GAP of that
 * handler's end, or SPAN_LIMIT before the entry after a lock span. */
uint32_t span_elapsed(void)
{
    uint32_t now;

    SPAN_CLOCK(now);
    return now - span_start;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
