/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_LIST_VIDEO_H
#define CONS32_LIST_VIDEO_H

#include "../devices/video_list_storage.h"
#include "list_engine.h"

uint32_t list_video_draw_pins(const ListEngine *engine);
bool list_video_glyph_claimed(const ListEngine *engine);
bool list_video_claims_valid(const ListEngine *engine, const uint8_t *devices);
/* Zero means to continue through the normal bus decoder. */
uint64_t list_video_bus_list(ListEngine *engine, uint8_t *devices, const ListRequest *request);
uint64_t list_video_bus_cpu(ListEngine *engine, uint8_t *devices, uint32_t address, uint32_t data,
                            uint32_t lanes);
void list_video_before_tick(ListEngine *engine, uint8_t *devices);
void list_video_after_tick(ListEngine *engine, uint8_t *devices, VideoListOwner published);
/* Successful program replacement may orphan a cancelling Blitter entry. */
void list_video_reset(uint8_t *devices);
bool list_video_state_valid(const ListEngine *engine, const uint8_t *devices);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
