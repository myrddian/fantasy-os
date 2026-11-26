#include "video_internal.h"

typedef struct {
    uint32_t base;
    uint32_t bytes;
    uint32_t offset;
    bool frozen_during_render;
} VideoRegion;

static const VideoRegion regions[] = {
    {CONS32_GFX_BASE, CONS32_HIRES_BYTES, CONS32_HIRES_OFFSET, false},
    {0xf0200000, CONS32_MAP_OFFSET - CONS32_TILE_OFFSET, CONS32_TILE_OFFSET, true},
    {0xf0240000, CONS32_SPRITE_OFFSET - CONS32_MAP_OFFSET, CONS32_MAP_OFFSET, true},
    {0xf0250000, CONS32_SCENE_PALETTE_OFFSET - CONS32_SPRITE_OFFSET, CONS32_SPRITE_OFFSET, false},
    {0xf0252000, VIDEO_PALETTE_BYTES, CONS32_SCENE_PALETTE_OFFSET, false},
};

uint64_t cons32_video_bus(uint8_t *state, uint32_t command, uint32_t address, uint32_t data,
                          uint32_t lanes, uint32_t waited)
{
    if (command == CONS32_BUS_IDLE) {
        return 0;
    }
    if (command != CONS32_BUS_READ && command != CONS32_BUS_WRITE) {
        return BUS_FAILURE;
    }
    if (waited < 1) {
        return 0;
    }
    if ((address & 3u) || lanes == 0 || lanes > 15) {
        return BUS_FAILURE;
    }

    bool write = command == CONS32_BUS_WRITE;
    for (uint32_t i = 0; i < sizeof(regions) / sizeof(regions[0]); i++) {
        const VideoRegion *region = &regions[i];
        if (address < region->base || address - region->base >= region->bytes) {
            continue;
        }
        if (write && region->frozen_during_render && video_read(state, VIDEO_STATE) == VIDEO_BUSY) {
            return BUS_FAILURE;
        }
        return device_transfer_bytes(state + region->offset + (address - region->base), write, data,
                                     lanes);
    }
    return BUS_FAILURE;
}
