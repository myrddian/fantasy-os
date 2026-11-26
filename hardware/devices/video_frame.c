#include "video_internal.h"

#include <string.h>

void video_reset(uint8_t *state)
{
    const uint32_t scene_size = (CONS32_SCREEN_HEIGHT << 16) | CONS32_SCENE_STRIDE;
    const uint32_t clip_size = (CONS32_HIRES_HEIGHT << 16) | CONS32_HIRES_WIDTH;

    memset(state + CONS32_VIDEO_OFFSET, 0, CONS32_DEVICE_BYTES - CONS32_VIDEO_OFFSET);
    video_write(state, VIDEO_SCENE_SIZE, scene_size);
    video_write(state, VIDEO_BG1_PA, 0x00010000);
    video_write(state, VIDEO_BG1_PD, 0x00010000);
    video_write(state, VIDEO_CLIP_SIZE, clip_size);
    video_write(state, VIDEO_DISPLAY_CLIP_SIZE, clip_size);
    video_write(state, VIDEO_BACK_SIZE, scene_size);
    video_write(state, VIDEO_FRONT_SIZE, scene_size);
    palette_reset(state + CONS32_SCENE_PALETTE_OFFSET);
    palette_reset(state + CONS32_SCENE_PALETTE_OFFSET + 1024);
}
