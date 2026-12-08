/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_VIDEO_LIST_QUEUE_H
#define CONS32_VIDEO_LIST_QUEUE_H

#include "video_blit.h"
#include "video_list_storage.h"

VideoListOwner video_list_queue_owner(const uint8_t *state);
bool video_list_queue_claimed(const uint8_t *state);
bool video_list_queue_blocks_write(const uint8_t *state, uint32_t address);
uint64_t video_list_queue_start(uint8_t *state, VideoListOwner owner, uint32_t base, uint32_t bytes,
                                uint32_t first);
bool video_list_queue_descriptor(uint8_t *state, uint32_t address, uint32_t next);
bool video_list_blit_pinned(const uint8_t *state, uint32_t operation, uint32_t pins);
bool video_list_queue_operands(const uint8_t *state, const VideoBlit *blit);
void video_list_queue_clear(uint8_t *state);
void video_list_queue_orphan(uint8_t *state);
bool video_list_queue_valid(const uint8_t *state);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
