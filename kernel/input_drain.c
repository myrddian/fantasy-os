/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "input.h"

#include "irq_span.h"

/* The input FIFO's drain (spec/abi/kernel-v6.md#interrupt-windows, ruling G1-R28): its events go
 * in order to input_queue_put, which routes them, about 750 clocks each under the lock and up to
 * about 2,900 for a console key over a borrower; bench phases 42 and 43 start one last in a
 * budget with a tick landed. The post-tick cutoff leaves time for a borrower switch and a
 * chained handler even when debug frames are enabled. The FIFO is a level source, and IRET and EI
 * set IE before their boundary check (native-v2), so a handler that left events behind would be
 * entered again before an instruction ran with interrupts on, and its drains would make one span.
 * So a drain that leaves events masks the FIFO's interrupt (input_paused), and one that empties it
 * unmasks it.
 *
 * The handler drains only within a budget of its span (irq_span.c): an event is started only
 * while the span has run less than FIRST_BUDGET clocks, so a timer tick served straight after it
 * still fits the 8,295-clock limit, or TICK_BUDGET at the handler's end once it has served the
 * tick, after which none follows. A handler that ends a lock span drains nothing, since that
 * span's length is not known; the lock's end (input_resume_open) unmasks the FIFO with
 * interrupts on, and its handler then drains in a span of its own. So do the idle task and every
 * handler's end, which keeps a busy task's input coming. The reading calls drain DRAIN_STEP at a
 * time with a window between (input_drain_ready). Called with the lock held, but for
 * input_resume_open. */

#define FIFO_CAPACITY 32u
#define DRAIN_STEP 4u
#define FIRST_BUDGET 2500u
#define TICK_BUDGET 4000u

__shared bool input_paused; /* set and cleared by the handler, read with interrupts on */
static __shared uint32_t moved_count; /* the events the handler has moved, modulo 2^32 */
bool input_drain_stalled; /* a test kernel's stand-in for handlers that can move nothing */

/* Masks the FIFO's interrupt while events remain, and unmasks it once none does. */
static void pause_or_resume(void)
{
    if (*CONS32_INPUT_COUNT != 0) {
        *CONS32_IRQ_ENABLE &= ~IRQ_INPUT;
        input_paused = true;
    } else if (input_paused) {
        *CONS32_IRQ_ACK = IRQ_INPUT;
        *CONS32_IRQ_ENABLE |= IRQ_INPUT;
        input_paused = false;
    }
}

/* Moves up to DRAIN_STEP events, each started only while the handler's span is under budget. */
static void drain_within(uint32_t budget)
{
    if (input_drain_stalled) {
        budget = 0;
    }
    for (uint32_t n = 0; n < DRAIN_STEP && *CONS32_INPUT_COUNT != 0 && span_elapsed() < budget;
         n++) {
        input_queue_put(*CONS32_INPUT_POP);
        moved_count++;
    }
    pause_or_resume();
}

/* The FIFO interrupt, from the interrupt handler. */
void input_interrupt(void)
{
    drain_within(FIRST_BUDGET);
    *CONS32_IRQ_ACK = IRQ_INPUT;
}

/* At the handler's end: more of a paused FIFO, within what the span has left. */
void input_interrupt_end(bool ticked)
{
    if (input_paused) {
        drain_within(ticked ? TICK_BUDGET : FIRST_BUDGET);
    }
}

/* Unmasks a paused FIFO with interrupts on, from the lock's end and the idle task, so its
 * interrupt is entered after a span of a few instructions, which sched_interrupt counts as a new
 * span (SPAN_FRESH), and drains in a span of its own, until the FIFO is empty, a round moves
 * nothing or a FIFO's worth of rounds has run. Returns whether a round moved an event, so the
 * idle task sleeps once none does. Called without the lock. */
bool input_resume_open(void)
{
    bool moved = false;

    for (uint32_t round = 0; input_paused && round < FIFO_CAPACITY; round++) {
        uint32_t before;

        __builtin_di();
        before = moved_count;
        if (input_paused) {
            *CONS32_IRQ_ENABLE |= IRQ_INPUT;
            input_paused = false;
        }
        span_chain = SPAN_FRESH;
        __builtin_ei(); /* the drain is served here */
        span_chain = SPAN_NONE;
        if (moved_count == before) {
            break; /* none moved: the next resume point goes on */
        }
        moved = true;
    }
    return moved;
}

/* Drains for a reading call until the caller's console has what it asks for or the FIFO is
 * empty, DRAIN_STEP events at a time with an interrupt window between (kernel_window). A FIFO's
 * worth of steps bounds the loop. Returns whether the console is ready. */
bool input_drain_ready(int32_t task, bool characters)
{
    for (uint32_t step = 0; step <= FIFO_CAPACITY / DRAIN_STEP; step++) {
        for (uint32_t n = 0; n < DRAIN_STEP && *CONS32_INPUT_COUNT != 0; n++) {
            input_queue_put(*CONS32_INPUT_POP);
        }
        pause_or_resume();
        if (input_ready(vcon_caller()->id, task, characters)) {
            return true;
        }
        if (*CONS32_INPUT_COUNT == 0) {
            return false;
        }
        kernel_window();
    }
    return false;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
