/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_KERNEL_TEST_GFX2_FIXTURE_H
#define CONS32_KERNEL_TEST_GFX2_FIXTURE_H

/* A Graphics V2 frame for the kernel's tests (gfx_device_test.c, graphics_wait_test.c,
 * blit_wait_test.c): one FILL of 1024 x 512 bytes in VRAM no display page uses, about 598,000
 * edges, so it is published at the third vertical blank after its start. */

#include "test.h"

#include <cons32_gfx2.h>

/* Zeroes the working set and writes the frame's surface, transfer and list. */
void gfx2_fill_load(void);

/* Loads the frame and commits it with STOP set, waits out the copy window, and on PENDING writes
 * control: ONCE runs it once from the next vertical blank, 0 at every vertical blank. False when
 * the device does not accept it. */
bool gfx2_fill_commit(uint32_t control);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
