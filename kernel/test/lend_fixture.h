/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_KERNEL_TEST_LEND_FIXTURE_H
#define CONS32_KERNEL_TEST_LEND_FIXTURE_H

/* What the screen-lending tests share (the graphics_lend and graphics_hold test files): a lender
 * task on a console of its own, its type-9 events, the hold key and the pool's use. */

#include "test.h"

#define LEND_EVENT(subtype, task) (0x09000000u | ((uint32_t)(task) << 8) | (subtype))

/* Makes a console, makes it the caller's and gives the caller its input. Returns its id. */
int32_t lend_fx_own_console(void);

/* Starts fn on a new console the caller owns, which fn's task takes the input of. */
int32_t lend_fx_spawn_on_console(void (*fn)(void), const char *name, int32_t priority);

/* The caller's next type-9 event within ms, skipping other events, or 0. */
uint32_t lend_fx_event(uint32_t ms);

/* Ctrl+Alt+F12, pressed and released, through the input routing. */
void lend_fx_hold_key(void);
/* Ctrl+Alt+scancode, pressed and released: 58 is F1, 69 F12. */
void lend_fx_console_key(uint32_t scancode);

uint32_t lend_fx_pool_used(void);

/* Sleeps until flag is set, for at most ms. Returns whether it was. */
bool lend_fx_wait(volatile int32_t *flag, uint32_t ms);

/* The state the tests start from: text mode on raster 0, as graphics_test.c leaves it. */
void lend_fx_console_display(void);
void lend_fx_tidy(void);
void lend_fx_long_fill(void);
/* A task body: GraphicsAcquire, and its result as the exit code. */
void lend_fx_acquire_exit(void);

#define LEND_FX_KEY 77u /* the PRESENT_KEY of the hold tests' lender */
void lend_fx_run(void (*fn)(void));
bool lend_fx_lender_display(void);
bool lend_fx_no_hold(int32_t child);
bool lend_fx_no_worker(void);

/* hold_filler.c: the hold tests' borrower and the lender's scribble over its state. */
extern volatile int32_t hold_fx_go, hold_fx_pages_ok, hold_fx_direct, hold_fx_blits;
extern volatile uint32_t hold_fx_progress, hold_fx_job_pages;
void hold_fx_reset(bool job);
int32_t hold_fx_start_filler(void);
/* As hold_fx_start_filler, with borrower, which sets *ready once it borrows and is set to go. */
int32_t hold_fx_start(void (*borrower)(void), volatile int32_t *ready);
void hold_fx_scribble(void);
bool hold_fx_marks_hold(void);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
