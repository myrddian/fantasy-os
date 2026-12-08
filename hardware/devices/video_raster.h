/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_VIDEO_RASTER_H
#define CONS32_VIDEO_RASTER_H

#include "video_extension_internal.h"

uint64_t video_flip_request(uint8_t *state, uint32_t value);
uint64_t video_graphics_release(uint8_t *state, uint32_t value);
void video_raster_vblank(uint8_t *state);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
