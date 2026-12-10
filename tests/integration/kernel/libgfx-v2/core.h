/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_TEST_LIBGFX_V2_CORE_H
#define CONS32_TEST_LIBGFX_V2_CORE_H

/* The core probe reaches the gfx2_* layer through LIBGFX's internal header and is linked with
 * build/libgfx-core.o, which exports it. The device is read through the bus at addresses written
 * out here, so the checks do not depend on the driver's own device header. */
#include "internal.h"

#include "../libgfx/checkpoint.h"

#define OK(call) CHECK((call) == CONS32_DEVICE_OK)
#define CHECK(value) do { if (!(value)) return __LINE__; } while (0)

#define GFX_REGISTER(offset) ((__device uint32_t *)(0xF005C000u + (offset)))
#define GRAPHICS_RELEASE GFX_REGISTER(0x0B0u)
#define GFX_CONTROL GFX_REGISTER(0x304u)
#define GFX_STATUS GFX_REGISTER(0x308u)
#define COMMIT_SEQ GFX_REGISTER(0x310u)
#define FRAME_COMMIT GFX_REGISTER(0x31Cu)
#define FRAME_STARTED GFX_REGISTER(0x320u)
#define FRAME_PUBLISHED GFX_REGISTER(0x324u)
#define FRAME_COST GFX_REGISTER(0x328u)
#define COMMIT_REFUSALS GFX_REGISTER(0x330u)
#define SLOT(n) ((volatile uint32_t *)(0xF0260000u + 64u * (uint32_t)(n)))
#define LIST ((volatile uint32_t *)0xF0264000)

#define JUMP_512 0x01000200u
#define JUMP_1023 0x010003FFu
#define FENCE 0x40000000u
#define MODE_REPLACE 0u
#define MODE_XOR 1u

/* stub_session.c, in build/libgfx-core.o: the graphics claim and a stand-in V2 session. */
int32_t gfx2_stub_session(void);
/* core_parts.c: the session, part contents, and bounded waits. */
int32_t core_begin(void);
void core_empty(uint32_t part);
void core_fill(uint32_t part, uint32_t x, uint32_t color, uint32_t mode);
int32_t core_settle(void);
int32_t core_started(uint32_t stamp);
void core_frames(uint32_t count);
/* core_frames.c: gfx_flush, gfx_frame_wait and gfx_frame_status over the core. */
int32_t core_frame_calls(void);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
