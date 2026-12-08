/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "console_bench.h"

#include "../../kernel/graphics_lend.h"
#include "../../kernel/vcon.h"

/* The chained-span phases of the console benchmark (ruling G1-R23): a timer tick that comes while
 * a step keeps interrupts off is served as the step ends, and the two count as one span. Each
 * phase lands the tick on purpose, not by luck: before each call it waits until timer 0 has a
 * chosen number of clocks left, and the number grows by SWEEP_STEP each call, so over the phase
 * the tick lands at every point of the call to within SWEEP_STEP, inside each of its lock spans.
 * The host records each phase's longest span with interrupts off; nothing is checked.
 *
 * - 30 and 31: cons32_puts of 40 characters and a Print line that scrolls, with a plain tick.
 * - 32 and 33: the same with a tick that shows a console, the longest a tick does: before each
 *   call Ctrl+Alt+F1 is pushed while text is shown over the bench task's graphics, so the next
 *   tick shows console 1, which is the bench task's own and the one the calls write.
 * - 34: GraphicsAcquire by a borrower on a console of its own, a lend_borrow step, with the tick
 *   that follows it. Each borrow comes while text is shown over the lender, the longest step, which
 *   writes the lender's display back. A borrow forgets any console key's later step (console_switch_leave), so no
 *   tick after it can show a console; the tick repaints the first row of the borrower's console,
 *   which the borrow showed.
 * - 35: the Print line with a tick that shows a different console (ruling G1-R28): the key
 *   alternates Ctrl+Alt+F1 and Ctrl+Alt+F(n), n a second console, so every tick that lands shows
 *   the console the line writes, or takes it off the screen.
 * - 36: the same, with the tick after the show landed instead, which finishes the console the
 *   show replaced (vcon_show_finish). */

#define SWEEP_STEP 250u    /* clocks between two calls' tick points */
#define PUTS_SPAN 10000u   /* a 40-character cons32_puts takes about 8,900 clocks */
#define PRINT_SPAN 64000u  /* a Print line that scrolls takes about 63,000, its repaint included */
#define BORROW_SPAN 8000u  /* a borrow without a sleep takes about 6,000 */
#define PRINT_STEP 1000u   /* each of a Print's spans is longer than this */
#define REARM_MARGIN 2000u /* clocks of the countdown the wait skips, so it never starts late */
#define FIRST_POINT 100u   /* more than a poll of the countdown, so the wait never misses it */

#define KEY_PRESS 0x01010000u
#define KEY_RELEASE 0x01000000u
#define KEY_LCTRL 224u
#define KEY_LALT 226u
#define KEY_F1 58u

typedef void (*PutsFn)(const char *s);
typedef int (*PrintFn)(const char *fmt, ...);
typedef int32_t (*AcquireFn)(void);
typedef int32_t (*LendFn)(int32_t on);

static const char LINE40[] = "The quick brown fox jumps over a lazy do";

static PutsFn puts_fn;
static PrintFn print_fn;
static AcquireFn acquire_fn;
static volatile uint32_t borrow_at;

/* Waits, interrupts on, until the next tick is clocks away. */
static void tick_in(uint32_t clocks)
{
    while (*CONS32_TIMER_REMAINING(0) <= clocks + REARM_MARGIN) {
    }
    while (*CONS32_TIMER_REMAINING(0) > clocks) {
    }
}

/* Ctrl+Alt+F(id) through the input routing, as the input interrupt pushes it. */
static void key_console(int32_t id)
{
    uint32_t f = KEY_F1 + (uint32_t)id - 1u;

    kernel_lock();
    input_queue_put(KEY_PRESS | KEY_LCTRL);
    input_queue_put(KEY_PRESS | KEY_LALT);
    input_queue_put(KEY_PRESS | f);
    input_queue_put(KEY_RELEASE | f);
    input_queue_put(KEY_RELEASE | KEY_LALT);
    input_queue_put(KEY_RELEASE | KEY_LCTRL);
    kernel_unlock();
}

static void key_f1(void)
{
    key_console(1);
}

