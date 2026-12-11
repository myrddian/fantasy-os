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
/* An assert that reads CPU-mapped pixels or a V1 register holds under the V1 driver only, and is
 * not evaluated under the V2 driver, whose machine has neither (Graphics V2 Stage 7 ruling L5).
 * There the same points are checkpoints of the identity programs. probe_v1 needs an open
 * session. */
#define V1(value) CHECK(!probe_v1() || (value))

/* probe.c: whether the open session is bound to the V1 driver, and whether the program's
 * arguments select a probe: all of them with no argument, else the ones named. The names are
 * sessions, fills, lines, blits, transfers, text, timing and scene. */
int32_t probe_v1(void);
int32_t probe_selected(const char *name);

int32_t probe_sessions(void);
int32_t probe_drawing(void);
int32_t probe_transfers(void);
int32_t probe_text(void);
int32_t probe_timing(void);
int32_t probe_scene(void);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
