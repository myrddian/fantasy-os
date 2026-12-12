/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_TEST_LIBG2_EPOCH_H
#define CONS32_TEST_LIBG2_EPOCH_H

/* What the parts of the epoch probe share (epoch.c, epoch_race.c, epoch_hold.c). */
#include "probe.h"

#include <kernel.h>

#define EPOCH_PROGRAM "/BIN/TST/G2EPOCH"
#define EPOCH_FOREVER 0xffffffffu
#define EPOCH_LENT 1u
#define EPOCH_HELD 2u
#define EPOCH_RETURNED 3u

/* epoch.c: a frame of about 930,000 edges (a full-page fill and a 128-row band), and the
 * subtype of the caller's next type-9 event. */
Cons32DeviceStatus epoch_long_part(uint32_t *fence);
uint32_t epoch_graphics_event(void);

/* epoch_race.c: handover_race, the lender at a chosen span of its work and the borrower that
 * checks the device it is handed. With `first` 0 a few representative spans, else every span
 * from `first` to `last` (0 for the last span). */
int32_t epoch_race(uint32_t first, uint32_t last);
int32_t epoch_racer(void);

/* epoch_hold.c: lost_after_hold's lender (holding or not) and its drawing borrower. */
int32_t epoch_hold_lender(bool hold);
int32_t epoch_drawer(void);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
