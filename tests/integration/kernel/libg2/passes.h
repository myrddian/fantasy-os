/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_TEST_LIBG2_PASSES_H
#define CONS32_TEST_LIBG2_PASSES_H

#include "probe.h"

/* The passes probe (passes.c and incremental.c): a command pool, the list made of its first
 * commands, and the checks the two files share. */
#define POOL 1785u
#define FOREVER 0xffffffffu
#define FULL_FIXED 4168u /* what every frame costs before its transfers */
#define PART_COST 8000000u

extern Cons32G2Cmd pool[POOL];
extern Cons32G2List list;

/* A FILL; pool[0 .. count - 1] linked in order as the list. */
Cons32G2Cmd fill_cmd(int16_t x, int16_t y, int16_t w, int16_t h, uint32_t color);
void link(uint32_t count);
/* `count` fills of `size` pixels, laid out on the page, from pool[0]. */
void fills(uint32_t count, int16_t size);
/* Whether the device has published the commit stamped `fence`. */
bool published(uint32_t fence);
/* The last submit's bank_words. */
uint32_t bank_words(void);

/* incremental.c: incremental, history_free and shadow_invalidated. */
int32_t incremental(void);
int32_t history_free(void);
int32_t shadow_invalidated(void);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
