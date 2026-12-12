/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_TEST_LIBGFX_V2_SCENE_H
#define CONS32_TEST_LIBGFX_V2_SCENE_H

#include <cons32.h>
#include <cons32_gfx.h>
#include <kernel.h>

/* The scene probe uses LIBGFX's public calls alone and is linked with /SYS/LIB/LIBGFX.O's own
 * object. What only the V2 device has is read at addresses written out here. */

#define OK(call) CHECK((call) == CONS32_DEVICE_OK)
#define CHECK(value) do { if (!(value)) return __LINE__; } while (0)
/* A part of a test, which reports the line where it stopped. */
#define PART(call) do { int32_t line_ = (call); if (line_ != 0) return line_; } while (0)

#define V2_REGISTER(offset) ((const __device uint32_t *)(0xF005C000u + (offset)))
#define COMMIT_SEQ V2_REGISTER(0x310u)
#define FRAME_STARTED V2_REGISTER(0x320u)
#define FRAME_COST V2_REGISTER(0x328u)
#define COMMIT_REFUSALS V2_REGISTER(0x330u)
#define UPLOAD_DEST V2_REGISTER(0x340u)

/* scene.c: a submit and the wait for its publication. scene_v2.c: the V2 driver's own tests. */
int32_t scene_shown(void);
int32_t scene_v2(void);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
