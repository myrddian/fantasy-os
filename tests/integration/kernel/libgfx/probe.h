/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_TEST_LIBGFX_PROBE_H
#define CONS32_TEST_LIBGFX_PROBE_H

#include <cons32.h>
#include <cons32_copper_blitter.h>
#include <cons32_gfx.h>
#include <kernel.h>

#define OK(call) CHECK((call) == CONS32_DEVICE_OK)
#define CHECK(value) do { if (!(value)) return __LINE__; } while (0)
#define PIXEL_640(x, y) CONS32_FRAMEBUFFER[(uint32_t)(y) * 640u + (uint32_t)(x)]
#define PIXEL_1024(x, y) CONS32_HIRES_FRAMEBUFFER[(uint32_t)(y) * 1024u + (uint32_t)(x)]

int32_t probe_sessions(void);
int32_t probe_drawing(void);
int32_t probe_transfers(void);
int32_t probe_text(void);
int32_t probe_timing(void);
int32_t probe_scene(void);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
