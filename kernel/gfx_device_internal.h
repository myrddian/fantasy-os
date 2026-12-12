/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_KERNEL_GFX_DEVICE_INTERNAL_H
#define CONS32_KERNEL_GFX_DEVICE_INTERNAL_H

/* The device layer's halves (gfx_device_v1.c, gfx_device_v2.c), which the kernel reaches only
 * through gfx_device.h. The V2 wait and BlitWait (kernel/timing/graphics_wait.c) and the layer's
 * tests include it too. */

#include "gfx_device.h"

/* Called only through gfx_device.h, but gfx_v2_quiet by graphics_wait.c too. */
void gfx_v1_release(void);
void gfx_v1_start(void);
bool gfx_v1_quiet(void);
bool gfx_v1_settle(void);
void gfx_v2_release(void);
bool gfx_v2_quiet(void);
bool gfx_v2_settle(void);
void gfx_v2_zero_set(void);
void gfx_v2_zero_step(volatile uint32_t *words, uint32_t count);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
