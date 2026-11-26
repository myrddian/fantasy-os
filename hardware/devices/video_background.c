#include "video_internal.h"

int64_t video_floor_div17(int64_t value)
{
    const int64_t divisor = INT64_C(1) << 17;
    return value / divisor - (value % divisor < 0);
}

uint32_t video_mod(int64_t value, uint32_t modulus)
{
    int64_t remainder = value % (int64_t)modulus;
    if (remainder < 0) {
        remainder += modulus;
    }
    return (uint32_t)remainder;
}

static uint32_t map_pixel(const uint8_t *map, const uint8_t *state, uint32_t control,
                          uint32_t width, uint32_t sx, uint32_t sy)
{
    uint32_t offset = 2 * ((sy / 8) * width + sx / 8);
    /* Each entry occupies one half of an aligned little-endian word. */
    uint32_t entry = (le_read(map + (offset & ~3u)) >> (8 * (offset & 2u))) & 0xffffu;
    uint32_t tile = 1024 * ((control >> 8) & 7u) + (entry & 0x3ffu);
    uint32_t x = sx % 8;
    uint32_t y = sy % 8;

    if (entry & 0x400u) {
        x = 7 - x;
    }
    if (entry & 0x800u) {
        y = 7 - y;
    }

    uint32_t nibble = video_tile_pixel(state, tile, x, y);
    return nibble == 0 ? 0 : 16 * (entry >> 12) + nibble;
}

uint32_t video_background_sample(const uint8_t *state, uint32_t layer, uint32_t dx, uint32_t dy)
{
    if (layer > 1) {
        return 0;
    }

    uint32_t control = video_read(state, layer == 0 ? VIDEO_BG0_CONTROL : VIDEO_BG1_CONTROL);
    if (!(control & 1u) || (control & 0x1000u)) {
        return 0;
    }

    uint32_t width = 32u << ((control >> 4) & 3u);
    uint32_t height = 32u << ((control >> 6) & 3u);
    uint32_t scroll = video_read(state, layer == 0 ? VIDEO_BG0_SCROLL : VIDEO_BG1_SCROLL);
    uint32_t sx = (uint32_t)(((uint64_t)dx + (scroll & 0xffffu)) % (8 * width));
    uint32_t sy = (uint32_t)(((uint64_t)dy + (scroll >> 16)) % (8 * height));
    const uint32_t map_bytes = (CONS32_SPRITE_OFFSET - CONS32_MAP_OFFSET) / 2;
    const uint8_t *map = state + CONS32_MAP_OFFSET + layer * map_bytes;
    return map_pixel(map, state, control, width, sx, sy);
}
