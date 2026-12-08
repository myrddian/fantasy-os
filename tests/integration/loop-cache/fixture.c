/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>

#define STEP 7u
#define END 56u
#define NO_STOP 0xFFFFFFFFu
#define IRQ_RUN 1u
#define LIMIT_RUN 16u
#define STACK_WORDS 128
#define WORKER_OK 0xCAFEu

static uint32_t trace;
static uint32_t irq_context[16];
static uint32_t worker_context[16];
static uint32_t worker_data[STACK_WORDS];
static uint32_t worker_return[STACK_WORDS];
static volatile uint32_t original_dsp;
static volatile uint32_t worker_status;

/* The address of i never escapes. The ordinary stores make execution order observable. */
static uint32_t carry(uint32_t i, uint32_t stop)
{
    for (; i < END; i += STEP) {
        if (i == 14u) {
            continue;
        }
        if (i == stop) {
            break;
        }
        trace = trace * 131u + ((i ^ 85u) + i);
    }
    return i;
}

static void worker(void)
{
    uint32_t saved_dsp = irq_context[0];

    if (__builtin_rdctx(3) == (uint32_t)&worker_data[STACK_WORDS] &&
        saved_dsp + 4u == original_dsp && *(const uint32_t *)saved_dsp == STEP) {
        worker_status = WORKER_OK;
    }
    __builtin_switch_context_v5_1(0, irq_context);
}

static void make_worker(void)
{
    worker_return[STACK_WORDS - 1] = (uint32_t)worker;
    worker_context[0] = (uint32_t)&worker_data[STACK_WORDS];
    worker_context[1] = (uint32_t)&worker_return[STACK_WORDS - 1];
    worker_context[2] = (uint32_t)&worker_return[STACK_WORDS];
    worker_context[3] = (uint32_t)&worker_data[0];
    worker_context[4] = (uint32_t)&worker_data[STACK_WORDS];
    worker_context[5] = (uint32_t)&worker_return[0];
    worker_context[6] = (uint32_t)&worker_return[STACK_WORDS];
    worker_context[8] = 0x20000u;
    worker_context[9] = 0x20000u;
    worker_context[10] = 0x20000u;
    worker_context[14] = 1u;
}

static __interrupt void timer_tick(void)
{
    *CONS32_TIMER_PERIOD(0) = 0;
    *CONS32_IRQ_ACK = 1;
    __builtin_switch_context_v5_1(irq_context, worker_context);
}

uint32_t _start(void)
{
    uint32_t mode = *CONS32_MAILBOX_RECEIVE;

    if (mode >= LIMIT_RUN) {
        __builtin_wrctx(2, __builtin_rdctx(0) - (mode - LIMIT_RUN) * 4u);
        return carry(0u, NO_STOP);
    }
    if (mode == IRQ_RUN) {
        make_worker();
        __builtin_setivec(timer_tick);
        *CONS32_IRQ_ENABLE = 1;
        __builtin_ei();
        original_dsp = __builtin_rdctx(0);
    }
    if (carry(0u, NO_STOP) != END || trace != 0x520A8885u) {
        return 1u;
    }
    if (mode == IRQ_RUN) {
        __builtin_di();
        *CONS32_IRQ_ENABLE = 0;
        if (worker_status != WORKER_OK || irq_context[7] != 0u) {
            return 2u;
        }
    }
    trace = 0;
    if (carry(49u, NO_STOP) != END || trace != 0x95u) {
        return 3u;
    }
    trace = 0;
    if (carry(END, NO_STOP) != END || trace != 0u) {
        return 4u;
    }
    if (carry(0u, 35u) != 35u || trace != 0x0B7B3E7Cu) {
        return 5u;
    }
    return 0x600Du;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
