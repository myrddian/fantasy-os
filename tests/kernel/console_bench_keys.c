/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "console_bench.h"

/* A heavy console key late in a drain (precheck-review-3 N1): the bench task lends its screen to
 * a borrower, and the host pushes Ctrl, Alt, a character or none, and then the key with the
 * releases, as one FIFO burst, so the key is the 3rd or 4th event the handler routes, with the
 * tick landed at each point of the burst, 250 clocks apart.
 *
 * - 42: Ctrl+Alt+F12, which gives the lender back its display and holds the borrower (HOLD is
 *   readied), and whose tick shows the lender's console. Each is then resumed for the next.
 * - 43: Ctrl+Alt+F1, which ends the borrower's graphics jobs and enters text mode over it; a
 *   Ctrl+Alt+F12 under the lock then holds it, and it is resumed for the next. */

#define KEY_PRESS 0x01010000u
#define KEY_RELEASE 0x01000000u
#define KEY_LCTRL 224u
#define KEY_LALT 226u
#define KEY_F1 58u
#define KEY_F12 69u
#define CHARACTER_A 0x07000061u
#define SPAN 8000u
#define STEP 250u
#define FIRST_POINT 100u
#define REARM_MARGIN 2000u
#define SETTLE_MS 40u

typedef int32_t (*AcquireFn)(void);
typedef int32_t (*ResumeFn)(int32_t task);

static AcquireFn acquire_fn;
static ResumeFn resume_fn;
static volatile uint32_t spun;

static void tick_in(uint32_t clocks)
{
    while (*CONS32_TIMER_REMAINING(0) <= clocks + REARM_MARGIN) {
    }
    while (*CONS32_TIMER_REMAINING(0) > clocks) {
    }
}

static void spinning_borrower(void)
{
    if (acquire_fn() != 0) {
        return;
    }
    for (;;) {
        spun++;
    }
}

/* Pushes Ctrl+Alt, a character when with_character is set, then key's press and the releases. */
static void burst(uint32_t key, bool with_character)
{
    uint32_t list[8];
    uint32_t n = 0;

    list[n++] = KEY_PRESS | KEY_LCTRL;
    list[n++] = KEY_PRESS | KEY_LALT;
    if (with_character) {
        list[n++] = CHARACTER_A;
    }
    list[n++] = KEY_PRESS | key;
    list[n++] = KEY_RELEASE | key;
    list[n++] = KEY_RELEASE | KEY_LALT;
    list[n++] = KEY_RELEASE | KEY_LCTRL;
    bench_input_push(list, n);
}

/* Ctrl+Alt+F12 under the lock, as console_bench_hold.c presses it. */
static void hold_key(void)
{
    kernel_lock();
    input_queue_put(KEY_PRESS | KEY_LCTRL);
    input_queue_put(KEY_PRESS | KEY_LALT);
    input_queue_put(KEY_PRESS | KEY_F12);
    input_queue_put(KEY_RELEASE | KEY_F12);
    input_queue_put(KEY_RELEASE | KEY_LALT);
    input_queue_put(KEY_RELEASE | KEY_LCTRL);
    kernel_unlock();
}

/* Waits until HOLD has given the lender the screen, then gives it back to the borrower. */
static void take_back_and_resume(int32_t borrower)
{
    while (acquire_fn() != 0) {
        TaskSleep(10);
    }
    TaskSleep(SETTLE_MS);
    resume_fn(borrower);
    TaskSleep(SETTLE_MS);
}

static void heavy(uint32_t phase, uint32_t key, int32_t borrower)
{
    uint32_t i = 0;

    for (uint32_t at = FIRST_POINT; at < SPAN; at += STEP, i++) {
        bench_phase(phase);
        tick_in(at);
        burst(key, i % 2u == 0);
        TaskSleep(SETTLE_MS);
        bench_phase(0);
        if (key != KEY_F12) {
            hold_key();
        }
        take_back_and_resume(borrower);
    }
}

void bench_keys(void)
{
    int32_t borrower;

    acquire_fn = (AcquireFn)bench_export("GraphicsAcquire");
    resume_fn = (ResumeFn)bench_export("GraphicsResume");
    if (acquire_fn == NULL || resume_fn == NULL) {
        return;
    }
    spun = 0;
    borrower = TaskSpawnFn(&spinning_borrower, "borrower", TASK_BACKGROUND, 1);
    while (spun == 0) {
        TaskSleep(10);
    }
    heavy(42, KEY_F12, borrower);
    heavy(43, KEY_F1, borrower);
    TaskKill(borrower);
    TaskWait(borrower);
    while (acquire_fn() != 0) {
        TaskSleep(10);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
