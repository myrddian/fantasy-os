/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_TEST_LIBG2_PROBE_H
#define CONS32_TEST_LIBG2_PROBE_H

/* The LIBG2 probes see the library through <cons32_g2.h> and the device through the bus at
 * addresses written out here, so the checks do not depend on the library's own headers. */
#include <cons32_g2.h>

#include "../libgfx/checkpoint.h"

#define OK(call) CHECK((call) == CONS32_DEVICE_OK)
#define CHECK(value) do { if (!(value)) return __LINE__; } while (0)

#define SYSTEM_V2 0x8u
#define GFX_REGISTER(offset) ((__device uint32_t *)(0xF005C000u + (offset)))
#define GLYPH_CONTROL GFX_REGISTER(0x0F0u)
#define GFX_CONTROL GFX_REGISTER(0x304u)
#define GFX_STATUS GFX_REGISTER(0x308u)
#define COMMIT_SEQ GFX_REGISTER(0x310u)
#define FRAME_STARTED GFX_REGISTER(0x320u)
#define FRAME_PUBLISHED GFX_REGISTER(0x324u)
#define SLOT(n) ((volatile uint32_t *)(0xF0260000u + 64u * (uint32_t)(n)))
#define LIST ((volatile uint32_t *)0xF0264000)

#define JUMP_512 0x01000200u
#define FENCE 0x40000000u
#define DISPLAY_WORDS 7u

/* The library's commit, exported for the probes by build/libg2-core.o only: part 0 is the owner
 * part. */
Cons32DeviceStatus g2_commit(uint32_t part, uint32_t flip, uint32_t *stamp);

/* session.c: MODE, RASTER and the five presentation registers, and whether they read as given
 * with the device stopped and idle. */
void probe_display_read(uint32_t *words);
int32_t probe_display_is(const uint32_t *expected);
/* v1.c: the library on a V1 machine. */
int32_t probe_v1(void);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
