/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_KERNEL_TEST_SWITCH_FIXTURE_H
#define CONS32_KERNEL_TEST_SWITCH_FIXTURE_H

/* What the console switching tests share (console_switch_test.c, console_switch_lend_test.c):
 * the console keys, the text display and a graphics owner's display. */

#include "lend_fixture.h"

#define SCANCODE_F12 69u
#define TEXT_GREY 0x00AAAAAAu /* text palette entry 7 */

/* Ctrl+Alt+F1 to F12 for scancode, pressed and released, as the input interrupt routes them,
 * then 30 ms for the timer ticks that finish a key over a graphics owner. */
void switch_fx_key(uint32_t scancode);

/* Ctrl+Alt+F<n>, for n from 1 to 9. */
void switch_fx_function(int32_t n);

/* Whether raster 0 text mode shows with the text palette. */
bool switch_fx_text(void);

/* The owner's theme entry i, and its display: raster 1, MODE 0, the theme, the glyph plane on, a
 * raster region and the present key LEND_FX_KEY. */
uint32_t switch_fx_theme(uint32_t i);
void switch_fx_take_display(void);

/* Whether MODE, RASTER and the theme entries are the owner's, with entry 4 at four. */
bool switch_fx_theme_holds(uint32_t four);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
