/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_TEST_GLYPHS_H
#define CONS32_TEST_GLYPHS_H

#include <cons32.h>
#include <cons32_copper_blitter.h>
#include <cons32_gfx.h>
#include <kernel.h>

#define OK(call) CHECK((call) == CONS32_DEVICE_OK)
#define INVALID(call) CHECK((call) == CONS32_DEVICE_INVALID)
#define CHECK(value) do { if (!(value)) return __LINE__; } while (0)
#define PIXEL_1024(x, y) CONS32_HIRES_FRAMEBUFFER[(uint32_t)(y) * 1024u + (uint32_t)(x)]

int32_t blit_wait_checks(void);
int32_t queue_checks(void);
int32_t rubber_band_checks(void);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
