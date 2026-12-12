/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_TEST_LIBGFX_V2_RESIDENCY_H
#define CONS32_TEST_LIBGFX_V2_RESIDENCY_H

#include "scene.h"

/* The residency probe, which like the scene probe uses LIBGFX's public calls alone. residency.c:
 * a submit, the wait for its publication and the frame's status; a layer on a tile block; a
 * sprite on a run of tiles; and four tiles to upload. residency_stream.c: what a streamed scene
 * loads, in every band and once, and the caps of a scene part. residency_refused.c: the scenes
 * that the minimum machine refuses, a commit that the device refuses, and the placement frame of
 * a map upload with interrupts off. residency_refused is a submit that must be refused with
 * nothing committed. */
extern uint32_t residency_tiles[8u * 4u];

int32_t residency_shown(Cons32GfxFrame *frame);
int32_t residency_ground(uint32_t layer, uint32_t block, uint32_t enabled);
int32_t residency_sprite(uint32_t index, uint32_t tile, uint32_t width, uint32_t height);
int32_t residency_refused(void);
int32_t residency_streamed(void);
int32_t residency_caps(void);
int32_t residency_refusals(void);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
