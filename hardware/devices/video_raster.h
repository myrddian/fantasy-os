#ifndef CONS32_VIDEO_RASTER_H
#define CONS32_VIDEO_RASTER_H

#include "video_extension_internal.h"

uint64_t video_flip_request(uint8_t *state, uint32_t value);
uint64_t video_graphics_release(uint8_t *state, uint32_t value);
void video_raster_vblank(uint8_t *state);

#endif
