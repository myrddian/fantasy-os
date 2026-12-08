#ifndef CONS32_VIDEO_LIST_TICK_H
#define CONS32_VIDEO_LIST_TICK_H

#include "video_list_storage.h"

VideoListOwner video_tick_lists(uint8_t *state, uint32_t draw_pins);
VideoListOwner devices_tick_lists(uint8_t *state, uint32_t pcm, uint32_t draw_pins);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
