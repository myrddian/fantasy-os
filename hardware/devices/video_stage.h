/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_VIDEO_STAGE_H
#define CONS32_VIDEO_STAGE_H

#include "video_list_storage.h"

VideoListOwner video_stage_owner(const uint8_t *state);
uint64_t video_stage_write(uint8_t *state, VideoListOwner owner, uint32_t word, uint32_t value);
bool video_stage_blocks_write(const uint8_t *state, uint32_t address);
bool video_stage_enables_glyph(const uint8_t *state);
bool video_stage_complete(const uint8_t *state);
void video_stage_arm(uint8_t *state, uint32_t target);
void video_stage_clear(uint8_t *state);
VideoListOwner video_stage_latch(uint8_t *state, uint32_t frame);
bool video_stage_valid(const uint8_t *state);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
