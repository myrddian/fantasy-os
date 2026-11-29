#ifndef CONS32_VIDEO_LIST_TICK_H
#define CONS32_VIDEO_LIST_TICK_H

#include "video_list_storage.h"

VideoListOwner video_tick_lists(uint8_t *state, uint32_t draw_pins);
VideoListOwner devices_tick_lists(uint8_t *state, uint32_t pcm, uint32_t draw_pins);

#endif
