/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_KERNEL_CONSOLE_SWITCH_H
#define CONS32_KERNEL_CONSOLE_SWITCH_H

/* Console switching (docs/adr/0028-gui-session-support.md Amendment 1 §A1,
 * spec/abi/kernel-v6.md#console-switching): Ctrl+Alt+F1 to F9 show consoles 1 to 9 in text mode
 * over a graphics owner's display, which the kernel keeps, and Ctrl+Alt+F12 gives that display
 * back and shows the graphics console. Called with the kernel lock held. */

#include "kernel.h"

/* A press of the function key scancode with a Ctrl and an Alt key down, from the input routing.
 * Returns whether the kernel takes it, so it and its release reach no queue. */
bool console_switch_key(uint32_t scancode);

/* Gives the owner its display back before the screen changes hands (a borrow or a resume), so
 * what the lending code keeps is the owner's own display, and drops a pending key. True unless
 * RASTER was refused, which leaves the text console shown; true at once when not switched. */
bool console_switch_leave(void);

/* Whether the owner may not start graphics sequencer jobs: a text console is shown over its
 * display, or a key waits for its ended jobs to drain (ruling G1-R20). */
bool console_switch_holds_jobs(void);

/* From the timer tick: a key's next step, one a tick: the old console of the last show, text
 * mode once the owner's ended jobs have drained, or the show. */
void console_switch_tick(void);

/* The console the input FIFO's events go to: the one a key with no graphics owner shows at the
 * next tick, so the events after the key reach it as they did when the key showed it at once, or
 * else the shown one. */
int32_t console_switch_input(void);

/* Forgets the kept display when its owner ends: the release then writes the next display, and
 * the text palette stays. */
void console_switch_end(void);

/* PaletteSet of a theme entry by the owner while switched: it goes to the kept palette, which the
 * return writes, instead of the text palette on the screen. Returns whether it did. */
bool console_switch_palette(int32_t index, uint32_t rgb);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