/* Waits, interrupts on, until a tick has come. */
static void next_tick(void)
{
    uint32_t now = TimeMs();

    while (TimeMs() == now) {
    }
}

static void call(bool print, uint32_t i)
{
    if (print) {
        print_fn("Line %d of the bench, %x: %s\n", (int)i, i * 7u, "some text");
    } else {
        puts_fn(LINE40);
    }
}

/* One phase: a call for each tick point from 0 to span, a step apart, after a console key when
 * keys[0] is set, Ctrl+Alt+F(keys[i % 2]) for call i, and with that key's first tick let by
 * first when after is set. A repaint the call left is finished between calls. */
static void sweep(uint32_t phase, bool print, const int32_t keys[2], bool after)
{
    uint32_t step = print ? PRINT_STEP : SWEEP_STEP;
    uint32_t span = print ? PRINT_SPAN : PUTS_SPAN;

    for (uint32_t at = FIRST_POINT, i = 0; at < span; at += step, i++) {
        if (!print) {
            ConGoto(0, 0); /* no puts scrolls */
        }
        if (keys[0] != 0) {
            next_tick(); /* the last show's second tick (vcon_show_finish) is not the one landed */
            key_console(keys[i % 2u]);
        }
        if (after) {
            next_tick(); /* the show; the tick that lands is the one after it */
        }
        bench_phase(phase);
        tick_in(at);
        call(print, i);
        bench_phase(0);
        vcon_settle();
    }
}

/* Borrows the screen once, the tick borrow_at clocks after the call starts, then ends, which
 * gives the screen back. */
static void borrower(void)
{
    bench_phase(34);
    tick_in(borrow_at);
    acquire_fn();
    bench_phase(0);
}

static void bench_borrows(void)
{
    LendFn lend_fn = (LendFn)bench_export("GraphicsLend");
    int32_t console = ConCreate(0, 0);

    lend_fn(1);
    for (borrow_at = FIRST_POINT; borrow_at < BORROW_SPAN; borrow_at += SWEEP_STEP) {
        int32_t id;

        key_f1(); /* a borrow over text shown, whose step writes the owner's display back */
        TaskSleep(40);
        vcon_settle();
        ConChildren(console);
        id = TaskSpawnFn(&borrower, "borrower", TASK_SYSTEM, 1);
        ConChildren(0);
        TaskWait(id);
        while (graphics_owner() != sched_current()) {
            TaskSleep(10); /* the borrower's end gives the screen back */
        }
    }
    lend_fn(0);
    ConFree(console);
}

static void find_exports(void)
{
    puts_fn = (PutsFn)bench_export("cons32_puts");
    print_fn = (PrintFn)bench_export("Print");
    acquire_fn = (AcquireFn)bench_export("GraphicsAcquire");
}

/* Phases 30 and 31, on the system console, shown, with no graphics owner. */
void bench_chain_plain(void)
{
    static const int32_t none[2] = {0, 0};

    find_exports();
    ConClear();
    sweep(30, false, none, false);
    ConGoto(0, 29);
    sweep(31, true, none, false);
}

/* Phases 35 and 36: the Print line while the key shows the system console and another in
 * turn. */
static void bench_other_console(void)
{
    int32_t other = ConCreate(0, 0);
    int32_t keys[2] = {other, 1};

    if (other <= 0 || other > 9) {
        return;
    }
    ConGoto(0, 29);
    sweep(35, true, keys, false);
    sweep(36, true, keys, true);
    key_f1();
    TaskSleep(40);
    vcon_settle();
    ConFree(other);
}

/* Phases 32 to 36, while the bench task owns graphics in raster 1, on the system console. */
void bench_chain_show(void)
{
    static const int32_t f1[2] = {1, 1};

    find_exports();
    if (acquire_fn == NULL || graphics_owner() != sched_current()) {
        return;
    }
    key_f1(); /* text over the graphics: the next tick enters it, and the tick after shows */
    TaskSleep(40);
    vcon_settle();
    ConClear();
    sweep(32, false, f1, false);
    ConGoto(0, 29);
    sweep(33, true, f1, false);
    bench_other_console();
    bench_input_graphics();
    bench_borrows();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
